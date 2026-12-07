// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The visualizer node: its bounded queue and send thread with a fake sink, and the visualizer in systems
// of Vecosim's test FMUs run through SystemRunner (streams, ground-truth input, message types, step targets).

#include "engine/visualizer_node.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "engine/system_runner.h"
#include "engine_test_support.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::engine {
namespace {

using namespace std::chrono_literals;

/// What a FakeSink saw; shared with the test, thread-safe.
struct SinkState {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<VisualizerItem> items;
    bool blocked = false;  // Send() times out
    bool failing = false;  // Send() throws

    void Block(const bool value) {
        {
            const std::lock_guard lock(mutex);
            blocked = value;
        }
        changed.notify_all();
    }

    std::vector<VisualizerItem> Items() {
        const std::lock_guard lock(mutex);
        return items;
    }

    bool WaitForItems(const std::size_t count) {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, 10s, [this, count] { return items.size() >= count; });
    }
};

class FakeSink : public VisualizerSink {
   public:
    explicit FakeSink(std::shared_ptr<SinkState> state) : state_(std::move(state)) {}

    bool Send(const VisualizerItem& item, const std::chrono::milliseconds timeout) override {
        std::unique_lock lock(state_->mutex);
        if (state_->failing) {
            throw std::runtime_error("connection lost");
        }
        if (!state_->changed.wait_for(lock, timeout, [this] { return !state_->blocked; })) {
            return false;
        }
        state_->items.push_back(item);
        lock.unlock();
        state_->changed.notify_all();
        return true;
    }

   private:
    std::shared_ptr<SinkState> state_;
};

cosim::OsiBufferPtr Message(const std::string& bytes, const std::int64_t tenths) { return cosim::OsiBuffer::CopyOf(bytes.data(), bytes.size(), cosim::Rational(tenths, 10)); }

class VisualizerNodeTest : public ::testing::Test {
   protected:
    std::unique_ptr<VisualizerNode> Create(VisualizerQueueLimits limits = {}) {
        VisualizerNodeParts parts {"view",
                                   {{"OSMPIn[1]", "SensorView"}, {"OSMPIn[2]", "SensorData"}},
                                   std::make_unique<FakeSink>(state_),
                                   limits,
                                   [this] { return stop_.load(); },
                                   [this] { return ticks_.load(); }};
        auto node = std::make_unique<VisualizerNode>(std::move(parts), collecting_.reporter);
        node->Initialize(cosim::InitContext {});
        return node;
    }

    std::shared_ptr<SinkState> state_ = std::make_shared<SinkState>();
    std::atomic<bool> stop_ {false};
    std::atomic<std::uint64_t> ticks_ {0};
    vecosim::test::CollectingReporter collecting_;
};

TEST_F(VisualizerNodeTest, ForwardsMessagesAndTickEndsInOrder) {
    const auto node = Create();
    EXPECT_FALSE(node->Period());
    EXPECT_TRUE(node->Outputs().empty());

    node->OnMessage(0, Message("gt", 1));
    node->OnMessage(1, Message("sd", 1));
    node->OnTickEnd(cosim::Rational(0));
    ticks_ = 1;
    node->OnMessage(1, Message("sd2", 2));
    node->OnTickEnd(cosim::Rational(1, 10));
    node->Shutdown();

    const auto items = state_->Items();
    ASSERT_EQ(items.size(), 5U);
    EXPECT_EQ(items[0].input, 0U);
    EXPECT_EQ(items[0].tick, 1U);
    EXPECT_EQ(items[0].time, cosim::Rational(1, 10)) << "the message's own time";
    EXPECT_EQ(items[1].input, 1U);
    EXPECT_FALSE(items[2].input);
    EXPECT_FALSE(items[2].message);
    EXPECT_EQ(items[2].tick, 1U);
    EXPECT_EQ(items[2].time, cosim::Rational(0));
    EXPECT_EQ(items[3].tick, 2U);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(items[3].message->Data()), items[3].message->Size()), "sd2");
    EXPECT_EQ(items[4].tick, 2U);
    EXPECT_EQ(collecting_.sink->Reports().size(), 0U);
}

TEST_F(VisualizerNodeTest, WaitsWhenTheQueueIsFull) {
    // The engine thread waits for the GUI; nothing is dropped.
    state_->Block(true);
    VisualizerQueueLimits limits;
    limits.messages = 2;
    const auto node = Create(limits);
    std::atomic<int> queued {0};

    std::thread engine([&] {
        for (int index = 0; index < 5; ++index) {
            node->OnMessage(0, Message(std::to_string(index), index));
            queued = index + 1;
        }
    });
    std::this_thread::sleep_for(300ms);
    EXPECT_LE(queued.load(), 3) << "two queued, one in the sink's hands at most";

    state_->Block(false);
    engine.join();
    node->Shutdown();
    EXPECT_EQ(state_->Items().size(), 5U);
}

