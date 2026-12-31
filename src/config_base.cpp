// SPDX-License-Identifier: GPL-3.0-or-later
#include "config.hpp"
#include "live/live_channels.hpp"
#include "live/socket_plugin_process.hpp"
#include "log.hpp"
#include "macha_version.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>

namespace macha {
namespace {
unsigned parse_unsigned(const std::string& value, const char* what) {
    unsigned out = 0;
    auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), out);
    if (error != std::errc{} || end != value.data() + value.size())
        throw std::runtime_error(std::string("invalid ") + what + ": " + value);
    return out;
}

void validate(Config& config) {
    if (!config.runtime.glibc_arena_max || config.runtime.glibc_arena_max > 64)
        throw std::runtime_error("runtime.glibc_arena_max must be 1..64");
    if (config.runtime.memory_bytes) {
        // A ceiling on the parts: over it, each shrinks by the same fraction
        // (the in-flight reserves with their capacity) and the node starts.
        const uint64_t limit = config.runtime.memory_bytes;
        const uint64_t total = config.metadata_materialization_cache_bytes + config.ledger_cache +
                               config.runtime.retained_memory_bytes;
        if (total > limit) {
            const auto mib = [](uint64_t bytes) { return std::to_string(bytes >> 20) + "M"; };
            const auto shrink = [&](uint64_t& part, const char* name, std::string& said) {
                const auto was = part;
                part = std::max<uint64_t>(
                    1ULL << 20,
                    static_cast<uint64_t>(static_cast<__uint128_t>(part) * limit / total));
                said += std::string(said.empty() ? "" : ", ") + name + " " + mib(was) + " to " +
                        mib(part);
            };
            std::string said;
            shrink(config.metadata_materialization_cache_bytes,
                   "dht.metadata_materialization_cache_bytes", said);
            shrink(config.ledger_cache, "storage.ledger_cache", said);
            shrink(config.runtime.retained_memory_bytes, "runtime.retained_memory_bytes", said);
            std::string reserves;
            shrink(config.runtime.control_memory_reserve_bytes, "control", reserves);
            shrink(config.runtime.viewer_memory_reserve_bytes, "viewer", reserves);
            shrink(config.runtime.loader_memory_reserve_bytes, "loader", reserves);
            shrink(config.runtime.reassembly_memory_reserve_bytes, "reassembly", reserves);
            Log::warn("MEMORY OVER LIMIT: the configured parts total " + mib(total) +
                      ", over runtime.memory_bytes " + mib(limit) +
                      "; each shrinks by the same fraction: " + said + " (in-flight reserves " +
                      reserves + ")");
        }
    }
    if (!config.runtime.retained_memory_bytes || !config.runtime.control_memory_reserve_bytes ||
        !config.runtime.viewer_memory_reserve_bytes ||
        !config.runtime.loader_memory_reserve_bytes ||
        config.runtime.control_memory_reserve_bytes > config.runtime.retained_memory_bytes ||
        config.runtime.viewer_memory_reserve_bytes >
            config.runtime.retained_memory_bytes - config.runtime.control_memory_reserve_bytes ||
        config.runtime.loader_memory_reserve_bytes >
            config.runtime.retained_memory_bytes - config.runtime.control_memory_reserve_bytes -
                config.runtime.viewer_memory_reserve_bytes ||
        !config.runtime.reassembly_memory_reserve_bytes ||
        config.runtime.reassembly_memory_reserve_bytes >
            config.runtime.retained_memory_bytes - config.runtime.control_memory_reserve_bytes -
                config.runtime.viewer_memory_reserve_bytes -
                config.runtime.loader_memory_reserve_bytes)
        throw std::runtime_error("runtime retained-memory reserves exceed total capacity");
    if (config.state_path.empty())
        throw std::runtime_error("state_path is required");
    if (config.key_file.empty())
        throw std::runtime_error("key_file is required");
    if (!config.port)
        throw std::runtime_error("network port must be nonzero");
    if (config.cache.max_blocks && config.cache.path.empty())
        throw std::runtime_error("cache.path is required when cache.max_blocks is nonzero");
    // A node not hosting extents runs an empty StoragePool; nothing to check.
    if (config.hosts_extents == Tristate::yes && config.storage_backends.empty())
        throw std::runtime_error("storage.hosts_extents is true but storage.data has no backends");
    for (const auto& backend : config.storage_backends) {
        if (backend.path.empty() || !backend.limit)
            throw std::runtime_error("each storage.data backend requires path and nonzero limit");
    }
    if (!config.metadata_store.limit)
        throw std::runtime_error("storage.metadata.limit must be nonzero");
    const auto validate_packing = [](const StoragePackingConfig& packing, const char* what) {
        if (!packing.threshold) {
            if (packing.target_size)
                throw std::runtime_error(std::string(what) +
                                         ".target_size requires a nonzero threshold");
            return;
        }
        if (!packing.target_size || packing.target_size < packing.threshold)
            throw std::runtime_error(std::string(what) + ".target_size must be >= threshold");
    };
    validate_packing(config.storage_packing, "storage.data.packing");
    validate_packing(config.metadata_store.packing, "storage.metadata.packing");
    if (!config.replication || !config.metadata_write_copies || !config.write_copies)
        throw std::runtime_error("replication must be nonzero");
    if (config.write_copies > config.replication)
        throw std::runtime_error("dht.write_copies must be <= dht.replicas");
    if (config.write_stall.count() <= 0)
        throw std::runtime_error("dht.write_stall_ms must be > 0");
    if (!config.data_inflight_bytes || !config.data_viewer_reserve_bytes ||
        config.data_viewer_reserve_bytes >= config.data_inflight_bytes)
        throw std::runtime_error(
            "dht.data_inflight_bytes must exceed nonzero data_viewer_reserve_bytes");
    // Release must be below the pressure point or pressure never clears.
    // Zero slowdown disables the mechanism.
    if (config.io_pressure_slowdown_percent &&
        config.io_pressure_release_percent >= config.io_pressure_slowdown_percent)
        throw std::runtime_error("dht.io_pressure_release_percent must be below "
                                 "dht.io_pressure_slowdown_percent");
    // A zero expectation would make every operation infinitely slow.
    if (config.io_pressure_slowdown_percent && !config.io_pressure_overhead_ms &&
        !config.io_pressure_per_mib_ms)
        throw std::runtime_error("dht.io_pressure_overhead_ms and dht.io_pressure_per_mib_ms "
                                 "cannot both be zero");
    if (config.io_pressure_slowdown_percent && !config.io_pressure_min_background)
        throw std::runtime_error("dht.io_pressure_min_background must be at least 1: the loader is "
                                 "bounded under pressure, never stopped");
    if (config.extent_size > config.data_inflight_bytes - config.data_viewer_reserve_bytes)
        throw std::runtime_error("dht DATA non-viewer capacity must fit one complete extent");
    // Unlike DATA's bounded owner set, the metadata floor is any-node and may
    // exceed 31 copies in a large cluster.
    if (config.replication > 31)
        throw std::runtime_error("dht.replicas must be <= 31");
    if (config.read_ahead_extents > 64)
        throw std::runtime_error("read-ahead must be <= 64");
    if (!config.retention_check_batch_size || !config.retention_check_concurrency)
        throw std::runtime_error(
            "dht.retention_check_batch_size and dht.retention_check_concurrency must be nonzero");
    if (config.retention_check_batch_size * 32 + 4 > config.max_frame_size)
        throw std::runtime_error("dht.retention_check_batch_size must fit one have_objects request "
                                 "within max_frame_size");
    if (config.connect_timeout.count() < 100 || config.metadata_cache.count() < 0)
        throw std::runtime_error("invalid network/cache timeout");
    if (config.upnp.discovery_timeout < std::chrono::milliseconds(100) ||
        config.upnp.discovery_timeout > std::chrono::seconds(30))
        throw std::runtime_error("network.upnp.discovery_timeout_ms must be 100..30000");
    if (config.external_ip.timeout < std::chrono::milliseconds(100) ||
        config.external_ip.timeout > std::chrono::seconds(30))
        throw std::runtime_error("network.external_ip.timeout_ms must be 100..30000");
    if (config.connectivity_check.timeout < std::chrono::milliseconds(100) ||
        config.connectivity_check.timeout > std::chrono::seconds(30))
        throw std::runtime_error("network.connectivity_check.timeout_ms must be 100..30000");
    if (config.max_frame_size < size_t{4} * 1024 || config.max_frame_size > 4ULL * 1024 * 1024)
        throw std::runtime_error("network.max_frame_size must be 4K..4M");
    if (config.heartbeat.count() <= 0 || config.dead_after.count() <= 0)
        throw std::runtime_error("network heartbeat and dead_after must be > 0");
    if (config.metadata_cache > std::chrono::seconds(5))
        throw std::runtime_error("metadata cache must be <= 5000ms");
    if (config.metadata_materialization_cache_bytes < 8ULL * 1024 * 1024 ||
        config.metadata_materialization_cache_bytes > 4ULL * 1024 * 1024 * 1024)
        throw std::runtime_error("dht.metadata_materialization_cache_bytes must be 8M..4G");
    if (config.fuse.entry_timeout > std::chrono::seconds(5) ||
        config.fuse.attr_timeout > std::chrono::seconds(5) ||
        config.fuse.negative_timeout > std::chrono::seconds(5))
        throw std::runtime_error("fuse kernel cache timeouts must be <= 5000ms");
    if (config.fuse.spool_path && config.fuse.spool_path->empty())
        throw std::runtime_error("fuse.spool_path must not be empty");
    if (config.fuse.operation_journal_path && config.fuse.operation_journal_path->empty())
        throw std::runtime_error("fuse.operation_journal_path must not be empty");
    if (!config.fuse.max_pending_write_bytes ||
        config.fuse.max_pending_write_bytes > 4ULL * 1024 * 1024 * 1024)
        throw std::runtime_error("fuse.max_pending_write_bytes must be 1..4G");
    if (config.fuse.max_operation_metadata_bytes < 512 ||
        config.fuse.max_operation_metadata_bytes > 4ULL * 1024 * 1024 * 1024)
        throw std::runtime_error("fuse.max_operation_metadata_bytes must be 512..4G");
    const auto fuse_max = std::chrono::seconds(30);
    const auto positive = [](std::chrono::milliseconds value) { return value.count() > 0; };
    if (!positive(config.fuse.absolute_request_timeout) ||
        config.fuse.absolute_request_timeout > fuse_max)
        throw std::runtime_error("fuse.absolute_request_timeout_ms must be 1..30000");
    const std::array fuse_timeouts{
        config.fuse.timeouts.lookup, config.fuse.timeouts.namespace_mutation,
        config.fuse.timeouts.read,   config.fuse.timeouts.write,
        config.fuse.timeouts.sync,   config.fuse.timeouts.lifecycle};
    for (auto timeout : fuse_timeouts) {
        if (!positive(timeout) || timeout > config.fuse.absolute_request_timeout)
            throw std::runtime_error(
                "fuse operation timeouts must be >0 and <= absolute_request_timeout_ms");
    }
    if (config.fuse.request_workers < 6 || config.fuse.request_workers > 256)
        throw std::runtime_error("fuse.request_workers must be 6..256");
    if (!config.fuse.commit_workers || config.fuse.commit_workers > 64)
        throw std::runtime_error("fuse.commit_workers must be 1..64");
    if (config.fuse.publication_quiet < std::chrono::milliseconds(0) ||
        config.fuse.publication_quiet > std::chrono::seconds(30))
        throw std::runtime_error("fuse.publication_quiet_ms must be 0..30000");
    if (!config.fuse.viewer_weight || config.fuse.viewer_weight > 10000 ||
        !config.fuse.loader_weight || config.fuse.loader_weight > 10000)
        throw std::runtime_error("fuse viewer_weight and loader_weight must be 1..10000");
    // A zero repair weight would stop repair whenever the node is busy.
    if (!config.maintenance.foreground_weight || config.maintenance.foreground_weight > 10000 ||
        !config.maintenance.repair_weight || config.maintenance.repair_weight > 10000)
        throw std::runtime_error(
            "maintenance foreground_weight and repair_weight must be 1..10000");
    constexpr uint64_t publication_chunk = 256ULL * 1024;
    if (config.fuse.publication_quantum_bytes < publication_chunk ||
        config.fuse.publication_quantum_bytes > 1024ULL * 1024 * 1024 ||
        config.fuse.publication_quantum_bytes % publication_chunk ||
        config.fuse.publication_quantum_bytes < config.extent_size ||
        config.fuse.publication_quantum_bytes % config.extent_size)
        throw std::runtime_error(
            "fuse.publication_quantum_bytes must be an extent-size multiple from extent_size..1G");
    if (config.fuse.publication_inflight_bytes < config.fuse.publication_quantum_bytes ||
        config.fuse.publication_inflight_bytes > 16ULL * 1024 * 1024 * 1024 ||
        config.fuse.publication_inflight_bytes % config.fuse.publication_quantum_bytes)
        throw std::runtime_error(
            "fuse.publication_inflight_bytes must be a quantum multiple from quantum..16G");
    if (!config.fuse.publication_pipeline_bytes)
        config.fuse.publication_pipeline_bytes = std::min<uint64_t>(
            config.fuse.publication_quantum_bytes, static_cast<uint64_t>(config.extent_size) * 2);
    if (config.fuse.publication_pipeline_bytes < config.extent_size ||
        config.fuse.publication_pipeline_bytes > config.fuse.publication_quantum_bytes ||
        config.fuse.publication_pipeline_bytes % config.extent_size ||
        config.fuse.publication_pipeline_bytes / config.extent_size > 8)
        throw std::runtime_error(
            "fuse.publication_pipeline_bytes must be an extent-size multiple from "
            "extent_size..min(publication_quantum_bytes, 8 extents)");
    // Fit the open writers' worst case (one filling buffer plus pipeline each)
    // into the loader reserve, avoiding hold-and-wait between publications
    // (soft; see FuseConfig::publication_max_open_writers). Never below
    // commit_workers: an idle worker is worse than a slightly overcommitted
    // reserve, and the no-progress deadline still bounds the wait.
    if (!config.fuse.publication_max_open_writers) {
        const auto per_writer =
            static_cast<uint64_t>(config.extent_size) + config.fuse.publication_pipeline_bytes;
        config.fuse.publication_max_open_writers = static_cast<size_t>(std::max<uint64_t>(
            config.fuse.commit_workers, config.runtime.loader_memory_reserve_bytes / per_writer));
    }
    if (!config.fuse.max_pending_requests || config.fuse.max_pending_requests > 65536 ||
        !config.fuse.max_pending_operations || config.fuse.max_pending_operations > 65536)
        throw std::runtime_error("fuse pending queue limits must be 1..65536");
    if (!config.fuse.namespace_batch_operations ||
        config.fuse.namespace_batch_operations > config.fuse.max_pending_operations)
        throw std::runtime_error(
            "fuse.namespace_batch_operations must be 1..max_pending_operations");
    if (!config.fuse.namespace_batch_bytes ||
        config.fuse.namespace_batch_bytes > 64ULL * 1024 * 1024)
        throw std::runtime_error("fuse.namespace_batch_bytes must be 1..64M");
    if (!config.fuse.max_spool_bytes)
        throw std::runtime_error("fuse.max_spool_bytes must be nonzero");
    if (config.fuse.max_operation_journal_bytes < 4096)
        throw std::runtime_error("fuse.max_operation_journal_bytes must be at least 4096");
    if (config.fuse.read_ahead_extents > 64)
        throw std::runtime_error("fuse.read_ahead_extents must be <= 64");
    if (config.fuse.watchdog_interval < std::chrono::milliseconds(50))
        throw std::runtime_error("fuse.watchdog_interval_ms must be >= 50ms");
    if (config.extent_size < size_t{1024} * 1024 || config.extent_size > 64ULL * 1024 * 1024)
        throw std::runtime_error("extent size must be 1M..64M");
    if (config.catalogue.api.enabled && !config.catalogue.api.port)
        throw std::runtime_error("catalogue.api.port must be nonzero");
    if (config.catalogue.api.max_request_bytes < 1024)
        throw std::runtime_error("catalogue.api.max_request_bytes must be >= 1K");
    if (!config.catalogue.api.workers || config.catalogue.api.workers > 256)
        throw std::runtime_error("catalogue.api.workers must be 1..256");
    if (!config.catalogue.api.control_workers || config.catalogue.api.control_workers > 64)
        throw std::runtime_error("catalogue.api.control_workers must be 1..64");
    // Password checks run scrypt on the control lane; they may never fill it.
    if (config.session.max_concurrent_password_checks >= config.catalogue.api.control_workers)
        throw std::runtime_error(
            "session.max_concurrent_password_checks must be below catalogue.api.control_workers");
    if (!config.catalogue.api.max_connections || config.catalogue.api.max_connections > 65536)
        throw std::runtime_error("catalogue.api.max_connections must be 1..65536");
    if (!config.catalogue.api.max_queued_requests ||
        config.catalogue.api.max_queued_requests > 65536)
        throw std::runtime_error("catalogue.api.max_queued_requests must be 1..65536");
    if (!config.catalogue.api.staging_chunks || config.catalogue.api.staging_chunks > 64)
        throw std::runtime_error("catalogue.api.staging_chunks must be 1..64");
    if (config.catalogue.api.client_io_timeout < std::chrono::seconds(1) ||
        config.catalogue.api.client_io_timeout > std::chrono::minutes(5))
        throw std::runtime_error("catalogue.api.client_io_timeout_ms must be 1000..300000");
    if (config.catalogue.api.client_stall_timeout < std::chrono::seconds(1) ||
        config.catalogue.api.client_stall_timeout > std::chrono::minutes(10))
        throw std::runtime_error("catalogue.api.client_stall_timeout_ms must be 1000..600000");
    if (config.catalogue.api.client_stall_timeout < config.catalogue.api.client_io_timeout)
        throw std::runtime_error("catalogue.api.client_stall_timeout_ms must be at least "
                                 "catalogue.api.client_io_timeout_ms");
    if (config.catalogue.api.stream_chunk_bytes < size_t{16} * 1024 ||
        config.catalogue.api.stream_chunk_bytes > 4ULL * 1024 * 1024)
        throw std::runtime_error("catalogue.api.stream_chunk_bytes must be 16K..4M");
    if (config.catalogue.api.compression.level < 1 || config.catalogue.api.compression.level > 9)
        throw std::runtime_error("catalogue.api.compression_level must be 1..9");
    if (config.catalogue.api.compression.min_bytes < 64)
        throw std::runtime_error("catalogue.api.compression_min_bytes must be >= 64");
    if (config.catalogue.api.compression.max_asset_bytes > 64ULL * 1024 * 1024)
        throw std::runtime_error("catalogue.api.compression_max_asset_bytes must be <= 64M");
    if (config.maintenance.no_progress_backoff < std::chrono::milliseconds(500) ||
        config.maintenance.no_progress_backoff > std::chrono::hours(1))
        throw std::runtime_error("maintenance.no_progress_backoff_ms must be 500..3600000");
    if (config.maintenance.convergence_settle < std::chrono::milliseconds(0) ||
        config.maintenance.convergence_settle > std::chrono::minutes(5))
        throw std::runtime_error("maintenance.convergence_settle_ms must be 0..300000");
    if (config.maintenance.convergence_max_delay < config.maintenance.convergence_settle ||
        config.maintenance.convergence_max_delay > std::chrono::hours(1))
        throw std::runtime_error(
            "maintenance.convergence_max_delay_ms must be convergence_settle_ms..3600000");
    if (config.maintenance.scrub_interval < std::chrono::minutes(1) ||
        config.maintenance.scrub_interval > std::chrono::hours(24 * 365))
        throw std::runtime_error("maintenance.scrub_interval_ms must be 60000..31536000000");
    if (config.ingest.staging_path.empty())
        config.ingest.staging_path = config.state_path / "tmp" / "ingest";
    if (config.ingest.enabled && !config.catalogue.scanner.enabled)
        throw std::runtime_error("ingest requires catalogue.scanner.enabled");
    if (config.ingest.staging_limit < 1024ULL * 1024)
        throw std::runtime_error("ingest.staging_limit must be >= 1M");
    if (config.ingest.copy_chunk_bytes < 64ULL * 1024 ||
        config.ingest.copy_chunk_bytes > 8ULL * 1024 * 1024)
        throw std::runtime_error("ingest.copy_chunk_bytes must be 64K..8M");
    if (config.ingest.checkpoint_bytes < config.ingest.copy_chunk_bytes ||
        config.ingest.checkpoint_bytes > 4ULL * 1024 * 1024 * 1024)
        throw std::runtime_error("ingest.checkpoint_bytes must be >= copy_chunk_bytes and <= 4G");
    if (config.ingest.blocked_retry < std::chrono::milliseconds(500) ||
        config.ingest.blocked_retry > std::chrono::minutes(10))
        throw std::runtime_error("ingest.blocked_retry_ms must be 500..600000");
    if (config.ingest.max_concurrent_jobs < 1 || config.ingest.max_concurrent_jobs > 64)
        throw std::runtime_error("ingest.max_concurrent_jobs must be 1..64");
    if (config.torrent.enabled && !config.torrent.listen_port)
        throw std::runtime_error("torrent.listen_port must be nonzero");
    if (config.torrent.enabled && !config.ingest.enabled)
        throw std::runtime_error("torrent requires ingest.enabled");
#if !MACHA_HAVE_BOOKS
    if (config.books.enabled)
        throw std::runtime_error(
            "books.enabled: this build has no book support (MACHA_ENABLE_BOOKS was off)");
#endif
    if (config.books.conversion.enabled && !config.books.enabled)
        throw std::runtime_error("books.conversion requires books.enabled");
    if (config.books.conversion.enabled) {
        const auto& conversion = config.books.conversion;
        if (conversion.mobitool.empty() || !conversion.mobitool.is_absolute())
            throw std::runtime_error("books.conversion.mobitool must be an absolute path");
        if (conversion.max_concurrent < 1 || conversion.max_concurrent > 16)
            throw std::runtime_error("books.conversion.max_concurrent must be 1..16");
        if (conversion.timeout < std::chrono::seconds(10) ||
            conversion.timeout > std::chrono::hours(2))
            throw std::runtime_error("books.conversion.timeout_ms must be 10000..7200000");
        if (conversion.cache_limit < 64ULL * 1024 * 1024)
            throw std::runtime_error("books.conversion.cache_limit must be at least 64M");
    }
    // Plugin presence is a runtime fact: without libmacha-torrent the
    // subsystem shows unavailable in Status and /api/v1/torrents/* answers 503.
    if (!config.torrent.max_active || config.torrent.max_active > 64)
        throw std::runtime_error("torrent.max_active must be 1..64");
    for (const auto& provider : config.torrent.search_providers) {
        if (!provider.enabled)
            continue;
        if (provider.name.empty())
            throw std::runtime_error("torrent.search.providers requires a non-empty name");
        if (provider.type != "torznab")
            throw std::runtime_error("unsupported torrent search provider type: " + provider.type);
        if (!provider.url.starts_with("http://") && !provider.url.starts_with("https://"))
            throw std::runtime_error("torrent search provider URL must use http or https");
        if (!provider.max_results || provider.max_results > 1000)
            throw std::runtime_error("torrent search provider max_results must be 1..1000");
    }
    if (!config.live.channels || config.live.channels > 64)
        throw std::runtime_error("live.channels must be 1..64");
    if (config.live.sources.size() > 32)
        throw std::runtime_error("live.sources must be at most 32");
    std::set<std::string_view> live_names;
    for (const auto& source : config.live.sources) {
        if (!live_source_name(source.name))
            throw std::runtime_error(
                "a live source's name must be letters a-z, digits and '-': \"" + source.name +
                "\"");
        if (!live_names.insert(source.name).second)
            throw std::runtime_error("two live sources are named " + source.name);
        if (!SocketPluginProcess::can_reach(source.socket.native()))
            throw std::runtime_error("live source " + source.name +
                                     ": socket must be an absolute path a socket address can hold");
    }
    if (config.streaming.enabled && !config.catalogue.api.enabled)
        throw std::runtime_error("streaming requires catalogue.api.enabled");
    if (!config.streaming.max_sessions || config.streaming.max_sessions > 1024)
        throw std::runtime_error("streaming.max_sessions must be 1..1024");
    if (config.streaming.max_video_transcodes > config.streaming.max_sessions ||
        config.streaming.max_audio_transcodes > config.streaming.max_sessions)
        throw std::runtime_error("streaming transcode limits cannot exceed max_sessions");
    if (!config.streaming.video_decoder_threads || config.streaming.video_decoder_threads > 16)
        throw std::runtime_error("streaming.video_decoder_threads must be 1..16");
    if (config.streaming.session_idle < std::chrono::seconds(30))
        throw std::runtime_error("streaming.session_idle_ms must be >= 30000");
    if (config.streaming.session_unused_idle < std::chrono::seconds(30))
        throw std::runtime_error("streaming.session_unused_idle_ms must be >= 30000");
    // No ordering check against session_idle: the reaper takes the lesser.
    if (config.session.anonymous_ttl < std::chrono::minutes(1))
        throw std::runtime_error("session.anonymous_ttl_ms must be >= 60000");
    if (!config.session.max_sessions || config.session.max_sessions > 1'000'000)
        throw std::runtime_error("session.max_sessions must be 1..1000000");
    // Scheme, host, optional port; no path, since clients treat it as an origin.
    if (!config.catalogue.api.advertised_endpoint.empty()) {
        const auto& endpoint = config.catalogue.api.advertised_endpoint;
        const auto scheme_end = endpoint.find("://");
        if (scheme_end == std::string::npos)
            throw std::runtime_error(
                "catalogue.api.advertised_endpoint must be a URL including a scheme, "
                "e.g. https://node.example:7438");
        const auto scheme = endpoint.substr(0, scheme_end);
        if (scheme != "http" && scheme != "https")
            throw std::runtime_error(
                "catalogue.api.advertised_endpoint scheme must be http or https");
        const auto authority = endpoint.substr(scheme_end + 3);
        if (authority.empty())
            throw std::runtime_error("catalogue.api.advertised_endpoint must include a host");
        if (authority.find('/') != std::string::npos)
            throw std::runtime_error(
                "catalogue.api.advertised_endpoint must not include a path: a proxy fronting "
                "the API at a subpath is not supported");
        if (authority.find('?') != std::string::npos || authority.find('#') != std::string::npos)
            throw std::runtime_error(
                "catalogue.api.advertised_endpoint must not include a query or fragment");
        // IPv6 literals must be bracketed to separate the port.
        const auto close = authority.find(']');
        const auto host_part =
            authority.front() == '[' ? authority.substr(0, close + 1) : authority;
        if (authority.front() == '[' && close == std::string::npos)
            throw std::runtime_error(
                "catalogue.api.advertised_endpoint has an unterminated IPv6 literal");
        const auto port_sep = authority.find(':', authority.front() == '[' ? close : 0);
        if (port_sep != std::string::npos) {
            const auto port = authority.substr(port_sep + 1);
            if (port.empty() || port.find_first_not_of("0123456789") != std::string::npos ||
                std::stoul(port) == 0 || std::stoul(port) > 65535)
                throw std::runtime_error("catalogue.api.advertised_endpoint has an invalid port");
        }
        if (host_part.empty() || host_part == "[]")
            throw std::runtime_error("catalogue.api.advertised_endpoint must include a host");
    }
    if (config.streaming.pipeline_idle < std::chrono::seconds(10))
        throw std::runtime_error("streaming.pipeline_idle_ms must be >= 10000");
    if (config.streaming.startup_timeout < std::chrono::milliseconds(1000) ||
        config.streaming.startup_timeout > std::chrono::minutes(2))
        throw std::runtime_error("streaming.startup_timeout_ms must be 1000..120000");
    if (config.streaming.startup_no_progress < std::chrono::milliseconds(1000) ||
        config.streaming.startup_no_progress > std::chrono::minutes(2))
        throw std::runtime_error("streaming.startup_no_progress_ms must be 1000..120000");
    if (config.streaming.start_wait_max < std::chrono::milliseconds(1000) ||
        config.streaming.start_wait_max > std::chrono::minutes(5))
        throw std::runtime_error("streaming.start_wait_max_ms must be 1000..300000");
    if (config.streaming.start_failed_retention < std::chrono::seconds(1) ||
        config.streaming.start_failed_retention > std::chrono::minutes(30))
        throw std::runtime_error("streaming.start_failed_retention_ms must be 1000..1800000");
    if (config.streaming.segment_duration < std::chrono::milliseconds(1000) ||
        config.streaming.segment_duration > std::chrono::seconds(20))
        throw std::runtime_error("streaming.segment_duration_ms must be 1000..20000");
    if (config.streaming.max_ahead_segments < 2 || config.streaming.max_ahead_segments > 120)
        throw std::runtime_error("streaming.max_ahead_segments must be 2..120");
    if (config.streaming.segment_hold_window < 1 || config.streaming.segment_hold_window > 120)
        throw std::runtime_error("streaming.segment_hold_window must be 1..120");
    if (config.streaming.max_session_holds < 1 || config.streaming.max_session_holds > 64)
        throw std::runtime_error("streaming.max_session_holds must be 1..64");
    if (config.streaming.max_concurrent_holds < 1 || config.streaming.max_concurrent_holds > 4096)
        throw std::runtime_error("streaming.max_concurrent_holds must be 1..4096");
    // Bounded by client patience (hls.js time-to-first-byte is 10 s); the range
    // is wider for other clients, the default encodes ours.
    if (config.streaming.segment_timeout < std::chrono::milliseconds(1000) ||
        config.streaming.segment_timeout > std::chrono::seconds(20))
        throw std::runtime_error("streaming.segment_timeout_ms must be 1000..20000");
    if (config.streaming.segment_memory_bytes < 4ULL * 1024 * 1024 ||
        config.streaming.segment_memory_bytes > 4ULL * 1024 * 1024 * 1024)
        throw std::runtime_error("streaming.segment_memory_bytes must be 4M..4G");
    if (config.streaming.probe_bytes < 256ULL * 1024 ||
        config.streaming.probe_bytes > 64ULL * 1024 * 1024)
        throw std::runtime_error("streaming.probe_bytes must be 256K..64M");
    if (config.streaming.probe_analyze_duration < std::chrono::milliseconds(250) ||
        config.streaming.probe_analyze_duration > std::chrono::seconds(30))
        throw std::runtime_error("streaming.probe_analyze_duration_ms must be 250..30000");
    if (config.streaming.probe_timeout < std::chrono::seconds(2) ||
        config.streaming.probe_timeout > std::chrono::minutes(2))
        throw std::runtime_error("streaming.probe_timeout_ms must be 2000..120000");
    if (!config.streaming.temp_path)
        config.streaming.temp_path = config.state_path / "tmp" / "playback";
    if (config.catalogue.scanner.interval < std::chrono::seconds(10))
        throw std::runtime_error("catalogue.scanner.interval_ms must be >= 10000");
    if (config.catalogue.scanner.rescan_debounce < std::chrono::seconds(1) ||
        config.catalogue.scanner.rescan_debounce > std::chrono::minutes(10))
        throw std::runtime_error("catalogue.scanner.rescan_debounce_ms must be 1000..600000");
    if (config.catalogue.scanner.rescan_max_delay < std::chrono::seconds(1))
        throw std::runtime_error("catalogue.scanner.rescan_max_delay_ms must be >= 1000");
    if (config.catalogue.scanner.rescan_max_delay < config.catalogue.scanner.rescan_debounce)
        throw std::runtime_error(
            "catalogue.scanner.rescan_max_delay_ms must be >= rescan_debounce_ms");
    if (!config.catalogue.scanner.max_provider_requests_per_scan ||
        config.catalogue.scanner.max_provider_requests_per_scan > 10000)
        throw std::runtime_error(
            "catalogue.scanner.max_provider_requests_per_scan must be 1..10000");
    if (config.catalogue.scanner.provider_batch_delay < std::chrono::seconds(1) ||
        config.catalogue.scanner.provider_batch_delay > std::chrono::hours(1))
        throw std::runtime_error("catalogue.scanner.provider_batch_delay_ms must be 1000..3600000");
    const auto validate_provider_roots = [](std::string_view name, bool enabled,
                                            const std::vector<std::string>& roots) {
        if (!enabled)
            return;
        if (roots.empty())
            throw std::runtime_error("catalogue.scanner.providers." + std::string(name) +
                                     ".roots must not be empty");
        for (const auto& root : roots) {
            if (root.empty() || root.front() != '/')
                throw std::runtime_error("catalogue.scanner.providers." + std::string(name) +
                                         ".roots must contain absolute paths");
        }
    };
    validate_provider_roots("movies", config.catalogue.scanner.movies.enabled,
                            config.catalogue.scanner.movies.roots);
    validate_provider_roots("tv", config.catalogue.scanner.tv.enabled,
                            config.catalogue.scanner.tv.roots);
    validate_provider_roots("music", config.catalogue.scanner.music.enabled,
                            config.catalogue.scanner.music.roots);
    validate_provider_roots("books", config.catalogue.scanner.books.enabled,
                            config.catalogue.scanner.books.roots);
    if (config.catalogue.scanner.books.enabled &&
        config.catalogue.scanner.books.openlibrary.enabled) {
        const auto& ol = config.catalogue.scanner.books.openlibrary;
        if (ol.contact.empty())
            throw std::runtime_error(
                "catalogue.scanner.providers.books.openlibrary.contact is required");
        if (ol.cover_size != "S" && ol.cover_size != "M" && ol.cover_size != "L")
            throw std::runtime_error(
                "catalogue.scanner.providers.books.openlibrary.cover_size must be S, M or L");
    }
    if (config.catalogue.scanner.max_artwork_bytes < size_t{64} * 1024 ||
        config.catalogue.scanner.max_artwork_bytes > 128ULL * 1024 * 1024)
        throw std::runtime_error("catalogue.scanner.max_artwork_bytes must be 64K..128M");
    if (config.catalogue.scanner.music.enabled &&
        config.catalogue.scanner.music.musicbrainz.enabled &&
        config.catalogue.scanner.music.musicbrainz.contact.empty())
        throw std::runtime_error(
            "catalogue.scanner.providers.music.musicbrainz.contact is required");
    if (config.catalogue.scanner.enabled && config.catalogue.scanner.music.enabled &&
        config.catalogue.scanner.music.discogs.enabled &&
        !config.catalogue.scanner.music.discogs.token_file)
        throw std::runtime_error("catalogue.scanner.providers.music.discogs.token_file is required "
                                 "when Discogs is enabled");
    if (config.catalogue.scanner.enabled && config.catalogue.scanner.movies.enabled &&
        config.catalogue.scanner.movies.tmdb.enabled &&
        !config.catalogue.scanner.movies.tmdb.token_file)
        throw std::runtime_error("catalogue.scanner.providers.movies.tmdb.token_file is required "
                                 "when movie scanning is enabled");
    if (config.catalogue.scanner.enabled && config.catalogue.scanner.tv.enabled &&
        config.catalogue.scanner.tv.tmdb.enabled && !config.catalogue.scanner.tv.tmdb.token_file)
        throw std::runtime_error("catalogue.scanner.providers.tv.tmdb.token_file is required when "
                                 "TV scanning is enabled");
    if (config.hydration.interval < std::chrono::milliseconds(10))
        throw std::runtime_error("hydration.interval_ms must be >= 10ms");
    if (config.hydration.active_timeout < std::chrono::milliseconds(1000))
        throw std::runtime_error("hydration.active_timeout_ms must be >= 1000ms");
    if (!config.hydration.max_inflight || config.hydration.max_inflight > 64)
        throw std::runtime_error("hydration.max_inflight must be 1..64");
    if (config.hydration.catalogue_lookahead > 16)
        throw std::runtime_error("hydration.catalogue_lookahead must be <= 16");
    for (const auto* engine : {&config.hydration.read_ahead, &config.hydration.current_file,
                               &config.hydration.catalogue}) {
        if (engine->enabled && (!engine->priority || engine->priority > 1000000))
            throw std::runtime_error("hydration engine priority must be 1..1000000");
    }
    if (config.maintenance.interval < std::chrono::milliseconds(50))
        throw std::runtime_error("maintenance interval must be >= 50ms");
    if (config.maintenance.cpu_target <= 0.0 || config.maintenance.cpu_target > 1.0)
        throw std::runtime_error("maintenance cpu_target must be > 0 and <= 1");
    if (config.maintenance.busy_bandwidth_fraction < 0.0 ||
        config.maintenance.busy_bandwidth_fraction > 1.0 ||
        config.maintenance.idle_bandwidth_fraction < 0.0 ||
        config.maintenance.idle_bandwidth_fraction > 1.0 ||
        config.maintenance.scrub_fraction < 0.0 || config.maintenance.scrub_fraction > 1.0)
        throw std::runtime_error("maintenance fractions must be between 0 and 1");
}

} // namespace

