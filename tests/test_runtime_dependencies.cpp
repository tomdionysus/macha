// SPDX-License-Identifier: GPL-3.0-or-later
#include "process_allocator.hpp"
#include "test_backend_support.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/log.h>
}

#if defined(__linux__)
#include <features.h>
#if defined(__GLIBC__)
#include <malloc.h>
#define MACHA_TEST_GLIBC 1
#endif
#endif
// Under a sanitizer, malloc is the sanitizer's: glibc's arena bound does not
// apply and is reported unsupported.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#undef MACHA_TEST_GLIBC
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#undef MACHA_TEST_GLIBC
#endif
#endif

using namespace macha::test_support;

MACHA_FAST_TEST("runtime_dependencies", test_glibc_allocator_arena_limit_is_hard) {
    bool rejected_zero = false;
    try {
        (void)configure_process_allocator(0);
    } catch (const std::invalid_argument&) {
        rejected_zero = true;
    }
    CHECK(rejected_zero);
    const auto policy = configure_process_allocator(2);
#if defined(MACHA_TEST_GLIBC)
    REQUIRE(policy.supported);
    REQUIRE(policy.arena_max == 2);

    auto arena_count = [] {
        auto* stream = std::tmpfile();
        REQUIRE(stream != nullptr);
        REQUIRE(malloc_info(0, stream) == 0);
        REQUIRE(std::fflush(stream) == 0);
        REQUIRE(std::fseek(stream, 0, SEEK_END) == 0);
        const auto length = std::ftell(stream);
        REQUIRE(length >= 0);
        REQUIRE(std::fseek(stream, 0, SEEK_SET) == 0);
        std::string xml(static_cast<size_t>(length), '\0');
        if (!xml.empty())
            REQUIRE(std::fread(xml.data(), 1, xml.size(), stream) == xml.size());
        REQUIRE(std::fclose(stream) == 0);
        size_t count = 0;
        for (size_t at = 0; (at = xml.find("<heap nr=", at)) != std::string::npos; at += 9)
            ++count;
        return count;
    };

    for (int wave = 0; wave < 3; ++wave) {
        TestGate hold;
        std::vector<std::jthread> workers;
        workers.reserve(16);
        for (int i = 0; i < 16; ++i) {
            workers.emplace_back([&, i] {
                std::vector<uint8_t> allocation(4 * 1024 * 1024);
                for (size_t page = 0; page < allocation.size(); page += 4096)
                    allocation[page] = static_cast<uint8_t>(i + wave);
                hold.enter_and_wait();
            });
        }
        REQUIRE(hold.wait_for_entries(16));
        CHECK(arena_count() <= 2);
        hold.open();
        workers.clear();
    }
    CHECK(arena_count() <= 2);
#else
    CHECK(!policy.supported);
    CHECK(policy.arena_max == 2);
#endif
}

MACHA_FAST_TEST("runtime_dependencies", test_allocator_usage_follows_allocations) {
    const auto before = process_allocator_usage();
#if defined(MACHA_TEST_GLIBC)
    REQUIRE(before.has_value());
    // Small blocks come from the heaps; one far above the mmap threshold is its
    // own mapping. Both count as in use until freed.
    std::vector<std::unique_ptr<uint8_t[]>> blocks;
    for (int i = 0; i < 128; ++i) {
        blocks.emplace_back(new uint8_t[64 * 1024]);
        blocks.back()[0] = static_cast<uint8_t>(i);
    }
    std::unique_ptr<uint8_t[]> large(new uint8_t[64 * 1024 * 1024]);
    large[0] = 1;
    const auto held = process_allocator_usage();
    REQUIRE(held.has_value());
    CHECK(held->in_use_bytes >= before->in_use_bytes + 72 * 1024 * 1024);
    CHECK(held->mapped_bytes >= before->mapped_bytes + 64 * 1024 * 1024);
    CHECK(held->heap_bytes >= held->in_use_bytes - held->mapped_bytes);
    blocks.clear();
    large.reset();
    const auto after = process_allocator_usage();
    REQUIRE(after.has_value());
    CHECK(after->in_use_bytes + 64 * 1024 * 1024 <= held->in_use_bytes);
    CHECK(after->mapped_bytes + 64 * 1024 * 1024 <= held->mapped_bytes);
#else
    CHECK(!before.has_value());
#endif
}

MACHA_FAST_TEST("runtime_dependencies", test_ffmpeg_log_bridge) {
    auto capture = std::make_shared<CapturingLogger>(LogLevel::info);
    Log::set_logger(capture);
    configure_ffmpeg_logging(FfmpegLogLevel::debug);
    av_log(nullptr, AV_LOG_DEBUG, "runtime dependency FFmpeg debug\n");
    av_log(nullptr, AV_LOG_TRACE, "filtered runtime dependency FFmpeg trace\n");
    CHECK(capture->records.size() == 1);
    if (!capture->records.empty()) {
        CHECK(capture->records.front().first == LogLevel::debug);
        CHECK(capture->records.front().second.find("runtime dependency FFmpeg debug") !=
              std::string::npos);
    }
    configure_ffmpeg_logging(FfmpegLogLevel::error);
    Log::set_logger(std::make_shared<ConsoleLogger>(LogLevel::info));
}

MACHA_FAST_TEST("runtime_dependencies", test_advertised_api_endpoint_is_validated) {
    // Clients build every request URL from this string verbatim, so a
    // malformed one is rejected at startup rather than failing far away.
    TempDir t;
    auto keyfile = (t.path() / "key").string();
    auto write = [&](const std::string& endpoint) {
        auto yaml = t.path() / "node.yaml";
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "storage:\n  data:\n    backends:\n"
            << "      - path: " << (t.path() / "d1").string() << "\n"
            << "        limit: 10G\n"
            << "  metadata:\n    path: " << (t.path() / "ctl").string() << "\n"
            << "    limit: 1G\n"
            << "catalogue:\n  api:\n    enabled: true\n"
            << "    advertised_endpoint: " << endpoint << "\n";
        out.close();
        return yaml;
    };
    auto rejected = [&](const std::string& endpoint) {
        try {
            (void)load_yaml_config(write(endpoint));
            return false;
        } catch (const std::exception&) {
            return true;
        }
    };

    // A host on its own is not an origin: the client cannot know the scheme.
    CHECK(rejected("media.example.net:7438"));
    CHECK(rejected("//media.example.net"));
    // A client treating this as an origin would drop the path.
    CHECK(rejected("https://media.example.net/macha"));
    CHECK(rejected("https://media.example.net:443/"));
    // An unbracketed IPv6 literal cannot be parsed back out of a URL.
    CHECK(rejected("http://2001:db8::1:7438"));
    CHECK(rejected("http://"));

    // A TLS proxy on the implicit port, the same with it stated, and a plain
    // port-forwarded node.
    for (const auto* accepted : {"https://media.example.net", "https://media.example.net:443",
                                 "http://media.example.net:7438", "http://[2001:db8::1]:7438"}) {
        auto config = load_yaml_config(write(accepted));
        CHECK(config.catalogue.api.advertised_endpoint == accepted);
    }
}

// custody names a credential, and only a name; without the mapping the node has no
// custody.
MACHA_FAST_TEST("runtime_dependencies", test_yaml_custody_names_a_credential) {
    TempDir t;
    auto yaml = t.path() / "custody.yaml";
    auto write = [&](const std::string& custody) {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << (t.path() / "key").string() << "\n"
            << "storage:\n  hosts_extents: false\n  metadata:\n    limit: 1G\n"
            << "bootstrap:\n  - seed1.example:7437\n"
            << custody;
        out.close();
        return yaml;
    };
    auto rejected = [&](const std::string& custody) {
        try {
            (void)load_yaml_config(write(custody));
            return false;
        } catch (const std::exception&) {
            return true;
        }
    };

    const auto none = load_yaml_config(write(""));
    CHECK(none.custody.credential.empty());
    CHECK(none.custody.credentials_directory.empty());

    const auto named = load_yaml_config(write("custody:\n  credential: macha-custody\n"));
    CHECK(named.custody.credential == "macha-custody");
    CHECK(named.custody.credentials_directory.empty());

    const auto directed = load_yaml_config(
        write("custody:\n  credential: macha-custody\n  credentials_directory: /run/creds\n"));
    CHECK(directed.custody.credentials_directory == "/run/creds");

    CHECK(rejected("custody:\n  credentials_directory: /run/creds\n"));
    CHECK(rejected("custody:\n  credential: \"\"\n"));
    CHECK(rejected("custody:\n  credential: /etc/credstore/macha-custody\n"));
    CHECK(rejected("custody:\n  credential: macha-custody\n  root: abc\n"));
}

