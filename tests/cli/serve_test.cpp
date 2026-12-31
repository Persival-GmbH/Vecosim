// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// `vecosim-cli serve` in-process: the engine runs on a thread of the
// test, and EngineLinkTestClient plays the GUI on real ZeroMQ sockets. serve_process_test.cpp runs the executable.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "cli/cli_app.h"
#include "cli/interrupt.h"
#include "cli_test_support.h"
#include "cosim/rational.h"
#include "support/engine_link_test_client.h"
#include "support/temp_directory.h"

namespace vecosim::cli {
namespace {

namespace proto = link::proto;
using engine::test::ReadFile;
using engine::test::RealParameter;
using vecosim::test::EngineDataItem;
using namespace std::chrono_literals;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

cosim::Rational TimeOf(const proto::Time& time) { return {time.numerator(), time.denominator()}; }

bool IsTickEnd(const EngineDataItem& item, const std::uint64_t tick) { return item.header.has_tick_end() && item.header.tick_end().tick() == tick; }

bool HasTickEnd(const std::vector<EngineDataItem>& items, const std::uint64_t tick) {
    return std::any_of(items.begin(), items.end(), [tick](const EngineDataItem& item) { return IsTickEnd(item, tick); });
}

// The streams of test::WriteVisualizerSystem().
void ExpectSourceAndSensorStreams(const proto::Loaded& loaded) {
    ASSERT_EQ(loaded.streams_size(), 2);
    EXPECT_EQ(loaded.streams(0).input(), 0U);
    EXPECT_EQ(loaded.streams(0).producer_node(), "source");
    EXPECT_EQ(loaded.streams(0).producer_port(), "OSMPSensorViewOut");
    EXPECT_EQ(loaded.streams(0).message_type(), "SensorView");
    EXPECT_EQ(loaded.streams(1).input(), 1U);
    EXPECT_EQ(loaded.streams(1).producer_node(), "sensor");
    EXPECT_EQ(loaded.streams(1).message_type(), "SensorData");
    ASSERT_TRUE(loaded.has_ground_truth_input());
    EXPECT_EQ(loaded.ground_truth_input(), 0U) << "the SensorView input by default";
    EXPECT_EQ(TimeOf(loaded.stop_time()), cosim::Rational(1));
    EXPECT_EQ(TimeOf(loaded.base_period()), cosim::Rational(1, 10));
}

// Every tick of the 10 Hz system: the source's message, the sensor's message, then the tick end.
void ExpectTicksInOrder(const std::vector<EngineDataItem>& data, const link::SessionToken& token, const std::uint64_t ticks) {
    for (std::uint64_t tick = 1; tick <= ticks; ++tick) {
        const std::size_t first = (tick - 1) * 3;
        ASSERT_LT(first + 2, data.size());
        for (std::uint32_t input = 0; input < 2; ++input) {
            const EngineDataItem& item = data[first + input];
            EXPECT_TRUE(token.Matches(item.header.token()));
            ASSERT_TRUE(item.header.has_frame()) << tick;
            EXPECT_EQ(item.header.frame().input(), input);
            EXPECT_EQ(item.header.frame().tick(), tick);
            EXPECT_EQ(TimeOf(item.header.frame().time()), cosim::Rational(static_cast<std::int64_t>(tick), 10)) << "the end of the producer's step";
        }
        ASSERT_TRUE(IsTickEnd(data[first + 2], tick));
        EXPECT_EQ(TimeOf(data[first + 2].header.tick_end().time()), cosim::Rational(static_cast<std::int64_t>(tick) - 1, 10));
    }
}

/// Runs `vecosim-cli serve` on a thread of the test against an EngineLinkTestClient.
class ServeTest : public ::testing::Test {
   protected:
    void TearDown() override {
        if (engine_.joinable()) {
            stop_ = true;  // a failed test: the engine stops like on Ctrl+C
            engine_.join();
        }
    }

