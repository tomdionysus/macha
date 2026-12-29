// SPDX-License-Identifier: GPL-3.0-or-later
//
// macha-metadata-dump and a running node. --objects opens the node's control
// store, whose start-up removes temporary files and truncates an incomplete
// pack tail: on a running node, a write in progress. The tool takes the locks
// the node takes and refuses while the node holds them.
#include "test_framework.hpp"
#include "test_support.hpp"

#include <cstdio>
#include <fstream>
#include <string>
#include <sys/wait.h>

using namespace macha;
using namespace macha::test_support;

namespace {

struct DumpRun {
    int status{-1};
    std::string output;
};

DumpRun run_dump(const std::string& arguments) {
    const std::string command = std::string(MACHA_METADATA_DUMP) + " " + arguments + " 2>&1";
    std::FILE* pipe = ::popen(command.c_str(), "r");
    REQUIRE(pipe != nullptr);
    DumpRun run;
    char buffer[512];
    for (size_t n = 0; (n = std::fread(buffer, 1, sizeof(buffer), pipe)) > 0;)
        run.output.append(buffer, n);
    run.status = ::pclose(pipe);
    return run;
}

bool exited_with(int status, int code) {
    return WIFEXITED(status) && WEXITSTATUS(status) == code;
}

} // namespace

MACHA_FAST_TEST("metadata_dump", test_the_dump_tool_refuses_a_running_nodes_control_store) {
    TestCluster cluster;
    auto config = cluster.node_config("n1");
    seed_founding_accounts(config);
    const auto control = config.state_path / "metadata-objects";
    const auto history = config.state_path / "metadata" / "history.log";
    // --merge-deltas opens the control store whatever the history holds.
    const std::string arguments = config.key_file.string() + " " + history.string() +
                                  " --merge-deltas --objects " + control.string();
    const auto in_progress = control / "packs" / "pack-in-progress.tmp";
    {
        BareNode node(config, cluster.keys());
        node.start();
        // The stores are open, and their locks held, once local state is recovered.
        (void)node.control_store();
        // A pack being written, as a running node's store may hold one.
        std::filesystem::create_directories(in_progress.parent_path());
        std::ofstream(in_progress) << "a write in progress";

        const auto refused = run_dump(arguments);
        CHECK(exited_with(refused.status, 2));
        CHECK(refused.output.find("in use") != std::string::npos);
        CHECK(std::filesystem::exists(in_progress));
        node.stop();
    }

    REQUIRE(std::filesystem::exists(history));
    const auto stopped = run_dump(arguments);
    CHECK(exited_with(stopped.status, 0));
    CHECK(stopped.output.find("history: frames=") != std::string::npos);
}
