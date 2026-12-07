// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// `vecosim-cli serve` as a child process: a crash inside an FMU ends the process
// without Finished and leaves the crash line in stderr and the log; the engine stops when the process that started it
// ends, and ends at once if an FMU hangs then. POSIX only: the tests need the process to run while the test talks to it.

#include <chrono>
#include <csignal>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "cli_process.h"
#include "cli_test_support.h"
#include "support/engine_link_test_client.h"
#include "support/temp_directory.h"

namespace vecosim::cli {
namespace {

#ifndef _WIN32

namespace proto = link::proto;
using engine::test::ReadFile;
using engine::test::RealParameter;
using test::CliProcess;
using test::Contains;
using namespace std::chrono_literals;

class ServeProcessTest : public ::testing::Test {
   protected:
    // The arguments of serve; the parent is the test process unless a shell adds its own PID.
    [[nodiscard]] std::vector<std::string> Arguments(const std::filesystem::path& ssd, const bool with_parent = true) const {
        std::vector<std::string> arguments {"serve",          ssd.u8string(), "--control", client_.ControlEndpoint(), "--data", client_.DataEndpoint(), "--log-file",
                                            Log().u8string(), "--pacing",     "unlimited"};
        if (with_parent) {
            arguments.insert(arguments.end(), {"--parent-pid", std::to_string(getpid())});
        }
        return arguments;
    }

    [[nodiscard]] std::vector<std::string> TokenVariable() const { return {std::string(link::kSessionTokenVariable) + "=" + client_.Token().Hex()}; }

    // Hello, Load, Ready.
    void LoadAndWaitUntilReady() {
        ASSERT_TRUE(client_.WaitFor([](const auto& message) { return message.has_hello(); }));
        client_.Send(vecosim::test::LoadCommand());
        ASSERT_TRUE(client_.WaitForState(proto::ENGINE_STATE_READY));
    }

    [[nodiscard]] std::filesystem::path Folder() const { return temp_.Path() / "system"; }

    [[nodiscard]] std::filesystem::path Log() const { return temp_.Path() / "engine.log"; }

    // An engine started by a shell is no child of the test; it is killed in any case, in case it hangs.
    void KillOrphanedEngine() const {
        const auto hello = client_.WaitFor([](const auto& message) { return message.has_hello(); }, 0ms);
        if (hello && hello->hello().pid() > 0) {
            kill(static_cast<pid_t>(hello->hello().pid()), SIGKILL);
        }
    }

    vecosim::test::TempDirectory temp_;
    mutable vecosim::test::EngineLinkTestClient client_;
};

TEST_F(ServeProcessTest, ACrashEndsTheEngineWithoutFinished) {
    // The GUI reads the crash line from stderr or the log.
    CliProcess engine(Arguments(test::WriteVisualizerSystem(Folder(), "1", {RealParameter("crash_at", 0.3)})), temp_.Path() / "crash", TokenVariable());
    LoadAndWaitUntilReady();

    client_.Send(vecosim::test::RunCommand());

    EXPECT_EQ(engine.Wait(), 128 + SIGSEGV);
    std::this_thread::sleep_for(200ms);
    EXPECT_FALSE(client_.WaitForFinished(0ms));
    EXPECT_TRUE(Contains(engine.Err(), "sensor: fmi2DoStep at t = 0.2")) << engine.Err();
    EXPECT_TRUE(Contains(ReadFile(Log()), "sensor: fmi2DoStep at t = 0.2")) << ReadFile(Log());
}

TEST_F(ServeProcessTest, TheEngineStopsCleanlyWhenItsParentEnds) {
    // A shell starts the engine with its own PID as the parent and exits two seconds later; the death
    // signal (Linux) or the parent watch stops the run, and Finished still reaches the GUI.
    const std::string command = R"("$0" "$@" --parent-pid $$ & sleep 2)";
    std::vector<std::string> arguments {"-c", command, VECOSIM_CLI_EXECUTABLE};
    const std::vector<std::string> serve = Arguments(test::WriteVisualizerSystem(Folder(), "600"), false);
    arguments.insert(arguments.end(), serve.begin(), serve.end());
    arguments.back() = "realtime";
    CliProcess shell(arguments, temp_.Path() / "shell", TokenVariable(), "/bin/sh");
    LoadAndWaitUntilReady();
    client_.Send(vecosim::test::RunCommand());
    ASSERT_TRUE(client_.WaitForState(proto::ENGINE_STATE_RUNNING));

    EXPECT_EQ(shell.Wait(), 0);
    const auto finished = client_.WaitForFinished(5s);

    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_INTERRUPTED);
    EXPECT_EQ(finished->exit_code(), 130);
    KillOrphanedEngine();
}

TEST_F(ServeProcessTest, AHangingEngineEndsWhenItsParentIsGone) {
    // `hang_at` keeps the engine inside fmi2DoStep; without the GUI, it ends itself after the timeout.
    const std::string command = R"("$0" "$@" --parent-pid $$ & sleep 2)";
    std::vector<std::string> arguments {"-c", command, VECOSIM_CLI_EXECUTABLE};
    const std::vector<std::string> serve = Arguments(test::WriteVisualizerSystem(Folder(), "600", {RealParameter("hang_at", 0.3)}), false);
    arguments.insert(arguments.end(), serve.begin(), serve.end());
    CliProcess shell(arguments, temp_.Path() / "shell", TokenVariable(), "/bin/sh");
    LoadAndWaitUntilReady();
    client_.Send(vecosim::test::RunCommand());
    ASSERT_TRUE(client_.WaitForData([](const auto& items) { return !items.empty(); }));
    std::this_thread::sleep_for(300ms);
    EXPECT_FALSE(client_.WaitForFinished(0ms)) << "the FMU hangs";

    EXPECT_EQ(shell.Wait(), 0);

    const auto deadline = std::chrono::steady_clock::now() + 15s;
    while (!Contains(ReadFile(Log()), "the engine ends at once") && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(100ms);
    }
    EXPECT_TRUE(Contains(ReadFile(Log()), "The run did not stop within 5 s after the GUI ended; the engine ends at once.")) << ReadFile(Log());
    KillOrphanedEngine();
}

#endif

}  // namespace
}  // namespace vecosim::cli