    void Start(const std::filesystem::path& ssd, std::vector<std::string> options = {}) {
        std::vector<std::string> arguments {"serve",          ssd.u8string(), "--control", client_.ControlEndpoint(), "--data", client_.DataEndpoint(), "--log-file",
                                            Log().u8string(), "--parent-pid", "4242"};
        arguments.insert(arguments.end(), options.begin(), options.end());
        token_ = client_.Token().Hex();
        environment_.out = &out_;
        environment_.err = &err_;
        environment_.stop_requested = &stop_;
        environment_.lookup = [this](const char* name) -> const char* { return std::string(name) == link::kSessionTokenVariable && with_token_ ? token_.c_str() : nullptr; };
        environment_.temporary_directory = temp_.Path() / "tmp";
        environment_.is_process_running = [this](std::uint64_t /*pid*/) { return parent_alive_.load(); };
        engine_ = std::thread([this, arguments] { exit_code_ = RunCommandLine(arguments, environment_); });
    }

    int Join() {
        engine_.join();
        return exit_code_;
    }

    // Starts a system and waits until it is loaded and ready.
    void StartReady(const std::filesystem::path& ssd, std::vector<std::string> options = {}) {
        Start(ssd, std::move(options));
        ASSERT_TRUE(client_.WaitFor([](const auto& message) { return message.has_hello(); }));
        client_.Send(vecosim::test::LoadCommand());
        ASSERT_TRUE(client_.WaitForState(proto::ENGINE_STATE_READY));
    }

    [[nodiscard]] std::filesystem::path Folder() const { return temp_.Path() / "system"; }

    [[nodiscard]] std::filesystem::path Output() const { return Folder() / "output"; }

    [[nodiscard]] std::filesystem::path Log() const { return temp_.Path() / "engine.log"; }