MACHA_FAST_TEST("runtime_dependencies", test_yaml_edge_node_needs_no_data_backends) {
    // An edge node: storage.hosts_extents false and no storage.data at all.
    // The metadata store stays required and is defaulted as usual.
    TempDir t;
    auto keyfile = (t.path() / "key").string();
    auto yaml = t.path() / "edge.yaml";
    {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "storage:\n"
            << "  hosts_extents: false\n"
            << "  metadata:\n"
            << "    limit: 1G\n"
            << "network:\n"
            << "  inbound_capable: auto\n"
            << "bootstrap:\n"
            << "  - seed1.example:7437\n";
    }
    const auto config = load_yaml_config(yaml);
    CHECK(config.storage_backends.empty());
    CHECK(config.hosts_extents == Tristate::no);
    CHECK(config.inbound_capable == Tristate::automatic);
    CHECK(config.metadata_store.path == t.path() / "state" / "metadata-objects");

    // The same file with hosts_extents true is refused: it has nowhere to host.
    {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "storage:\n"
            << "  hosts_extents: true\n"
            << "bootstrap:\n"
            << "  - seed1.example:7437\n";
    }
    bool refused = false;
    try {
        (void)load_yaml_config(yaml);
    } catch (const std::runtime_error& error) {
        refused =
            std::string(error.what()).find("storage.hosts_extents is true") != std::string::npos;
    }
    CHECK(refused);
}

MACHA_FAST_TEST("runtime_dependencies", test_yaml_refuses_a_repair_weight_of_zero) {
    // A zero repair weight would stop repair whenever the node is busy.
    TempDir t;
    auto keyfile = (t.path() / "key").string();
    auto yaml = t.path() / "node.yaml";
    auto write = [&](const char* weight) {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "storage:\n"
            << "  hosts_extents: false\n"
            << "  metadata:\n"
            << "    limit: 1G\n"
            << "maintenance:\n"
            << "  repair_weight: " << weight << "\n"
            << "bootstrap:\n"
            << "  - seed1.example:7437\n";
    };
    write("1");
    CHECK(load_yaml_config(yaml).maintenance.repair_weight == 1);
    write("0");
    bool refused = false;
    try {
        (void)load_yaml_config(yaml);
    } catch (const std::runtime_error& error) {
        refused =
            std::string(error.what()).find("repair_weight must be 1..10000") != std::string::npos;
    }
    CHECK(refused);
}

MACHA_FAST_TEST("runtime_dependencies", test_yaml_reads_and_bounds_the_client_stall_timeout) {
    // How long a response body may wait on a reader that has stopped reading.
    TempDir t;
    const auto yaml = t.path() / "node.yaml";
    const auto refusal = [&](const std::string& api) -> std::string {
        std::ofstream(yaml) << "state_path: " << (t.path() / "state").string() << "\n"
                            << "key_file: " << (t.path() / "key").string() << "\n"
                            << "storage:\n  hosts_extents: false\n  metadata:\n    limit: 1G\n"
                            << "bootstrap:\n  - seed1.example:7437\n"
                            << "catalogue:\n  api:\n" << api;
        try {
            (void)load_yaml_config(yaml);
        } catch (const std::runtime_error& error) {
            return error.what();
        }
        return {};
    };
    CHECK(Config{}.catalogue.api.client_stall_timeout == std::chrono::minutes(5));
    CHECK(refusal("    client_stall_timeout_ms: 600000\n").empty());
    CHECK(load_yaml_config(yaml).catalogue.api.client_stall_timeout == std::chrono::minutes(10));
    const std::string range = "catalogue.api.client_stall_timeout_ms must be 1000..600000";
    CHECK(refusal("    client_stall_timeout_ms: 999\n").find(range) != std::string::npos);
    CHECK(refusal("    client_stall_timeout_ms: 600001\n").find(range) != std::string::npos);
    // Never shorter than the limit it lengthens.
    CHECK(refusal("    client_io_timeout_ms: 60000\n    client_stall_timeout_ms: 59999\n")
              .find("catalogue.api.client_stall_timeout_ms must be at least "
                    "catalogue.api.client_io_timeout_ms") != std::string::npos);
}

MACHA_FAST_TEST("runtime_dependencies", test_books_enabled_is_the_one_switch_for_books) {
    // books.enabled turns on the books scan provider unless its own block
    // turns it off, and never runs it without books.enabled; conversion
    // needs books; a build without book support refuses books.
    TempDir t;
    const auto keyfile = (t.path() / "key").string();
    const auto yaml = t.path() / "macha.yaml";
    auto write = [&](std::string body) {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "storage:\n  hosts_extents: false\n  metadata:\n    limit: 1G\n"
            << "bootstrap:\n  - seed1.example:7437\n"
            << body;
    };
    const auto refusal = [&]() -> std::string {
        try {
            (void)load_yaml_config(yaml);
        } catch (const std::runtime_error& error) {
            return error.what();
        }
        return {};
    };
    write("");
    CHECK(!load_yaml_config(yaml).books.enabled);
    CHECK(!load_yaml_config(yaml).catalogue.scanner.books.enabled);
    write("catalogue:\n  scanner:\n    providers:\n      books:\n        enabled: true\n");
    CHECK(!load_yaml_config(yaml).catalogue.scanner.books.enabled);
    write("books:\n  conversion:\n    enabled: true\n");
    CHECK(refusal().find("books.conversion requires books.enabled") != std::string::npos);
#if MACHA_HAVE_BOOKS
    write("books:\n  enabled: true\n");
    CHECK(load_yaml_config(yaml).catalogue.scanner.books.enabled);
    write("books:\n  enabled: true\ncatalogue:\n  scanner:\n    providers:\n      books:\n        "
          "enabled: false\n");
    CHECK(!load_yaml_config(yaml).catalogue.scanner.books.enabled);
    write("books:\n  enabled: true\n  conversion:\n    enabled: true\n    mobitool: "
          "/usr/bin/mobitool\n"
          "    cache_limit: 1G\n    timeout_ms: 60000\n    max_concurrent: 2\n");
    const auto converting = load_yaml_config(yaml);
    CHECK(converting.books.conversion.enabled);
    CHECK(converting.books.conversion.cache_limit == 1024ULL * 1024 * 1024);
    CHECK(converting.books.conversion.max_concurrent == 2);
    write("books:\n  enabled: true\n  conversion:\n    enabled: true\n    mobitool: mobitool\n");
    CHECK(refusal().find("must be an absolute path") != std::string::npos);
#else
    write("books:\n  enabled: true\n");
    CHECK(refusal().find("no book support") != std::string::npos);
#endif
}

