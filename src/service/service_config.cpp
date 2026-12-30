// SPDX-License-Identifier: GPL-3.0-or-later
#include "service/service.hpp"

#include "cluster/store_node.hpp"
#include "log.hpp"
#include "media/ffmpeg_log.hpp"

#include <algorithm>

namespace macha {
namespace {

bool same(const LiveConfig& a, const LiveConfig& b) {
    return a.channels == b.channels &&
           std::ranges::equal(a.sources, b.sources, [](const auto& x, const auto& y) {
               return x.enabled == y.enabled && x.name == y.name && x.socket == y.socket &&
                      Json(x.settings).dump() == Json(y.settings).dump();
           });
}

} // namespace

void Service::reload_config() {
    wait_services_ready();
    const auto& config_file = node_.config().config_file;
    if (!config_file) {
        Log::warn("configuration reload requested but this node was not started with --config");
        return;
    }
    auto updated = load_yaml_config(*config_file);
    if (updated.state_path != node_.config().state_path ||
        updated.key_file != node_.config().key_file)
        throw std::runtime_error("state_path/key_file cannot be changed by live reload");
    if (updated.custody.credential != node_.config().custody.credential ||
        updated.custody.credentials_directory != node_.config().custody.credentials_directory)
        throw std::runtime_error("custody changes require a restart");
    if (updated.fuse.spool_path != node_.config().fuse.spool_path ||
        updated.fuse.operation_journal_path != node_.config().fuse.operation_journal_path)
        throw std::runtime_error("FUSE spool/journal paths cannot be changed by live reload");
    if (updated.extent_size != node_.config().extent_size)
        throw std::runtime_error("extent_size cannot be changed for an existing namespace");
    if (updated.replication != node_.config().replication ||
        updated.metadata_write_copies != node_.config().metadata_write_copies)
        throw std::runtime_error(
            "dht.replicas and dht.metadata_write_copies changes require a restart");
    if (updated.runtime.glibc_arena_max != node_.config().runtime.glibc_arena_max)
        throw std::runtime_error("runtime.glibc_arena_max changes require a process restart");
    const auto& current_streaming = node_.config().streaming;
    const bool streaming_restart_required =
        updated.streaming.enabled != current_streaming.enabled ||
        updated.streaming.temp_path != current_streaming.temp_path ||
        updated.streaming.segment_memory_bytes != current_streaming.segment_memory_bytes ||
        updated.streaming.video_decoder_threads != current_streaming.video_decoder_threads ||
        updated.streaming.probe_bytes != current_streaming.probe_bytes ||
        updated.streaming.probe_analyze_duration != current_streaming.probe_analyze_duration ||
        updated.streaming.probe_timeout != current_streaming.probe_timeout;
    const bool live_restart_required = !same(updated.live, node_.config().live);
    Log::set_logger(std::make_shared<ConsoleLogger>(updated.log_level));
    configure_ffmpeg_logging(updated.ffmpeg_log_level);
    if (!progress_.complete())
        throw std::runtime_error("node local state is still recovering");
    // Refuses with nothing changed (a v18 backend, a root another process
    // holds): the reload fails before anything else takes it.
    store_node_->reconfigure(store_node_reload(updated));
    node_.reconfigure_local(updated);
    if (services_ready_.load(std::memory_order_acquire))
        services_->reconfigure(updated);
    if (auto torrents = registry_.torrent())
        torrents->reconfigure(updated.torrent);
    if (streaming_restart_required)
        Log::warn("streaming enable/buffer/probe/path/codec changes require restart; live limits "
                  "were reloaded");
    if (live_restart_required)
        Log::warn("changes under live require a restart");
    Log::info("reloaded storage backends, persistent cache, catalogue scanner, ingest, torrent, "
              "hydration and streaming limits");
}

} // namespace macha