    vecosim::test::TempDirectory temp_;
    vecosim::test::EngineLinkTestClient client_;
    std::ostringstream out_;
    std::ostringstream err_;
    std::atomic<bool> stop_ {false};
    std::atomic<bool> parent_alive_ {true};
    bool with_token_ = true;
    std::string token_;
    CliEnvironment environment_;
    int exit_code_ = -1;
    std::thread engine_;
};

TEST_F(ServeTest, RunsASystemAndForwardsTheVisualizedStreams) {
    // Hello, Load, Loaded with the streams, Ready, Run, every message in order, Finished.
    StartReady(test::WriteVisualizerSystem(Folder(), "1"), {"--pacing", "unlimited"});
    client_.Send(vecosim::test::RunCommand());

    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_EQ(Join(), kExitSuccess) << err_.str();

    EXPECT_EQ(finished->result(), proto::RUN_RESULT_COMPLETED);
    EXPECT_EQ(finished->exit_code(), kExitSuccess);
    ASSERT_EQ(finished->trace_files_size(), 1);
    const auto messages = client_.Messages();
    ASSERT_FALSE(messages.empty());
    EXPECT_TRUE(messages.front().has_hello());
    EXPECT_TRUE(messages.back().has_finished()) << "Finished is the last message";
    const proto::Hello& hello = messages.front().hello();
    EXPECT_TRUE(client_.Token().Matches(hello.token()));
    EXPECT_EQ(hello.protocol_version(), link::kProtocolVersion);
    EXPECT_EQ(hello.log_file(), std::filesystem::absolute(Log()).u8string());

    const auto loaded = client_.WaitFor([](const auto& message) { return message.has_loaded(); });
    ASSERT_TRUE(loaded);
    ExpectSourceAndSensorStreams(loaded->loaded());
    EXPECT_EQ(loaded->loaded().pacing(), proto::PACING_UNLIMITED) << "--pacing";

    // Every tick: the source's message, the sensor's message, then the tick end.
    ASSERT_TRUE(client_.WaitForData([](const auto& items) { return HasTickEnd(items, 10); }));
    const auto data = client_.Data();
    ASSERT_EQ(data.size(), 30U);
    ExpectTicksInOrder(data, client_.Token(), 10);

    // The forwarded SensorData are the bytes the trace writer recorded.
    const auto frames = engine::test::ReadRawFrames(std::filesystem::u8path(finished->trace_files(0)));
    ASSERT_EQ(frames.size(), 10U);
    for (std::size_t frame = 0; frame < frames.size(); ++frame) {
        EXPECT_EQ(data[frame * 3 + 1].osi, frames[frame]) << frame;
    }
    EXPECT_TRUE(Contains(engine::test::ReadFile(Log()), "The run completed."));
}

TEST_F(ServeTest, StepsPausesAndChangesThePacingOverTheLink) {
    // Real-time pacing, so the run would take 10 s without the pacing change.
    StartReady(test::WriteVisualizerSystem(Folder(), "10"));

    client_.Send(vecosim::test::StepCommand(0));
    ASSERT_TRUE(client_.WaitForState(proto::ENGINE_STATE_PAUSED));
    ASSERT_TRUE(client_.WaitForData([](const auto& items) { return HasTickEnd(items, 1); }));
    const auto paused = client_.WaitForState(proto::ENGINE_STATE_PAUSED);
    EXPECT_EQ(TimeOf(paused->state_changed().time()), cosim::Rational(0)) << "paused after the tick at t = 0";

    client_.Send(vecosim::test::StepCommand());
    ASSERT_TRUE(client_.WaitForData([](const auto& items) { return HasTickEnd(items, 2); }));
    std::this_thread::sleep_for(300ms);
    EXPECT_FALSE(HasTickEnd(client_.Data(), 3)) << "paused again after one tick";

    client_.Send(vecosim::test::PacingCommand(proto::PACING_UNLIMITED));
    client_.Send(vecosim::test::RunCommand());
    const auto started = std::chrono::steady_clock::now();
    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_LT(std::chrono::steady_clock::now() - started, 8s) << "unlimited pacing";
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_COMPLETED);
    EXPECT_EQ(Join(), kExitSuccess);
    const auto progress = client_.WaitFor([](const auto& message) { return message.has_progress() && message.progress().ticks() == 100; });
    EXPECT_TRUE(progress) << "the last Progress has every tick";
}

TEST_F(ServeTest, ASlowGuiReceivesEveryMessage) {
    // The engine waits for the GUI instead of dropping messages.
    client_.SetDataDelay(20ms);
    StartReady(test::WriteVisualizerSystem(Folder(), "2"), {"--pacing", "unlimited"});
    client_.Send(vecosim::test::RunCommand());

    ASSERT_TRUE(client_.WaitForFinished());
    EXPECT_EQ(Join(), kExitSuccess);
    ASSERT_TRUE(client_.WaitForData([](const auto& items) { return HasTickEnd(items, 20); }));
    EXPECT_EQ(client_.Data().size(), 60U);
}

TEST_F(ServeTest, StopWorksWhileTheEngineWaitsForTheGui) {
    // A GUI that does not read stalls the run once ZeroMQ's queues and the TCP buffers are full; the
    // engine thread waits for queue space, and still stops. One million ticks of small messages are far more than fit.
    client_.PauseData(true);
    StartReady(test::WriteVisualizerSystem(Folder(), "100000"), {"--pacing", "unlimited"});
    client_.Send(vecosim::test::RunCommand());
    const auto last_ticks = [this] {
        std::uint64_t ticks = 0;
        for (const auto& message : client_.Messages()) {
            ticks = message.has_progress() ? message.progress().ticks() : ticks;
        }
        return ticks;
    };
    bool stalled = false;
    const auto deadline = std::chrono::steady_clock::now() + 60s;
    while (!stalled && std::chrono::steady_clock::now() < deadline) {
        const std::uint64_t before = last_ticks();
        std::this_thread::sleep_for(500ms);
        stalled = before > 0 && last_ticks() == before;
    }
    ASSERT_TRUE(stalled) << "the run waits for the GUI";

    client_.Send(vecosim::test::StopCommand());

    const auto finished = client_.WaitForFinished(10s);
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_INTERRUPTED);
    EXPECT_EQ(Join(), kExitInterrupted);
    EXPECT_LT(last_ticks(), 1000000U);
    const auto traces = test::Traces(Output());
    ASSERT_EQ(traces.size(), 1U);
    EXPECT_TRUE(test::FramesInName(traces.front())) << "closed";
}