MACHA_FAST_TEST("runtime_dependencies", test_live_sources_are_read_and_checked) {
    TempDir t;
    const auto yaml = t.path() / "macha.yaml";
    auto write = [&](const std::string& body) {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << (t.path() / "key").string() << "\n"
            << "storage:\n  hosts_extents: false\n  metadata:\n    limit: 1G\n"
            << "bootstrap:\n  - seed1.example:7437\n"
            << body;
    };
    const auto refusal = [&](const std::string& body) -> std::string {
        write(body);
        try {
            (void)load_yaml_config(yaml);
        } catch (const std::runtime_error& error) {
            return error.what();
        }
        return {};
    };
    write("");
    CHECK(load_yaml_config(yaml).live.sources.empty());
    CHECK(load_yaml_config(yaml).live.channels == 4);
    write("live:\n  sources:\n    # - name: news\n");
    CHECK(load_yaml_config(yaml).live.sources.empty());

    write("live:\n  channels: 2\n  sources:\n"
          "    - name: news\n"
          "      settings:\n"
          "        channels:\n"
          "          url: https://lists.example/news.m3u\n"
          "          refresh_seconds: 3600\n"
          "          headers: {X-Code: \"0042\", X-Plain: 0042, X-Ask: yes}\n"
          "        ratio: 1.5\n"
          "        whole: true\n"
          "        nothing: ~\n"
          "        list: [1, two]\n"
          "    - name: sport-2\n"
          "      enabled: false\n"
          "      socket: /run/elsewhere/sport.sock\n");
    const auto live = load_yaml_config(yaml).live;
    CHECK(live.channels == 2);
    REQUIRE(live.sources.size() == 2);
    CHECK(live.sources[0].enabled);
    CHECK(live.sources[0].name == "news");
    CHECK(live.sources[0].socket == "/run/macha-live/http.sock");
    // As JSON, its scalars typed as they are written; no key of it is unknown.
    CHECK(Json(live.sources[0].settings).dump() ==
          Json::parse(R"({"channels":{"url":"https://lists.example/news.m3u",)"
                      R"("refresh_seconds":3600,)"
                      R"("headers":{"X-Code":"0042","X-Plain":"0042","X-Ask":"yes"}},)"
                      R"("ratio":1.5,"whole":true,"nothing":null,"list":[1,"two"]})")
              .dump());
    CHECK(!live.sources[1].enabled);
    CHECK(live.sources[1].socket == "/run/elsewhere/sport.sock");
    CHECK(live.sources[1].settings.empty());

    const auto says = [&](const std::string& body, std::string_view what) {
        return refusal("live:\n" + body).find(what) != std::string::npos;
    };
    CHECK(says("  channels: 0\n", "live.channels must be 1..64"));
    CHECK(says("  channels: 65\n", "live.channels must be 1..64"));
    CHECK(says("  sources: news\n", "live.sources must be a sequence"));
    CHECK(says("  sources:\n    - socket: /run/a.sock\n", "name must be letters"));
    CHECK(says("  sources:\n    - name: News\n", "name must be letters"));
    CHECK(says("  sources:\n    - name: a\n    - name: a\n", "two live sources are named a"));
    CHECK(says("  sources:\n    - name: a\n      socket: a.sock\n", "absolute path"));
    CHECK(says("  sources:\n    - name: a\n      socket: /" + std::string(107, 'a') + "\n",
               "absolute path"));
    CHECK(says("  sources:\n    - name: a\n      settings: text\n", "settings must be a map"));
    CHECK(says("  sources:\n    - name: a\n      sokcet: /run/a.sock\n", "live.sources[0].sokcet"));
    CHECK(says("  sources:\n    - name: a\n      settings: {a: " + std::string(64, '[') +
                   std::string(64, ']') + "}\n",
               "nested too deeply"));
}

MACHA_FAST_TEST("runtime_dependencies", test_yaml_refuses_unknown_keys) {
    // Unknown keys are refused, so a misspelt key cannot silently leave its
    // setting at the default. Each is named, at any depth, including in lists.
    TempDir t;
    auto keyfile = (t.path() / "key").string();
    auto yaml = t.path() / "node.yaml";
    {
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "log_levle: debug\n"
            << "storage:\n"
            << "  hosts_extents: true\n"
            << "  data:\n"
            << "    backends:\n"
            << "      - path: " << (t.path() / "data").string() << "\n"
            << "        limit: 1G\n"
            << "        reserve: 1G\n"
            << "  metadata:\n"
            << "    limit: 1G\n"
            << "streaming:\n"
            << "  startup_timeout: 15000\n"
            << "bootstrap:\n"
            << "  - seed1.example:7437\n";
    }
    std::string message;
    try {
        (void)load_yaml_config(yaml);
    } catch (const std::runtime_error& error) {
        message = error.what();
    }
    CHECK(message.find("unknown configuration keys") != std::string::npos);
    CHECK(message.find("log_levle") != std::string::npos);
    CHECK(message.find("storage.data.backends[0].reserve") != std::string::npos);
    CHECK(message.find("streaming.startup_timeout") != std::string::npos);
    // A key that exists is not reported because a sibling is wrong.
    CHECK(message.find("storage.data.backends[0].limit") == std::string::npos);
}

MACHA_FAST_TEST("runtime_dependencies", test_example_configuration_loads) {
    // The shipped example is installed as the default configuration: the
    // loader accepts it whole, every key and every cross-key rule.
    const auto example = std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "macha.yaml.example";
    REQUIRE(std::filesystem::exists(example));
    std::string message;
    try {
        (void)load_yaml_config(example);
    } catch (const std::exception& error) {
        message = error.what();
    }
    if (!message.empty())
        std::cerr << "macha.yaml.example: " << message << "\n";
    CHECK(message.empty());
}