TEST_F(VisualizerNodeTest, TheByteLimitAlsoMakesItWait) {
    state_->Block(true);
    VisualizerQueueLimits limits;
    limits.bytes = 10;
    const auto node = Create(limits);
    std::atomic<bool> done {false};

    std::thread engine([&] {
        node->OnMessage(0, Message(std::string(8, 'a'), 1));   // queued until the sink takes it
        node->OnMessage(0, Message(std::string(20, 'b'), 1));  // waits; larger than the limit, it goes into the empty queue
        node->OnMessage(0, Message(std::string(8, 'c'), 1));
        done = true;
    });
    std::this_thread::sleep_for(300ms);
    EXPECT_FALSE(done.load());

    state_->Block(false);
    engine.join();
    node->Shutdown();
    EXPECT_EQ(state_->Items().size(), 3U);
}

TEST_F(VisualizerNodeTest, AStopRequestEndsTheWait) {
    state_->Block(true);
    VisualizerQueueLimits limits;
    limits.messages = 1;
    limits.drain_timeout = 100ms;
    const auto node = Create(limits);
    std::atomic<bool> done {false};
    std::thread engine([&] {
        for (int index = 0; index < 3; ++index) {
            node->OnMessage(0, Message("x", index));
        }
        done = true;
    });
    std::this_thread::sleep_for(200ms);
    EXPECT_FALSE(done.load());

    stop_ = true;
    engine.join();
    node->Shutdown();

    EXPECT_TRUE(done.load());
    const auto reports = collecting_.sink->Reports();
    EXPECT_TRUE(std::any_of(reports.begin(), reports.end(), [](const report::Report& report) {
        return report.severity == report::Severity::kWarning && report.message.find("did not reach the 3D view") != std::string::npos;
    }));
}

TEST_F(VisualizerNodeTest, AFailedLinkStopsTheRun) {
    // One Error, then the node throws, so the simulation stops cleanly.
    state_->failing = true;
    const auto node = Create();
    node->OnMessage(0, Message("x", 1));
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (collecting_.sink->Count(report::Severity::kError) == 0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }

    EXPECT_THROW(node->OnTickEnd(cosim::Rational(0)), cosim::RuntimeError);
    node->Shutdown();

    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 1U);
    for (const report::Report& report : collecting_.sink->Reports()) {
        EXPECT_FALSE(report.hint.empty());
    }
}

TEST_F(VisualizerNodeTest, NeedsASinkAndCallbacks) {
    VisualizerNodeParts parts;
    parts.name = "view";
    EXPECT_THROW(VisualizerNode(std::move(parts), collecting_.reporter), std::invalid_argument);
}

TEST_F(VisualizerNodeTest, ADestroyedNodeEndsItsThread) {
    state_->Block(true);
    auto node = Create();
    node->OnMessage(0, Message("x", 1));

    node.reset();  // without Shutdown()

    SUCCEED();
}

// --- The visualizer in systems of test FMUs ---

using test::Connect;
using test::FmuNode;
using test::System;

class SystemVisualizerTest : public ::testing::Test {
   protected:
    [[nodiscard]] EngineOptions Options() {
        EngineOptions options;
        options.temporary_directory = temp_.Path() / "tmp";
        options.headless = false;
        options.visualizer_sink = [this] { return std::make_unique<FakeSink>(state_); };
        return options;
    }

    // Source -> sensor, both 10 Hz; the source's SensorView on OSMPIn[2], the sensor's SensorData on OSMPIn[1].
    static cosim::SystemModel SourceAndSensor(std::optional<std::string> ground_truth_input = std::nullopt) {
        return System({FmuNode("source", "TestSource", "1/10"), FmuNode("sensor", "TestSensor", "1/10"), test::VisualizerNode("view", std::move(ground_truth_input))},
                      {Connect("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn"), Connect("source", "OSMPSensorViewOut", "view", "OSMPIn[2]"),
                       Connect("sensor", "OSMPSensorDataOut", "view", "OSMPIn[1]")},
                      "0.5");
    }

    [[nodiscard]] bool Reported(const report::Severity severity, const std::string& text) const {
        const auto reports = collecting_.sink->Reports();
        return std::any_of(reports.begin(), reports.end(),
                           [&](const report::Report& report) { return report.severity == severity && report.message.find(text) != std::string::npos; });
    }

    vecosim::test::TempDirectory temp_;
    vecosim::test::CollectingReporter collecting_;
    std::shared_ptr<SinkState> state_ = std::make_shared<SinkState>();
};