TEST_F(ServeTest, ForwardsARuntimeErrorAndFails) {
    // The FMU's error is reported with its source; the trace is closed.
    StartReady(test::WriteVisualizerSystem(Folder(), "1", {RealParameter("error_at", 0.3)}), {"--pacing", "unlimited"});
    client_.Send(vecosim::test::RunCommand());

    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_FAILED);
    EXPECT_EQ(finished->exit_code(), kExitRunFailed);
    EXPECT_EQ(Join(), kExitRunFailed);
    const auto error =
        client_.WaitFor([](const auto& message) { return message.has_report() && message.report().severity() == proto::SEVERITY_ERROR && message.report().source() == "sensor"; });
    ASSERT_TRUE(error);
    EXPECT_FALSE(error->report().hint().empty());
    ASSERT_EQ(finished->trace_files_size(), 1);
    EXPECT_TRUE(test::FramesInName(std::filesystem::u8path(finished->trace_files(0))));
}

TEST_F(ServeTest, SaysReadyOnlyAfterEveryNodeIsInitialized) {
    // The nodes are initialized after Loaded. An FMU whose initialization fails ends the run before it ever was
    // ready: the GUI must not have offered Play for a run that cannot start.
    Start(test::WriteTestSystem(Folder(), std::string("1"), {cosim::ParameterValue {"fail_initialization", true, false}}));
    ASSERT_TRUE(client_.WaitFor([](const auto& message) { return message.has_hello(); }));
    client_.Send(vecosim::test::LoadCommand());

    const auto finished = client_.WaitForFinished();

    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_FAILED);
    EXPECT_EQ(Join(), kExitRunFailed);
    const auto messages = client_.Messages();
    EXPECT_TRUE(std::any_of(messages.begin(), messages.end(), [](const auto& message) { return message.has_loaded(); }));
    EXPECT_TRUE(std::none_of(messages.begin(), messages.end(), [](const auto& message) { return vecosim::test::IsState(message, proto::ENGINE_STATE_READY); }));
    EXPECT_TRUE(
        client_.WaitFor([](const auto& message) { return message.has_report() && message.report().severity() == proto::SEVERITY_ERROR && message.report().source() == "sensor"; }));
}

TEST_F(ServeTest, ARunWithoutTicksIsReadyAndCompletesAfterRun) {
    // The end time comes before the sensor's first step ends: no tick, but the run is offered and completes.
    StartReady(test::WriteTestSystem(Folder(), std::string("1/20")));
    client_.Send(vecosim::test::RunCommand());

    const auto finished = client_.WaitForFinished();

    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_COMPLETED);
    EXPECT_EQ(Join(), 0);
}

TEST_F(ServeTest, LoadedNamesThePacingTheRunStartsWith) {
    // --pacing, else the pacing stored in the system, else Real-time limited; the GUI shows it.
    StartReady(test::WriteVisualizerSystem(Folder(), "600"));
    const auto loaded = client_.WaitFor([](const auto& message) { return message.has_loaded(); });
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded->loaded().pacing(), proto::PACING_REAL_TIME_LIMITED);
    client_.Send(vecosim::test::StopCommand());
    EXPECT_EQ(Join(), kExitInterrupted) << err_.str();
}

TEST_F(ServeTest, ThePacingStoredInTheSystemApplies) {
    const std::filesystem::path ssd = test::WriteVisualizerSystem(Folder(), "1");
    std::string text = ReadFile(ssd);
    const std::string experiment = "<vc:Experiment ";
    const std::size_t position = text.find(experiment);
    ASSERT_NE(position, std::string::npos) << text;
    text.insert(position + experiment.size(), R"(pacing="unlimited" )");
    std::ofstream(ssd, std::ios::binary | std::ios::trunc) << text;
    StartReady(ssd);
    const auto loaded = client_.WaitFor([](const auto& message) { return message.has_loaded(); });
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded->loaded().pacing(), proto::PACING_UNLIMITED);
    const auto start = std::chrono::steady_clock::now();

    client_.Send(vecosim::test::RunCommand());

    ASSERT_TRUE(client_.WaitForFinished());
    EXPECT_LT(std::chrono::steady_clock::now() - start, 900ms) << "a 1 s system runs faster than real time";
    EXPECT_EQ(Join(), kExitSuccess) << err_.str();
}