MACHA_FAST_TEST("runtime_dependencies", test_yaml_config) {
    TempDir t;
#ifdef MACHA_HAVE_LIBTORRENT
    constexpr const char* torrent_enabled = "true";
#else
    constexpr const char* torrent_enabled = "false";
#endif
    auto keyfile = (t.path() / "key").string();
    auto yaml = t.path() / "node.yaml";
    auto state = t.path() / "state";
    auto disk1 = t.path() / "disk1";
    auto disk2 = t.path() / "disk2";
    auto cache_dir = t.path() / "cache";
    auto fuse_spool = t.path() / "fuse-spool";
    auto fuse_journal = t.path() / "fuse-journal" / "operations.log";
    {
        std::ofstream out(yaml);
        out << "state_path: " << state.string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "log_level: WARN\n"
            << "ffmpeg_log_level: DEBUG\n"
            << "storage:\n"
            << "  data:\n"
            << "    backends:\n"
            << "      - path: " << disk1.string() << "\n"
            << "        limit: 10T\n"
            << "        reserve_free: 2G\n"
            << "      - path: " << disk2.string() << "\n"
            << "        limit: 10T\n"
            << "        reserve_free: 2G\n"
            << "    packing:\n"
            << "      threshold: 512K\n"
            << "      target_size: 32M\n"
            << "  metadata:\n"
            << "    path: " << (state / "control").string() << "\n"
            << "    limit: 2G\n"
            << "    packing:\n"
            << "      threshold: 256K\n"
            << "      target_size: 16M\n"
            << "cache:\n"
            << "  path: " << cache_dir.string() << "\n"
            << "  max_blocks: 4096\n"
            << "  prefer_metadata: true\n"
            << "filesystem:\n"
            << "  root_uid: 501\n"
            << "  root_gid: 20\n"
            << "  root_mode: '0750'\n"
            << "fuse:\n"
            << "  allow_other: true\n"
            << "  unmount_if_mounted: true\n"
            << "  spool_path: " << fuse_spool.string() << "\n"
            << "  operation_journal_path: " << fuse_journal.string() << "\n"
            << "  entry_timeout_ms: 375\n"
            << "  attr_timeout_ms: 225\n"
            << "  negative_timeout_ms: 75\n"
            << "  absolute_request_timeout_ms: 14000\n"
            << "  request_workers: 18\n"
            << "  max_pending_requests: 2048\n"
            << "  max_pending_write_bytes: 24M\n"
            << "  commit_workers: 4\n"
            << "  publication_quiet_ms: 425\n"
            << "  viewer_weight: 91\n"
            << "  loader_weight: 9\n"
            << "  publication_quantum_bytes: 32M\n"
            << "  publication_inflight_bytes: 128M\n"
            << "  publication_pipeline_bytes: 32M\n"
            << "  max_pending_operations: 1024\n"
            << "  namespace_batch_operations: 128\n"
            << "  namespace_batch_bytes: 192K\n"
            << "  max_spool_bytes: 7G\n"
            << "  spool_reserve_free: 768M\n"
            << "  hydration_priority: 2500\n"
            << "  read_ahead_extents: 4\n"
            << "  hint_lifetime_ms: 4500\n"
            << "  write_through_cache: false\n"
            << "  fail_closed_mountpoint: true\n"
            << "  watchdog_interval_ms: 650\n"
            << "  timeouts:\n"
            << "    lookup_ms: 900\n"
            << "    namespace_ms: 2200\n"
            << "    read_ms: 8000\n"
            << "    write_ms: 3200\n"
            << "    sync_ms: 4100\n"
            << "    lifecycle_ms: 1700\n"
            << "network:\n"
            << "  listen: 127.0.0.1\n"
            << "  advertise: media.example\n"
            << "  port: 7440\n"
            << "  inbound_capable: false\n"
            << "  failure_domain: site-x\n"
            << "  max_frame_size: 192K\n"
            << "  control_stall_notice_ms: 4100\n"
            << "  data_stall_notice_ms: 88000\n"
            << "  upnp:\n"
            << "    enabled: true\n"
            << "    external_port: 17440\n"
            << "    discovery_timeout_ms: 1800\n"
            << "    lease_seconds: 3600\n"
            << "  external_ip:\n"
            << "    enabled: true\n"
            << "    timeout_ms: 2400\n"
            << "  connectivity_check:\n"
            << "    enabled: true\n"
            << "    timeout_ms: 2600\n"
            << "dht:\n"
            << "  replicas: 3\n"
            << "  metadata_write_copies: 2\n"
            << "  write_copies: 2\n"
            << "  write_stall_ms: 1750\n"
            << "  extent_size: 16M\n"
            << "  data_inflight_bytes: 96M\n"
            << "  data_viewer_reserve_bytes: 24M\n"
            << "  read_ahead: 5\n"
            << "  metadata_materialization_cache_bytes: 96M\n"
            << "bootstrap:\n"
            << "  - seed1.example:7440\n"
            << "  - seed2.example:7440\n"
            << "maintenance:\n"
            << "  interval_ms: 250\n"
            << "  garbage_grace_ms: 1234\n"
            << "  busy_bandwidth_fraction: 0.03\n"
            << "  idle_bandwidth_fraction: 0.60\n"
            << "  foreground_weight: 80\n"
            << "  repair_weight: 20\n"
            << "  cpu_target: 0.40\n"
            << "  scrub_interval_ms: 7776000000\n"
            << "hydration:\n"
            << "  enabled: true\n"
            << "  interval_ms: 75\n"
            << "  active_timeout_ms: 12000\n"
            << "  max_inflight: 6\n"
            << "  catalogue_lookahead: 2\n"
            << "  engines:\n"
            << "    read_ahead: { enabled: true, priority: 1200 }\n"
            << "    current_file: { enabled: true, priority: 650 }\n"
            << "    catalogue: { enabled: true, priority: 250 }\n"
            << "catalogue:\n"
            << "  api:\n"
            << "    enabled: true\n"
            << "    listen: 127.0.0.1\n"
            << "    port: 7441\n"
            << "    token_file: " << (t.path() / "api.token").string() << "\n"
            << "    max_request_bytes: 2M\n"
            << "    workers: 7\n"
            << "    control_workers: 4\n"
            << "    max_connections: 33\n"
            << "    max_queued_requests: 44\n"
            << "    staging_chunks: 3\n"
            << "    slow_request_threshold_ms: 750\n"
            << "    reactor_stall_threshold_ms: 25\n"
            << "    client_io_timeout_ms: 45000\n"
            << "    stream_chunk_bytes: 64K\n"
            << "    keep_alive_max_requests: 42\n"
            << "    keep_alive_idle_timeout_ms: 9000\n"
            << "  scanner:\n"
            << "    enabled: true\n"
            << "    interval_ms: 60000\n"
            << "    rescan_debounce_ms: 12000\n"
            << "    rescan_max_delay_ms: 45000\n"
            << "    max_provider_requests_per_scan: 48\n"
            << "    provider_batch_delay_ms: 15000\n"
            << "    max_artwork_bytes: 6M\n"
            << "    providers:\n"
            << "      movies:\n"
            << "        enabled: true\n"
            << "        roots: [/Movies]\n"
            << "        tmdb:\n"
            << "          enabled: true\n"
            << "          token_file: " << (t.path() / "tmdb.token").string() << "\n"
            << "          language: en-GB\n"
            << "          image_size: w500\n"
            << "      tv:\n"
            << "        enabled: true\n"
            << "        roots: [/TV]\n"
            << "        tmdb:\n"
            << "          enabled: true\n"
            << "          token_file: " << (t.path() / "tmdb.token").string() << "\n"
            << "          language: en-GB\n"
            << "          image_size: w500\n"
            << "      music:\n"
            << "        enabled: true\n"
            << "        roots: [/Music]\n"
            << "        musicbrainz:\n"
            << "          enabled: true\n"
            << "          contact: https://example.test/macha\n"
            << "          cover_size: '500'\n"
            << "        discogs:\n"
            << "          enabled: true\n"
            << "          token_file: " << (t.path() / "discogs.token").string() << "\n"
            << "ingest:\n"
            << "  enabled: true\n"
            << "  staging_path: " << (t.path() / "ingest").string() << "\n"
            << "  staging_limit: 12G\n"
            << "  source_roots: [" << (t.path() / "import").string() << "]\n"
            << "  cleanup:\n"
            << "    delete_owned_source_on_clear: false\n"
            << "    delete_external_source_on_clear: true\n"
            << "    delete_owned_source_on_cancel: false\n"
            << "torrent:\n"
            << "  enabled: " << torrent_enabled << "\n"
            << "  upnp: false\n"
            << "  natpmp: false\n"
            << "  log_level: DEBUG\n"
            << "  search:\n"
            << "    providers:\n"
            << "session:\n"
            << "  allow_anonymous: false\n"
            << "  max_users: 128\n"
            << "  max_concurrent_password_checks: 3\n"
            << "  failed_login_attempts: 7\n"
            << "  failed_login_lockout_ms: 45000\n"
            << "streaming:\n"
            << "  enabled: true\n"
            << "  temp_path: " << (t.path() / "streams").string() << "\n"
            << "  max_sessions: 9\n"
            << "  max_video_transcodes: 2\n"
            << "  max_audio_transcodes: 5\n"
            << "  video_decoder_threads: 3\n"
            << "  session_idle_ms: 60000\n"
            << "  pipeline_idle_ms: 45000\n"
            << "  startup_timeout_ms: 7000\n"
            << "  segment_duration_ms: 3000\n"
            << "  max_ahead_segments: 11\n"
            << "  segment_memory_bytes: 96M\n"
            << "  probe_bytes: 12M\n"
            << "  probe_analyze_duration_ms: 4000\n"
            << "  probe_timeout_ms: 9000\n"
            << "runtime:\n"
            << "  glibc_arena_max: 6\n";
    }

    std::vector<std::string> yaml_args{"macha", "--config", yaml.string()};
    std::vector<char*> yaml_argv;
    for (auto& arg : yaml_args)
        yaml_argv.push_back(arg.data());
    auto yc = parse_config(static_cast<int>(yaml_argv.size()), yaml_argv.data());
    CHECK(yc.state_path == state);
    CHECK(yc.storage_backends.size() == 2);
    CHECK(yc.storage_backends[0].limit == 10ULL * 1024 * 1024 * 1024 * 1024);
    CHECK(yc.storage_backends[0].reserve_free == 2ULL * 1024 * 1024 * 1024);
    CHECK(yc.storage_packing.threshold == 512ULL * 1024);
    CHECK(yc.storage_packing.target_size == 32ULL * 1024 * 1024);
    // torrent.log_level is its own threshold, defaulting to INFO.
    CHECK(yc.torrent.log_level == LogLevel::debug);
    CHECK(Config{}.torrent.log_level == LogLevel::info);
    CHECK(yc.metadata_store.path == state / "control");
    CHECK(yc.metadata_store.limit == 2ULL * 1024 * 1024 * 1024);
    CHECK(yc.metadata_store.packing.threshold == 256ULL * 1024);
    CHECK(yc.metadata_store.packing.target_size == 16ULL * 1024 * 1024);
    CHECK(yc.metadata_materialization_cache_bytes == 96ULL * 1024 * 1024);
    CHECK(yc.cache.path == cache_dir);
    CHECK(yc.cache.max_blocks == 4096);
    CHECK(yc.log_level == LogLevel::warn);
    CHECK(yc.ffmpeg_log_level == FfmpegLogLevel::debug);
    CHECK(yc.fuse.allow_other);
    CHECK(yc.fuse.unmount_if_mounted);
    REQUIRE(yc.fuse.spool_path.has_value());
    CHECK(*yc.fuse.spool_path == fuse_spool);
    REQUIRE(yc.fuse.operation_journal_path.has_value());
    CHECK(*yc.fuse.operation_journal_path == fuse_journal);
    CHECK(yc.fuse.entry_timeout == 375ms);
    CHECK(yc.fuse.attr_timeout == 225ms);
    CHECK(yc.fuse.negative_timeout == 75ms);
    CHECK(yc.fuse.absolute_request_timeout == 14000ms);
    CHECK(yc.fuse.request_workers == 18);
    CHECK(yc.fuse.max_pending_requests == 2048);
    CHECK(yc.fuse.max_pending_write_bytes == 24ULL * 1024 * 1024);
    CHECK(yc.fuse.commit_workers == 4);
    CHECK(yc.fuse.publication_quiet == 425ms);
    CHECK(yc.fuse.viewer_weight == 91);
    CHECK(yc.fuse.loader_weight == 9);
    CHECK(yc.fuse.publication_quantum_bytes == 32ULL * 1024 * 1024);
    CHECK(yc.fuse.publication_inflight_bytes == 128ULL * 1024 * 1024);
    CHECK(yc.fuse.publication_pipeline_bytes == 32ULL * 1024 * 1024);
    CHECK(yc.fuse.max_pending_operations == 1024);
    CHECK(yc.fuse.namespace_batch_operations == 128);
    CHECK(yc.fuse.namespace_batch_bytes == 192 * 1024);
    CHECK(yc.fuse.max_spool_bytes == 7ULL * 1024 * 1024 * 1024);
    CHECK(yc.fuse.spool_reserve_free == 768ULL * 1024 * 1024);
    CHECK(yc.fuse.hydration_priority == 2500);
    CHECK(yc.fuse.read_ahead_extents == 4);
    CHECK(yc.fuse.hint_lifetime == 4500ms);
    CHECK(!yc.fuse.write_through_cache);
    CHECK(yc.fuse.fail_closed_mountpoint);
    CHECK(yc.fuse.watchdog_interval == 650ms);
    CHECK(yc.fuse.timeouts.lookup == 900ms);
    CHECK(yc.fuse.timeouts.namespace_mutation == 2200ms);
    CHECK(yc.fuse.timeouts.read == 8000ms);
    CHECK(yc.fuse.timeouts.write == 3200ms);
    CHECK(yc.fuse.timeouts.sync == 4100ms);
    CHECK(yc.fuse.timeouts.lifecycle == 1700ms);
    CHECK(yc.filesystem.root_uid == 501);
    CHECK(yc.filesystem.root_gid == 20);
    CHECK(yc.filesystem.root_mode == 0750);
    CHECK(yc.bootstrap.size() == 2);
    CHECK(yc.port == 7440);
    CHECK(yc.max_frame_size == 192ULL * 1024);
    CHECK(yc.control_stall_notice == 4100ms);
    CHECK(yc.data_stall_notice == 88000ms);
    CHECK(yc.upnp.enabled);
    CHECK(yc.upnp.external_port == 17440);
    CHECK(yc.upnp.discovery_timeout == 1800ms);
    CHECK(yc.upnp.lease_seconds == 3600);
    CHECK(yc.external_ip.enabled);
    CHECK(yc.external_ip.timeout == 2400ms);
    CHECK(yc.connectivity_check.enabled);
    CHECK(yc.connectivity_check.timeout == 2600ms);
    CHECK(yc.inbound_capable == Tristate::no);
    CHECK(yc.hosts_extents == Tristate::automatic);
    CHECK(yc.metadata_write_copies == 2);
    CHECK(yc.write_copies == 2);
    CHECK(yc.write_stall == 1750ms);
    CHECK(yc.data_inflight_bytes == 96ULL * 1024 * 1024);
    CHECK(yc.data_viewer_reserve_bytes == 24ULL * 1024 * 1024);
    CHECK(yc.maintenance.interval == 250ms);
    CHECK(yc.maintenance.garbage_grace == 1234ms);
    CHECK(yc.maintenance.busy_bandwidth_fraction == 0.03);
    CHECK(yc.maintenance.foreground_weight == 80);
    CHECK(yc.maintenance.repair_weight == 20);
    CHECK(yc.maintenance.scrub_interval == std::chrono::hours(24 * 90));
    CHECK(yc.hydration.enabled);
    CHECK(yc.hydration.interval == 75ms);
    CHECK(yc.hydration.active_timeout == 12000ms);
    CHECK(yc.hydration.max_inflight == 6);
    CHECK(yc.hydration.catalogue_lookahead == 2);
    CHECK(yc.hydration.read_ahead.priority == 1200);
    CHECK(yc.hydration.current_file.priority == 650);
    CHECK(yc.hydration.catalogue.priority == 250);
    CHECK(yc.catalogue.api.enabled);
    CHECK(yc.catalogue.api.listen == "127.0.0.1");
    CHECK(yc.catalogue.api.port == 7441);
    REQUIRE(yc.catalogue.api.token_file.has_value());
    CHECK(*yc.catalogue.api.token_file == t.path() / "api.token");
    CHECK(yc.catalogue.api.max_request_bytes == 2ULL * 1024 * 1024);
    CHECK(yc.catalogue.api.workers == 7);
    CHECK(yc.catalogue.api.control_workers == 4);
    CHECK(yc.catalogue.api.max_connections == 33);
    CHECK(yc.catalogue.api.max_queued_requests == 44);
    CHECK(yc.catalogue.api.staging_chunks == 3);
    CHECK(yc.catalogue.api.slow_request_threshold == 750ms);
    CHECK(yc.catalogue.api.reactor_stall_threshold == 25ms);
    CHECK(yc.catalogue.api.client_io_timeout == 45000ms);
    CHECK(yc.catalogue.api.stream_chunk_bytes == 64ULL * 1024);
    CHECK(yc.catalogue.api.keep_alive_max_requests == 42);
    CHECK(yc.catalogue.api.keep_alive_idle_timeout == 9000ms);
    CHECK(yc.catalogue.scanner.enabled);
    CHECK(yc.catalogue.scanner.interval == 60000ms);
    CHECK(yc.catalogue.scanner.rescan_debounce == 12000ms);
    CHECK(yc.catalogue.scanner.rescan_max_delay == 45000ms);
    CHECK(yc.catalogue.scanner.max_provider_requests_per_scan == 48);
    CHECK(yc.catalogue.scanner.provider_batch_delay == 15000ms);
    CHECK(yc.catalogue.scanner.movies.roots == std::vector<std::string>{"/Movies"});
    CHECK(yc.catalogue.scanner.tv.roots == std::vector<std::string>{"/TV"});
    CHECK(yc.catalogue.scanner.music.roots == std::vector<std::string>{"/Music"});
    CHECK(yc.catalogue.scanner.max_artwork_bytes == 6ULL * 1024 * 1024);
    REQUIRE(yc.catalogue.scanner.movies.tmdb.token_file.has_value());
    CHECK(*yc.catalogue.scanner.movies.tmdb.token_file == t.path() / "tmdb.token");
    CHECK(yc.catalogue.scanner.movies.tmdb.language == "en-GB");
    CHECK(yc.catalogue.scanner.movies.tmdb.image_size == "w500");
    REQUIRE(yc.catalogue.scanner.tv.tmdb.token_file.has_value());
    CHECK(*yc.catalogue.scanner.tv.tmdb.token_file == t.path() / "tmdb.token");
    CHECK(yc.catalogue.scanner.music.musicbrainz.contact == "https://example.test/macha");
    CHECK(yc.catalogue.scanner.music.musicbrainz.cover_size == "500");
    CHECK(yc.catalogue.scanner.music.discogs.enabled);
    REQUIRE(yc.catalogue.scanner.music.discogs.token_file.has_value());
    CHECK(*yc.catalogue.scanner.music.discogs.token_file == t.path() / "discogs.token");
    CHECK(yc.ingest.enabled);
    CHECK(yc.ingest.staging_path == t.path() / "ingest");
    CHECK(yc.ingest.staging_limit == 12ULL * 1024 * 1024 * 1024);
    CHECK(!yc.ingest.delete_owned_source_on_clear);
    CHECK(yc.ingest.delete_external_source_on_clear);
    CHECK(!yc.ingest.delete_owned_source_on_cancel);
    CHECK(yc.torrent.enabled == (std::string_view(torrent_enabled) == "true"));
    CHECK(yc.torrent.search_providers.empty());
    // Both default to on inside libtorrent, so assert the keys are read.
    CHECK(!yc.torrent.upnp);
    CHECK(!yc.torrent.natpmp);
    CHECK(Config{}.torrent.upnp);
    CHECK(Config{}.torrent.natpmp);
    CHECK(!yc.session.allow_anonymous);
    CHECK(yc.session.max_users == 128);
    CHECK(yc.session.max_concurrent_password_checks == 3);
    CHECK(yc.session.failed_login_attempts == 7);
    CHECK(yc.session.failed_login_lockout == 45000ms);
    CHECK(yc.streaming.enabled);
    REQUIRE(yc.streaming.temp_path.has_value());
    CHECK(*yc.streaming.temp_path == t.path() / "streams");
    CHECK(yc.streaming.max_sessions == 9);
    CHECK(yc.streaming.max_video_transcodes == 2);
    CHECK(yc.streaming.max_audio_transcodes == 5);
    CHECK(yc.streaming.video_decoder_threads == 3);
    auto media_engine = make_libav_media_engine(yc.streaming);
    REQUIRE(media_engine != nullptr);
    CHECK(media_engine->status().video_decoder_threads == 3);
    CHECK(yc.streaming.session_idle == 60000ms);
    CHECK(yc.streaming.pipeline_idle == 45000ms);
    CHECK(yc.streaming.startup_timeout == 7000ms);
    CHECK(yc.streaming.segment_duration == 3000ms);
    CHECK(yc.streaming.max_ahead_segments == 11);
    CHECK(yc.streaming.segment_memory_bytes == 96ULL * 1024 * 1024);
    CHECK(yc.streaming.probe_bytes == 12ULL * 1024 * 1024);
    CHECK(yc.streaming.probe_analyze_duration == 4000ms);
    CHECK(yc.streaming.probe_timeout == 9000ms);
    CHECK(yc.runtime.glibc_arena_max == 6);
    for (const size_t invalid_decoder_threads : {size_t{0}, size_t{17}}) {
        auto invalid = yc;
        invalid.streaming.video_decoder_threads = invalid_decoder_threads;
        bool rejected = false;
        try {
            (void)normalize_config(std::move(invalid));
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(rejected);
    }
    // The advertised API endpoint is an origin; a path is rejected, since a
    // client treating it as an origin would drop it.
    for (const char* invalid_endpoint :
         {"https://node.example/macha", "node.example:7438", "ftp://node.example", "https://",
          "https://node.example:0", "https://node.example:99999", "https://node.example?x=1"}) {
        auto invalid = yc;
        invalid.catalogue.api.advertised_endpoint = invalid_endpoint;
        bool rejected = false;
        try {
            (void)normalize_config(std::move(invalid));
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(rejected);
    }
    // Scheme and host, with or without a port, and a bracketed IPv6 literal
    // are accepted; https here with plain http on the bind is TLS offload.
    for (const char* valid_endpoint :
         {"http://node.example", "https://node.example:443", "http://[2001:db8::1]:7438"}) {
        auto valid = yc;
        valid.catalogue.api.advertised_endpoint = valid_endpoint;
        bool rejected = false;
        try {
            (void)normalize_config(std::move(valid));
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(!rejected);
    }
    for (const size_t invalid_arena_max : {size_t{0}, size_t{65}}) {
        auto invalid = yc;
        invalid.runtime.glibc_arena_max = invalid_arena_max;
        bool rejected = false;
        try {
            (void)normalize_config(std::move(invalid));
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(rejected);
    }

    // Configuration starts from an explicit YAML file; the CLI overrides it.
    std::vector<std::string> override_args{"macha",       "--config",
                                           yaml.string(), "--port",
                                           "8123",        "--replicas",
                                           "5",           "--write-copies",
                                           "3",           "--write-stall",
                                           "1600",        "--read-ahead",
                                           "4",           "--failure-domain",
                                           "site-a",      "--connect-timeout",
                                           "1700",        "--max-frame-size",
                                           "320K",        "--control-stall-notice",
                                           "4200",        "--data-stall-notice",
                                           "90000",       "--metadata-cache",
                                           "125",         "--log-level",
                                           "DEBUG",       "--ffmpeg-log-level",
                                           "WARNING"};
    std::vector<char*> override_argv;
    for (auto& arg : override_args)
        override_argv.push_back(arg.data());
    auto overridden = parse_config(static_cast<int>(override_argv.size()), override_argv.data());
    CHECK(overridden.port == 8123);
    CHECK(overridden.replication == 5);
    CHECK(overridden.write_copies == 3);
    CHECK(overridden.write_stall == 1600ms);
    CHECK(overridden.read_ahead_extents == 4);
    CHECK(overridden.failure_domain == "site-a");
    CHECK(overridden.connect_timeout == 1700ms);
    CHECK(overridden.max_frame_size == 320ULL * 1024);
    CHECK(overridden.control_stall_notice == 4200ms);
    CHECK(overridden.data_stall_notice == 90000ms);
    CHECK(overridden.metadata_cache == 125ms);
    CHECK(overridden.log_level == LogLevel::debug);
    CHECK(overridden.ffmpeg_log_level == FfmpegLogLevel::warning);

    {
        // `storage` must be a mapping; a sequence of backends is refused.
        auto sequence_yaml = t.path() / "storage-sequence.yaml";
        std::ofstream out(sequence_yaml);
        out << "state_path: " << state.string() << "\n"
            << "key_file: " << keyfile << "\n"
            << "storage:\n"
            << "  - path: " << disk1.string() << "\n"
            << "    limit: 10G\n";
        out.close();

        std::vector<std::string> sequence_args{"macha", "--config", sequence_yaml.string()};
        std::vector<char*> sequence_argv;
        for (auto& arg : sequence_args)
            sequence_argv.push_back(arg.data());
        bool rejected = false;
        try {
            (void)parse_config(static_cast<int>(sequence_argv.size()), sequence_argv.data());
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(rejected);
    }

    for (const auto& bad :
         std::vector<std::vector<std::string>>{{"--log-level", "TRACE"}, {"--port", "0"}}) {
        std::vector<std::string> bad_args{"macha", "--config", yaml.string()};
        bad_args.insert(bad_args.end(), bad.begin(), bad.end());
        std::vector<char*> bad_argv;
        for (auto& arg : bad_args)
            bad_argv.push_back(arg.data());
        bool rejected = false;
        try {
            (void)parse_config(static_cast<int>(bad_argv.size()), bad_argv.data());
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(rejected);
    }
}

MACHA_FAST_TEST("runtime_dependencies", test_password_checks_may_never_fill_the_control_lane) {
    TempDir t;
    const auto keyfile = t.path() / "cluster.key";
    write_key(keyfile);
    const auto disk = t.path() / "disk";
    std::filesystem::create_directories(disk);
    const auto parse = [&](size_t control_workers, size_t password_checks) {
        const auto yaml = t.path() / "lanes.yaml";
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile.string() << "\n"
            << "storage:\n"
            << "  data:\n"
            << "    backends:\n"
            << "      - path: " << disk.string() << "\n"
            << "        limit: 10G\n"
            << "catalogue:\n"
            << "  api:\n"
            << "    control_workers: " << control_workers << "\n"
            << "session:\n"
            << "  max_concurrent_password_checks: " << password_checks << "\n";
        out.close();
        std::vector<std::string> args{"macha", "--config", yaml.string()};
        std::vector<char*> argv;
        for (auto& arg : args)
            argv.push_back(arg.data());
        try {
            (void)parse_config(static_cast<int>(argv.size()), argv.data());
            return true;
        } catch (const std::exception&) {
            return false;
        }
    };
    CHECK(parse(4, 2));
    CHECK(parse(3, 2));
    CHECK(!parse(2, 2));
    CHECK(!parse(2, 3));
}

// runtime.memory_bytes is a limit on the configured parts (the metadata
// cache, the ledger caches, the in-flight capacity); 0 is none. Over it, each
// shrinks by the same fraction, the in-flight reserves with it, and the node
// starts.
MACHA_FAST_TEST("runtime_dependencies", test_memory_bytes_is_one_budget) {
    TempDir t;
    const auto keyfile = t.path() / "cluster.key";
    write_key(keyfile);
    const auto disk = t.path() / "disk";
    std::filesystem::create_directories(disk);
    const auto parse = [&](const std::string& runtime) -> std::optional<Config> {
        const auto yaml = t.path() / "memory.yaml";
        std::ofstream out(yaml);
        out << "state_path: " << (t.path() / "state").string() << "\n"
            << "key_file: " << keyfile.string() << "\n"
            << "dht:\n"
            << "  metadata_materialization_cache_bytes: 256M\n"
            << "storage:\n"
            << "  ledger_cache: 64M\n"
            << "  data:\n"
            << "    backends:\n"
            << "      - path: " << disk.string() << "\n"
            << "        limit: 10G\n"
            << "runtime:\n"
            << runtime;
        out.close();
        std::vector<std::string> args{"macha", "--config", yaml.string()};
        std::vector<char*> argv;
        for (auto& arg : args)
            argv.push_back(arg.data());
        try {
            return parse_config(static_cast<int>(argv.size()), argv.data());
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };
    const auto mib = [](uint64_t n) { return n * 1024 * 1024; };
    // 256M + 64M + 768M of parts fit under 2G: unchanged.
    const auto roomy = parse("  memory_bytes: 2G\n");
    REQUIRE(roomy.has_value());
    CHECK(roomy->metadata_materialization_cache_bytes == mib(256));
    CHECK(roomy->runtime.retained_memory_bytes == mib(768));
    // Under 544M (half of 1088M), each part is halved, the reserves too.
    const auto tight = parse("  memory_bytes: 544M\n");
    REQUIRE(tight.has_value());
    CHECK(tight->metadata_materialization_cache_bytes == mib(128));
    CHECK(tight->ledger_cache == mib(32));
    CHECK(tight->runtime.retained_memory_bytes == mib(384));
    CHECK(tight->runtime.viewer_memory_reserve_bytes == mib(96));
    CHECK(tight->metadata_materialization_cache_bytes + tight->ledger_cache +
              tight->runtime.retained_memory_bytes <=
          mib(544));
    // No limit, and a limit beside an explicit in-flight capacity, both start.
    const auto none = parse("  memory_bytes: 0\n");
    REQUIRE(none.has_value());
    CHECK(none->runtime.retained_memory_bytes == mib(768));
    const auto both = parse("  memory_bytes: 900M\n  retained_memory_bytes: 700M\n");
    REQUIRE(both.has_value());
    CHECK(both->runtime.retained_memory_bytes < mib(700));
}

MACHA_HEAVY_TEST("runtime_dependencies", test_embedded_music_metadata_and_artwork) {
    TempDir t;
    auto key = t.path() / "cluster.key";
    write_key(key);
    auto config = config_for(t.path() / "disk", key, free_port());
    config.replication = 1;
    config.metadata_write_copies = 1;
    config.metadata_cache = 20ms;
    auto keys = load_cluster_keys(key);
    Service service(config, keys, test_durability_window);
    service.start();

    service.filesystem().mkdir("/Music", 0755, getuid(), getgid());
    const std::string collection = "/Music/Scutter Full Discography (Albums & Singles 1994-2011)";
    service.filesystem().mkdir(collection, 0755, getuid(), getgid());
    const std::string singles = collection + "/Singles";
    service.filesystem().mkdir(singles, 0755, getuid(), getgid());
    auto fixture_bytes = [](const char* name) {
        auto path = std::filesystem::path(MACHA_TEST_SOURCE_DIR) / "tests" / "fixtures" / name;
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input.good());
        std::string bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
        return Bytes(bytes.begin(), bytes.end());
    };
    auto write_fixture = [&](const std::string& path, const Bytes& bytes) {
        service.filesystem().create_file(path, 0644, getuid(), getgid());
        auto writer = service.filesystem().open_write(path, true);
        REQUIRE(writer->write(0, bytes) == bytes.size());
        writer->commit();
    };

    FakeHttpClient music_probe_http;
    CatalogueMusicProviderConfig music_source_config;
    music_source_config.roots = {"/Music"};
    music_source_config.musicbrainz.enabled = false;
    MusicScanProvider music_source(music_probe_http, music_source_config);

    const std::string tagged_album = singles + "/14 - [1996] I'm Roving The Remixes CDM";
    service.filesystem().mkdir(tagged_album, 0755, getuid(), getgid());
    const std::string tagged_path = tagged_album + "/01 - Completely Wrong.mp3";

    const auto tagged_bytes = fixture_bytes("tagged.mp3");
    const Bytes embedded_cover{
        0x89, 'P',  'N',  'G',  0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 'I',  'H',
        'D',  'R',  0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
        0x00, 0x90, 0x77, 0x53, 0xde, 0x00, 0x00, 0x00, 0x0c, 'I',  'D',  'A',  'T',  0x78,
        0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0xc9, 0xfe, 0x92,
        0xef, 0x00, 0x00, 0x00, 0x00, 'I',  'E',  'N',  'D',  0xae, 0x42, 0x60, 0x82};
    auto with_apic = [](const Bytes& input, const Bytes& cover) {
        if (input.size() < 10 ||
            std::string_view(reinterpret_cast<const char*>(input.data()), 3) != "ID3")
            throw std::runtime_error("tagged MP3 fixture has no ID3 header");
        auto decode_synchsafe = [](const uint8_t* p) -> size_t {
            return (static_cast<size_t>(p[0] & 0x7f) << 21) |
                   (static_cast<size_t>(p[1] & 0x7f) << 14) |
                   (static_cast<size_t>(p[2] & 0x7f) << 7) | static_cast<size_t>(p[3] & 0x7f);
        };
        auto encode_synchsafe = [](size_t n) {
            return std::array<uint8_t, 4>{
                static_cast<uint8_t>((n >> 21) & 0x7f), static_cast<uint8_t>((n >> 14) & 0x7f),
                static_cast<uint8_t>((n >> 7) & 0x7f), static_cast<uint8_t>(n & 0x7f)};
        };
        const auto tag_size = decode_synchsafe(input.data() + 6);
        if (10 + tag_size > input.size())
            throw std::runtime_error("invalid ID3 fixture size");
        Bytes payload{0x03};
        const std::string mime = "image/png";
        payload.insert(payload.end(), mime.begin(), mime.end());
        payload.push_back(0);
        payload.push_back(0x03); // front cover
        payload.push_back(0);    // empty UTF-8 description
        payload.insert(payload.end(), cover.begin(), cover.end());
        Bytes frame{'A', 'P', 'I', 'C'};
        auto frame_size = encode_synchsafe(payload.size());
        frame.insert(frame.end(), frame_size.begin(), frame_size.end());
        frame.push_back(0);
        frame.push_back(0);
        frame.insert(frame.end(), payload.begin(), payload.end());

        Bytes result;
        result.reserve(input.size() + frame.size());
        result.insert(result.end(), input.begin(), input.begin() + 6);
        auto new_tag_size = encode_synchsafe(tag_size + frame.size());
        result.insert(result.end(), new_tag_size.begin(), new_tag_size.end());
        result.insert(result.end(), input.begin() + 10, input.begin() + 10 + tag_size);
        result.insert(result.end(), frame.begin(), frame.end());
        result.insert(result.end(), input.begin() + 10 + tag_size, input.end());
        return result;
    };
    const auto tagged_with_cover = with_apic(tagged_bytes, embedded_cover);
    write_fixture(tagged_path, tagged_with_cover);

    auto tagged_entry = service.filesystem().getattr(tagged_path);
    auto tagged_file =
        music_source.probe_file(service.filesystem(), "/Music", tagged_path, tagged_entry);
    REQUIRE(!tagged_file.candidates.empty());
    REQUIRE(tagged_file.artwork.size() == 1);
    CHECK(tagged_file.artwork.front().role == "cover");
    CHECK(tagged_file.artwork.front().mime_type == "image/png");
    CHECK(tagged_file.artwork.front().bytes == embedded_cover);
    auto tagged_probe = std::optional<MediaProbe>{tagged_file.candidates.front().probe};
    REQUIRE(tagged_probe.has_value());
    CHECK(tagged_probe->artist == "Scutter");
    CHECK(tagged_probe->album == "I'm Roving The Remixes");
    CHECK(tagged_probe->title == "I'm Roving (Progressive Remix)");
    CHECK(tagged_probe->track == 1);
    CHECK(tagged_probe->disc == 1);
    CHECK(tagged_probe->year == 1996);
    CHECK(tagged_probe->musicbrainz_recording_id == std::optional<std::string>{"rec-tagged-1"});
    CHECK(tagged_probe->musicbrainz_release_id == std::optional<std::string>{"rel-tagged-1"});
    CHECK(tagged_probe->musicbrainz_artist_id == std::optional<std::string>{"artist-tagged-1"});

    // Embedded APIC and provider artwork are independent candidates; sharing
    // the role "cover" does not let one replace the other.
    auto music_art_http = std::make_unique<FakeHttpClient>();
    music_art_http->add(
        "/ws/2/release/rel-tagged-1", 200, "application/json",
        R"JSON({"id":"rel-tagged-1","title":"I'm Roving The Remixes","date":"1996-01-01","artist-credit":[{"name":"Scutter","artist":{"id":"artist-tagged-1","name":"Scutter"}}],"release-group":{"id":"rg-tagged-1"},"media":[{"position":1,"tracks":[{"position":1,"title":"I'm Roving (Progressive Remix)","recording":{"id":"rec-tagged-1","title":"I'm Roving (Progressive Remix)"}}]}]})JSON");
    music_art_http->add(
        "coverartarchive.org/release/rel-tagged-1", 200, "application/json",
        R"JSON({"images":[{"front":true,"image":"https://provider.example/cover.jpg","thumbnails":{"500":"https://provider.example/cover.jpg"}}]})JSON");
    const Bytes provider_cover{0xff, 0xd8, 0xff, 0xe0, 0x01, 0x02, 0x03, 0x04};
    music_art_http->add_bytes("provider.example/cover.jpg", 200, "image/jpeg", provider_cover);
    CatalogueScannerConfig music_art_config;
    music_art_config.enabled = true;
    music_art_config.movies.enabled = false;
    music_art_config.tv.enabled = false;
    music_art_config.music.enabled = true;
    music_art_config.music.roots = {tagged_album};
    music_art_config.music.musicbrainz.enabled = true;
    music_art_config.music.musicbrainz.contact = "https://example.test/macha";
    music_art_config.music.discogs.enabled = false;
    music_art_config.max_provider_requests_per_scan = 8;
    CatalogueScanner music_art_scanner(
        service.node(), service.metadata_server(), service.filesystem(), service.catalogue(),
        service.catalogue_hints(), music_art_config, std::move(music_art_http));
    CHECK(music_art_scanner.scan_once() == 1);
    auto music_album = service.catalogue().get("musicbrainz:album:rg-tagged-1");
    REQUIRE(music_album.has_value());
    REQUIRE(music_album->artwork.size() == 2);
    CHECK(std::count_if(music_album->artwork.begin(), music_album->artwork.end(),
                        [](const auto& art) { return art.role == "cover"; }) == 2);
    const auto embedded_id = object_id(embedded_cover);
    const auto provider_id = object_id(provider_cover);
    CHECK(std::any_of(music_album->artwork.begin(), music_album->artwork.end(),
                      [&](const auto& art) { return art.id == embedded_id; }));
    CHECK(std::any_of(music_album->artwork.begin(), music_album->artwork.end(),
                      [&](const auto& art) { return art.id == provider_id; }));
    CHECK(service.store_node().data().has(embedded_id));
    CHECK(service.store_node().data().has(provider_id));
}

MACHA_FAST_TEST("runtime_dependencies", test_probe_failure_reports_why_it_failed) {
    // The engine's failure reason reaches the client unchanged: unreadable
    // bytes may succeed on another node, unparseable bytes will not anywhere.
    struct UnreachableInput : MediaInput {
        uint64_t size() const override {
            return 8ULL * 1024 * 1024;
        }
        size_t read(uint64_t, std::span<uint8_t>, Clock::time_point,
                    std::shared_ptr<std::atomic_bool>) override {
            throw std::runtime_error("extent unavailable: no route to any replica");
        }
    };
    struct BytesInput : MediaInput {
        Bytes bytes;
        uint64_t size() const override {
            return bytes.size();
        }
        size_t read(uint64_t offset, std::span<uint8_t> out, Clock::time_point,
                    std::shared_ptr<std::atomic_bool>) override {
            if (offset >= bytes.size())
                return 0;
            const auto n = std::min<size_t>(out.size(), bytes.size() - offset);
            std::copy_n(bytes.begin() + static_cast<ptrdiff_t>(offset), n, out.begin());
            return n;
        }
    };

    StreamingConfig streaming;
    auto engine = make_libav_media_engine(streaming);
    REQUIRE(engine != nullptr);

    const auto probe_failure = [&](std::function<std::shared_ptr<MediaInput>()> open,
                                   uint64_t size) {
        MediaSource source;
        source.media_id = "macha:test";
        source.logical_path = "/Movies/test.mkv";
        source.size = size;
        source.open = [open](MediaReadPurpose) { return open(); };
        std::optional<MediaFailure> failure;
        try {
            (void)engine->probe(source, 5000ms);
        } catch (const MediaError& error) {
            failure = error.failure();
        } catch (const std::exception&) {
        }
        return failure;
    };

    const auto unreachable =
        probe_failure([] { return std::make_shared<UnreachableInput>(); }, 8ULL * 1024 * 1024);
    REQUIRE(unreachable.has_value());
    CHECK(*unreachable == MediaFailure::unreadable);
    CHECK(media_failure_name(*unreachable) == "source_unreadable");

    auto garbage = std::make_shared<BytesInput>();
    const std::string_view filler = "this is not media, it is only bytes\n";
    while (garbage->bytes.size() < 512 * 1024)
        garbage->bytes.insert(garbage->bytes.end(), filler.begin(), filler.end());
    const auto unsupported = probe_failure([garbage] { return garbage; }, garbage->bytes.size());
    REQUIRE(unsupported.has_value());
    CHECK(*unsupported == MediaFailure::unsupported);
    CHECK(media_failure_name(*unsupported) == "source_unsupported");

    // A source with no reader at all is unreadable, not unparseable.
    MediaSource headless;
    headless.media_id = "macha:test";
    headless.size = 1024;
    std::optional<MediaFailure> headless_failure;
    try {
        (void)engine->probe(headless, 5000ms);
    } catch (const MediaError& error) {
        headless_failure = error.failure();
    } catch (const std::exception&) {
    }
    REQUIRE(headless_failure.has_value());
    CHECK(*headless_failure == MediaFailure::unreadable);
}

MACHA_FAST_TEST("runtime_dependencies", test_aac_encodes_a_standard_channel_configuration) {
    // Uses the real encoder in this build. A channelConfiguration of 0 means a
    // Program Config Element, which Chrome's MP4 parser rejects, so every
    // channel count must encode to a standard configuration.
    const auto* codec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    REQUIRE(codec != nullptr);
    for (int channels = 1; channels <= 8; ++channels) {
        const auto* layout = macha::aac_standard_channel_layout(channels);
        REQUIRE(layout != nullptr);
        auto* enc = avcodec_alloc_context3(codec);
        REQUIRE(enc != nullptr);
        enc->sample_rate = 48000;
        enc->sample_fmt = AV_SAMPLE_FMT_FLTP;
        enc->time_base = AVRational{1, enc->sample_rate};
        // Fragmented MP4 asks for a global header; only then is the extradata
        // carrying the config produced.
        enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        REQUIRE(av_channel_layout_from_string(&enc->ch_layout, layout) == 0);
        const bool opened = avcodec_open2(enc, codec, nullptr) == 0;
        if (!opened) {
            // Refusing a channel count is not the defect under test.
            avcodec_free_context(&enc);
            continue;
        }
        REQUIRE(enc->extradata != nullptr);
        REQUIRE(enc->extradata_size >= 2);
        const auto bits = (static_cast<unsigned>(enc->extradata[0]) << 8) |
                          static_cast<unsigned>(enc->extradata[1]);
        const int configuration = static_cast<int>((bits >> 3) & 0xf);
        CHECK(configuration != 0);
        // Seven channels have no standard configuration; they are carried as
        // 7.1 with the eighth silent, so the count may round up but never down.
        CHECK(enc->ch_layout.nb_channels >= channels);
        avcodec_free_context(&enc);
    }
    // Every count names a layout, with the surround pair at the back.
    CHECK(std::string(macha::aac_standard_channel_layout(6)) == "5.1");
    CHECK(std::string(macha::aac_standard_channel_layout(2)) == "stereo");
    CHECK(std::string(macha::aac_standard_channel_layout(0)) == "stereo");
    CHECK(std::string(macha::aac_standard_channel_layout(12)) == "7.1");
}