uint64_t parse_size(const std::string& value) {
    size_t split = 0;
    while (split < value.size() && std::isdigit(static_cast<unsigned char>(value[split])))
        ++split;
    if (!split)
        throw std::runtime_error("invalid size: " + value);

    uint64_t number = 0;
    auto [end, error] = std::from_chars(value.data(), value.data() + split, number);
    if (error != std::errc{} || end != value.data() + split)
        throw std::runtime_error("invalid size: " + value);

    auto suffix = value.substr(split);
    std::transform(suffix.begin(), suffix.end(), suffix.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    uint64_t multiplier = 1;
    if (suffix.empty() || suffix == "b")
        multiplier = 1;
    else if (suffix == "k" || suffix == "kb" || suffix == "kib")
        multiplier = 1ULL << 10;
    else if (suffix == "m" || suffix == "mb" || suffix == "mib")
        multiplier = 1ULL << 20;
    else if (suffix == "g" || suffix == "gb" || suffix == "gib")
        multiplier = 1ULL << 30;
    else if (suffix == "t" || suffix == "tb" || suffix == "tib")
        multiplier = 1ULL << 40;
    else
        throw std::runtime_error("invalid size suffix: " + suffix);

    if (number > std::numeric_limits<uint64_t>::max() / multiplier)
        throw std::runtime_error("size overflows uint64: " + value);
    return number * multiplier;
}

Endpoint parse_endpoint(const std::string& value, uint16_t default_port) {
    if (value.empty())
        throw std::runtime_error("empty endpoint");

    Endpoint endpoint;
    if (value.front() == '[') {
        auto close = value.find(']');
        if (close == std::string::npos)
            throw std::runtime_error("bad endpoint: " + value);
        endpoint.host = value.substr(1, close - 1);
        if (close + 1 == value.size()) {
            endpoint.port = default_port;
        } else {
            if (value[close + 1] != ':')
                throw std::runtime_error("bad endpoint: " + value);
            auto port = parse_unsigned(value.substr(close + 2), "port");
            if (!port || port > 65535)
                throw std::runtime_error("bad port");
            endpoint.port = static_cast<uint16_t>(port);
        }
        return endpoint;
    }

    auto colon = value.rfind(':');
    if (colon == std::string::npos || value.find(':') != colon) {
        endpoint.host = value;
        endpoint.port = default_port;
        return endpoint;
    }

    endpoint.host = value.substr(0, colon);
    auto port = parse_unsigned(value.substr(colon + 1), "port");
    if (!port || port > 65535)
        throw std::runtime_error("bad port");
    endpoint.port = static_cast<uint16_t>(port);
    return endpoint;
}

Config normalize_config(Config c) {
    if (c.metadata_store.path.empty() && !c.state_path.empty())
        c.metadata_store.path = c.state_path / "metadata-objects";
    if (!c.plugin_path && !kDefaultPluginDir.empty())
        c.plugin_path = std::filesystem::path(kDefaultPluginDir);
    validate(c);
    return c;
}

std::string_view tristate_name(Tristate value) noexcept {
    switch (value) {
    case Tristate::yes:
        return "true";
    case Tristate::no:
        return "false";
    case Tristate::automatic:
        return "auto";
    }
    return "auto";
}

Tristate parse_tristate(std::string_view value, const char* what) {
    std::string lower(value);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "true" || lower == "yes" || lower == "on")
        return Tristate::yes;
    if (lower == "false" || lower == "no" || lower == "off")
        return Tristate::no;
    if (lower == "auto")
        return Tristate::automatic;
    throw std::runtime_error(std::string(what) + " must be true, false or auto (got '" +
                             std::string(value) + "')");
}