TEST_F(ServeTest, RunsASystemWithoutVisualizer) {
    // The run works; nothing is forwarded.
    StartReady(test::WriteTestSystem(Folder(), "0.5"), {"--pacing", "unlimited"});
    const auto loaded = client_.WaitFor([](const auto& message) { return message.has_loaded(); });
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded->loaded().streams_size(), 0);
    EXPECT_FALSE(loaded->loaded().has_ground_truth_input());

    client_.Send(vecosim::test::RunCommand());

    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_COMPLETED);
    EXPECT_EQ(Join(), kExitSuccess);
    EXPECT_TRUE(client_.Data().empty());
}

TEST_F(ServeTest, ASystemThatCannotBeLoadedEndsWithExitCode2) {
    // The visualizer shows GroundTruth, SensorView and SensorData only.
    using engine::test::Connect;
    using engine::test::FmuNode;
    const cosim::SystemModel system =
        engine::test::System({FmuNode("source", "TestSource", "1/10"), FmuNode("traffic", "TestTraffic", "1/10"), engine::test::VisualizerNode("view")},
                             {Connect("source", "OSMPSensorViewOut", "traffic", "OSMPSensorViewIn"), Connect("traffic", "OSMPTrafficUpdateOut", "view", "OSMPIn[1]")}, "1");
    std::filesystem::create_directories(Folder());
    ssp::WriteSsd(system, Folder() / "traffic.ssd");
    Start(Folder() / "traffic.ssd");
    ASSERT_TRUE(client_.WaitFor([](const auto& message) { return message.has_hello(); }));
    client_.Send(vecosim::test::LoadCommand());

    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_UNSPECIFIED);
    EXPECT_EQ(finished->exit_code(), kExitConfigurationError);
    EXPECT_EQ(Join(), kExitConfigurationError);
    EXPECT_FALSE(client_.WaitFor([](const auto& message) { return message.has_loaded(); }, 0ms));
    const auto error = client_.WaitFor([](const auto& message) { return message.has_report() && Contains(message.report().hint(), "connect this output to a trace writer"); });
    EXPECT_TRUE(error);
}

TEST_F(ServeTest, StopBeforeLoadEndsAtOnce) {
    Start(test::WriteVisualizerSystem(Folder(), "1"));
    ASSERT_TRUE(client_.WaitFor([](const auto& message) { return message.has_hello(); }));

    client_.Send(vecosim::test::StopCommand());

    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_UNSPECIFIED);
    EXPECT_EQ(Join(), kExitInterrupted);
}

TEST_F(ServeTest, StopsWhenTheGuiProcessEnds) {
    // The parent watch stops the run cleanly.
    StartReady(test::WriteVisualizerSystem(Folder(), "60"));
    client_.Send(vecosim::test::RunCommand());
    ASSERT_TRUE(client_.WaitForState(proto::ENGINE_STATE_RUNNING));

    parent_alive_ = false;
    const auto started = std::chrono::steady_clock::now();

    const auto finished = client_.WaitForFinished();
    ASSERT_TRUE(finished);
    EXPECT_LT(std::chrono::steady_clock::now() - started, 3s);
    EXPECT_EQ(finished->result(), proto::RUN_RESULT_INTERRUPTED);
    EXPECT_EQ(Join(), kExitInterrupted);
    EXPECT_TRUE(Contains(engine::test::ReadFile(Log()), "(process 4242) has ended"));
}

TEST_F(ServeTest, NeedsTheSessionToken) {
    with_token_ = false;
    Start(test::WriteVisualizerSystem(Folder(), "1"));

    EXPECT_EQ(Join(), kExitConfigurationError);
    EXPECT_TRUE(Contains(err_.str(), link::kSessionTokenVariable)) << err_.str();
    EXPECT_TRUE(client_.Messages().empty());
}

}  // namespace
}  // namespace vecosim::cli