TEST_F(SystemVisualizerTest, ForwardsTheConnectedStreams) {
    // The visualizer receives every message of its inputs, in topological order, and the tick ends.
    SystemRunner runner(SourceAndSensor(), Options(), collecting_.reporter);
    runner.Load();

    const auto& streams = runner.VisualizedStreams();
    ASSERT_EQ(streams.size(), 2U);
    EXPECT_EQ(streams[0].input, 0U);
    EXPECT_EQ(streams[0].producer_node, "sensor");
    EXPECT_EQ(streams[0].message_type, "SensorData");
    EXPECT_EQ(streams[1].input, 1U);
    EXPECT_EQ(streams[1].producer_port, "OSMPSensorViewOut");
    EXPECT_EQ(runner.GroundTruthInput(), 1U) << "the SensorView input";
    EXPECT_EQ(runner.BasePeriod(), cosim::Rational(1, 10));
    const auto port = runner.VisualizerInputPort(1);
    ASSERT_TRUE(port);
    EXPECT_EQ(port->port, 1U);
    EXPECT_FALSE(runner.VisualizerInputPort(2));

    cosim::RunControl control(cosim::PacingMode::kUnlimited, false);
    ASSERT_EQ(runner.Run(control), cosim::RunResult::kCompleted);

    const auto items = state_->Items();
    ASSERT_EQ(items.size(), 15U);
    for (std::size_t tick = 0; tick < 5; ++tick) {
        EXPECT_EQ(items[tick * 3].input, 1U) << "the source steps first";
        EXPECT_EQ(items[tick * 3 + 1].input, 0U);
        EXPECT_FALSE(items[tick * 3 + 2].input);
        EXPECT_EQ(items[tick * 3 + 2].tick, tick + 1);
    }
}

TEST_F(SystemVisualizerTest, StepsToTheNextMessageOfAnInput) {
    // A step target from VisualizerInputPort().
    SystemRunner runner(SourceAndSensor(), Options(), collecting_.reporter);
    runner.Load();
    cosim::RunControl control(cosim::PacingMode::kUnlimited, true);
    control.StepUntil(runner.VisualizerInputPort(1));
    std::thread watcher([&control, this] {
        state_->WaitForItems(3);
        std::this_thread::sleep_for(100ms);
        EXPECT_EQ(state_->Items().size(), 3U) << "paused after one tick";
        EXPECT_EQ(control.Status().ticks, 1U);
        control.Resume();
    });

    EXPECT_EQ(runner.Run(control), cosim::RunResult::kCompleted);
    watcher.join();
}

TEST_F(SystemVisualizerTest, UsesTheGroundTruthInputOfTheSystem) {
    SystemRunner runner(SourceAndSensor("OSMPIn[1]"), Options(), collecting_.reporter);
    runner.Load();

    EXPECT_EQ(runner.GroundTruthInput(), 0U);
}

TEST_F(SystemVisualizerTest, AnUnconnectedGroundTruthInputFallsBackToTheSensorView) {
    SystemRunner runner(SourceAndSensor("OSMPIn[3]"), Options(), collecting_.reporter);
    runner.Load();

    EXPECT_EQ(runner.GroundTruthInput(), 1U);
    EXPECT_TRUE(Reported(report::Severity::kWarning, "is not connected"));
}

TEST_F(SystemVisualizerTest, RejectsMessagesItCannotShow) {
    const auto system = System({FmuNode("source", "TestSource", "1/10"), FmuNode("traffic", "TestTraffic", "1/10"), test::VisualizerNode("view")},
                               {Connect("source", "OSMPSensorViewOut", "traffic", "OSMPSensorViewIn"), Connect("traffic", "OSMPTrafficUpdateOut", "view", "OSMPIn[1]")}, "0.5");
    SystemRunner runner(system, Options(), collecting_.reporter);

    EXPECT_THROW(runner.Load(), cosim::ConfigurationError);
    EXPECT_TRUE(Reported(report::Severity::kError, "cannot show traffic.OSMPTrafficUpdateOut"));
}

TEST_F(SystemVisualizerTest, AVisualizerWithoutInputsIsSkipped) {
    const auto system = System({FmuNode("source", "TestSource", "1/10"), test::VisualizerNode("view")}, {}, "0.2");
    SystemRunner runner(system, Options(), collecting_.reporter);
    runner.Load();

    EXPECT_TRUE(runner.VisualizedStreams().empty());
    EXPECT_FALSE(runner.GroundTruthInput());
    EXPECT_FALSE(runner.VisualizerInputPort(0));
    EXPECT_TRUE(Reported(report::Severity::kWarning, "no connected inputs"));
}

TEST_F(SystemVisualizerTest, HeadlessRunsSkipTheVisualizerEvenWithASink) {
    EngineOptions options = Options();
    options.headless = true;
    options.overrides.stop_time = cosim::Rational(1, 5);
    SystemRunner runner(SourceAndSensor(), std::move(options), collecting_.reporter);
    runner.Load();
    const std::atomic<bool> stop {false};

    EXPECT_EQ(runner.Run(stop), cosim::RunResult::kCompleted);
    EXPECT_TRUE(runner.VisualizedStreams().empty());
    EXPECT_TRUE(state_->Items().empty());
}

}  // namespace
}  // namespace vecosim::engine