std::vector<std::string> configuration_warnings(const Config& config) {
    std::vector<std::string> out;
    if (config.hosts_extents == Tristate::no && !config.storage_backends.empty())
        out.emplace_back("storage.data is configured but this node hosts no extents; the "
                         "backends will drain and stay empty");
    if (config.hosts_extents == Tristate::yes && config.inbound_capable == Tristate::no)
        out.emplace_back("extents hosted here are reachable from inbound-capable peers only");
    if (config.inbound_capable == Tristate::no) {
        std::vector<std::string> irrelevant;
        if (!config.advertise_host.empty())
            irrelevant.emplace_back("network.advertise");
        if (config.upnp.enabled)
            irrelevant.emplace_back("network.upnp");
        if (config.external_ip.enabled)
            irrelevant.emplace_back("network.external_ip");
        if (config.connectivity_check.enabled)
            irrelevant.emplace_back("network.connectivity_check");
        if (!irrelevant.empty()) {
            std::string list;
            for (const auto& item : irrelevant)
                list += (list.empty() ? "" : ", ") + item;
            out.emplace_back("network.inbound_capable is false, so " + list +
                             (irrelevant.size() == 1 ? " is" : " are") +
                             " irrelevant: peers never dial this node");
        }
    }
    return out;
}

} // namespace macha
