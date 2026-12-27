// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The parallel execution mode of the simulation: same inputs as the sequential mode, nodes of one level at the same
// time, each node on one thread for its whole lifecycle, and failures handled as in the sequential mode.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "cosim/simulation.h"
#include "cosim_test_support.h"

namespace vecosim::cosim {
namespace {

using test::FakeNode;
using test::StepCall;
using test::TestSystem;
using test::Unpaced;
using test::UnpacedParallel;

// Long enough for any machine; a test only waits this long if the code under test is broken.
constexpr std::chrono::seconds kTimeout(10);

/// Lets a number of threads wait for each other; Arrive() is false if they did not all arrive in time.
class Meeting {
   public:
    explicit Meeting(const int expected) : expected_(expected) {}

    bool Arrive() {
        std::unique_lock<std::mutex> lock(mutex_);
        arrived_ += 1;
        changed_.notify_all();
        return changed_.wait_for(lock, kTimeout, [this] { return arrived_ >= expected_; });
    }

   private:
    std::mutex mutex_;
    std::condition_variable changed_;
    int expected_;
    int arrived_ = 0;
};

/// What a run gave every node: the inputs of each step and the received messages.
struct RunRecord {
    std::map<std::string, std::vector<std::vector<std::string>>> inputs;
    std::map<std::string, std::vector<std::string>> messages;
    std::map<std::string, std::vector<Rational>> tick_ends;
    RunResult result = RunResult::kFailed;
};

// A system like a real one: esmini at 100 Hz with a driver in a loop, two sensors at 20 Hz and 10 Hz on esmini's
// output, a fusion of both, and trace writers.
RunRecord RunSensorSystem(const RunSettings& settings) {
    TestSystem system;
    std::vector<FakeNode*> nodes;
    nodes.push_back(&system.Add("esmini", Rational(1, 100), {"traffic"}, {"view"}));
    nodes.push_back(&system.Add("driver", Rational(1, 50), {"view"}));
    nodes.push_back(&system.Add("sensor a", Rational(1, 20), {"view"}));
    nodes.push_back(&system.Add("sensor b", Rational(1, 10), {"view"}));
    nodes.push_back(&system.Add("fusion", Rational(1, 20), {"a", "b"}));
    nodes.push_back(&system.AddBuiltIn("a writer"));
    nodes.push_back(&system.AddBuiltIn("fusion writer"));
    system.Connect("esmini", "view", "driver", "view");
    system.Connect("driver", "out", "esmini", "traffic");
    system.Connect("esmini", "view", "sensor a", "view");
    system.Connect("esmini", "view", "sensor b", "view");
    system.Connect("sensor a", "out", "fusion", "a");
    system.Connect("sensor b", "out", "fusion", "b");
    system.Connect("sensor a", "out", "a writer", "in");
    system.Connect("fusion", "out", "fusion writer", "in");

    RunRecord record;
    record.result = system.Run(settings);
    for (const FakeNode* node : nodes) {
        for (const StepCall& call : node->steps) {
            record.inputs[node->Name()].push_back(call.inputs);
        }
        record.messages[node->Name()] = node->messages;
        record.tick_ends[node->Name()] = node->tick_ends;
    }
    return record;
}

TEST(ParallelSimulationTest, GivesEveryNodeTheSameInputsAsTheSequentialMode) {
    const RunRecord sequential = RunSensorSystem(Unpaced(Rational(1)));
    const RunRecord parallel = RunSensorSystem(UnpacedParallel(Rational(1)));

    EXPECT_EQ(sequential.result, RunResult::kCompleted);
    EXPECT_EQ(parallel.result, RunResult::kCompleted);
    EXPECT_EQ(parallel.inputs, sequential.inputs);
    EXPECT_EQ(parallel.messages, sequential.messages);
    EXPECT_EQ(parallel.tick_ends, sequential.tick_ends);
    EXPECT_EQ(parallel.inputs.at("esmini").size(), 100U);
    EXPECT_EQ(parallel.inputs.at("fusion").size(), 20U);
    // The fusion sees both sensors' outputs of the same tick, not of an earlier one.
    EXPECT_EQ(parallel.inputs.at("fusion").at(2), (std::vector<std::string> {"sensor a.out@1/10", "sensor b.out@1/10"}));
}

TEST(ParallelSimulationTest, StepsTheNodesOfALevelAtTheSameTime) {
    TestSystem system;
    system.Add("source", Rational(1, 10), {}, {"view"});
    FakeNode& a = system.Add("a", Rational(1, 10), {"view"});
    FakeNode& b = system.Add("b", Rational(1, 10), {"view"});
    system.Connect("source", "view", "a", "view");
    system.Connect("source", "view", "b", "view");
    // Each step of a and b waits for the other one; stepped one after another, they would never meet.
    auto meeting = std::make_shared<Meeting>(2);
    std::atomic<int> met {0};
    for (FakeNode* node : {&a, &b}) {
        node->on_step = [node, meeting, &met](const StepCall& call) {
            if (meeting->Arrive()) {
                met += 1;
            }
            return StepOutcome {StepStatus::kOk, node->DefaultOutputs(call.time)};
        };
    }

    EXPECT_EQ(system.Run(UnpacedParallel(Rational(1, 10))), RunResult::kCompleted);

    EXPECT_EQ(met.load(), 2);
}

TEST(ParallelSimulationTest, EachNodeKeepsOneThreadFromInitializeToShutdown) {
    TestSystem system;
    FakeNode& source = system.Add("source", Rational(1, 10), {}, {"view"});
    FakeNode& a = system.Add("a", Rational(1, 10), {"view"});
    FakeNode& b = system.Add("b", Rational(1, 20), {"view"});
    FakeNode& alone = system.Add("alone", Rational(1, 10), {"view"});
    FakeNode& writer = system.AddBuiltIn("writer");
    alone.excluded_from_parallel = true;
    system.Connect("source", "view", "a", "view");
    system.Connect("source", "view", "b", "view");
    system.Connect("source", "view", "alone", "view");
    system.Connect("a", "out", "writer", "in");

    EXPECT_EQ(system.Run(UnpacedParallel(Rational(1, 2))), RunResult::kCompleted);

    std::set<std::thread::id> worker_threads;
    for (const FakeNode* node : {&source, &a, &b}) {
        // init, finish, steps, shutdown
        ASSERT_EQ(node->threads.size(), node->steps.size() + 3) << node->Name();
        EXPECT_EQ(std::set<std::thread::id>(node->threads.begin(), node->threads.end()).size(), 1U) << node->Name();
        EXPECT_NE(node->threads.front(), std::this_thread::get_id()) << node->Name();
        worker_threads.insert(node->threads.front());
    }
    EXPECT_EQ(worker_threads.size(), 3U);
    // The excluded node and the event-driven one stay on the thread of the run.
    for (const FakeNode* node : {&alone, &writer}) {
        ASSERT_FALSE(node->threads.empty());
        EXPECT_EQ(std::set<std::thread::id>(node->threads.begin(), node->threads.end()), (std::set<std::thread::id> {std::this_thread::get_id()})) << node->Name();
    }
}

TEST(ParallelSimulationTest, TheSequentialModeMakesEveryCallOnTheThreadOfTheRun) {
    TestSystem system;
    FakeNode& source = system.Add("source", Rational(1, 10), {}, {"view"});
    FakeNode& a = system.Add("a", Rational(1, 10), {"view"});
    system.Connect("source", "view", "a", "view");

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 2))), RunResult::kCompleted);

    for (const FakeNode* node : {&source, &a}) {
        EXPECT_EQ(std::set<std::thread::id>(node->threads.begin(), node->threads.end()), (std::set<std::thread::id> {std::this_thread::get_id()})) << node->Name();
    }
}

TEST(ParallelSimulationTest, AnExcludedNodeNeverStepsAtTheSameTimeAsAnother) {
    TestSystem system;
    system.Add("source", Rational(1, 10), {}, {"view"});
    std::vector<FakeNode*> sensors;
    for (const char* name : {"a", "b", "alone", "c"}) {
        sensors.push_back(&system.Add(name, Rational(1, 10), {"view"}));
        system.Connect("source", "view", name, "view");
    }
    sensors[2]->excluded_from_parallel = true;
    std::atomic<int> running {0};
    std::atomic<bool> overlapped {false};
    for (FakeNode* node : sensors) {
        node->on_step = [node, &running, &overlapped](const StepCall& call) {
            const int others = running.fetch_add(1);
            if (node->ExcludedFromParallelExecution() && others != 0) {
                overlapped = true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (node->ExcludedFromParallelExecution() && running.load() != 1) {
                overlapped = true;
            }
            running.fetch_sub(1);
            return StepOutcome {StepStatus::kOk, node->DefaultOutputs(call.time)};
        };
    }

    EXPECT_EQ(system.Run(UnpacedParallel(Rational(1))), RunResult::kCompleted);

    EXPECT_FALSE(overlapped.load());
    EXPECT_EQ(sensors[2]->steps.size(), 10U);
    EXPECT_NE(system.ReportsWith(report::Severity::kInfo, "Stepped alone: alone.").size(), 0U);
}

TEST(ParallelSimulationTest, AFailingNodeStopsTheRunAfterItsLevel) {
    for (const StepStatus status : {StepStatus::kError, StepStatus::kFatal}) {
        TestSystem system;
        system.Add("source", Rational(1, 10), {}, {"view"});
        FakeNode& failing = system.Add("failing", Rational(1, 10), {"view"});
        const FakeNode& other = system.Add("other", Rational(1, 10), {"view"});
        const FakeNode& consumer = system.Add("consumer", Rational(1, 10), {"in"});
        const FakeNode& writer = system.AddBuiltIn("writer");
        system.Connect("source", "view", "failing", "view");
        system.Connect("source", "view", "other", "view");
        system.Connect("failing", "out", "consumer", "in");
        system.Connect("other", "out", "writer", "in");
        failing.on_step = [&failing, status](const StepCall& call) {
            return call.time == Rational(1, 5) ? StepOutcome {status, {}} : StepOutcome {StepStatus::kOk, failing.DefaultOutputs(call.time)};
        };

        EXPECT_EQ(system.Run(UnpacedParallel(Rational(1))), RunResult::kFailed);

        EXPECT_EQ(failing.steps.size(), 3U);
        EXPECT_EQ(other.steps.size(), 3U);     // stepped together with the failing node
        EXPECT_EQ(consumer.steps.size(), 2U);  // the next level is not stepped
        EXPECT_EQ(writer.messages.size(), 3U);
        EXPECT_EQ(failing.shutdown_count, 1);
        EXPECT_EQ(other.shutdown_count, 1);
        EXPECT_EQ(writer.shutdown_count, 1);
        const auto errors = system.ReportsWith(report::Severity::kError, "failed in the step at t = 0.2 s");
        ASSERT_EQ(errors.size(), 1U);
        EXPECT_EQ(errors[0].source, "failing");
    }
}

TEST(ParallelSimulationTest, ExceptionsOfSeveralWorkersAreAllReported) {
    TestSystem system;
    system.Add("source", Rational(1, 10), {}, {"view"});
    FakeNode& a = system.Add("a", Rational(1, 10), {"view"});
    FakeNode& b = system.Add("b", Rational(1, 10), {"view"});
    system.Connect("source", "view", "a", "view");
    system.Connect("source", "view", "b", "view");
    a.on_step = [](const StepCall&) -> StepOutcome { throw std::runtime_error("a broke"); };
    b.on_step = [](const StepCall&) -> StepOutcome { throw std::runtime_error("b broke"); };

    EXPECT_EQ(system.Run(UnpacedParallel(Rational(1))), RunResult::kFailed);

    const auto a_errors = system.ReportsWith(report::Severity::kError, "a failed in the step at t = 0 s: a broke");
    const auto b_errors = system.ReportsWith(report::Severity::kError, "b failed in the step at t = 0 s: b broke");
    ASSERT_EQ(a_errors.size(), 1U);
    ASSERT_EQ(b_errors.size(), 1U);
    EXPECT_EQ(a_errors[0].source, "a");
    EXPECT_EQ(b_errors[0].source, "b");
}

TEST(ParallelSimulationTest, AFailingInitializationOnAWorkerShutsDownEveryNode) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    FakeNode& b = system.Add("b", Rational(1, 10));
    FakeNode& writer = system.AddBuiltIn("writer");
    system.Connect("a", "out", "writer", "in");
    b.on_initialize = [] { throw std::runtime_error("no license"); };

    EXPECT_EQ(system.Run(UnpacedParallel(Rational(1))), RunResult::kFailed);

    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "b failed during initialization: no license").size(), 1U);
    for (const FakeNode* node : {&a, &b, &writer}) {
        EXPECT_EQ(node->shutdown_count, 1) << node->Name();
        EXPECT_TRUE(node->steps.empty()) << node->Name();
    }
    // Shut down on the thread that initialized it.
    EXPECT_EQ(b.threads.front(), b.threads.back());
    EXPECT_NE(b.threads.front(), std::this_thread::get_id());
}

TEST(ParallelSimulationTest, AStopIsCheckedBeforeEveryLevel) {
    TestSystem system;
    FakeNode& source = system.Add("source", Rational(1, 10), {}, {"view"});
    const FakeNode& a = system.Add("a", Rational(1, 10), {"view"});
    const FakeNode& b = system.Add("b", Rational(1, 10), {"view"});
    system.Connect("source", "view", "a", "view");
    system.Connect("source", "view", "b", "view");
    source.on_step = [&source, &system](const StepCall& call) {
        if (call.time == Rational(1, 5)) {
            system.stop = true;
        }
        return StepOutcome {StepStatus::kOk, source.DefaultOutputs(call.time)};
    };

    EXPECT_EQ(system.Run(UnpacedParallel(std::nullopt)), RunResult::kInterrupted);

    EXPECT_EQ(source.steps.size(), 3U);
    EXPECT_EQ(a.steps.size(), 2U);
    EXPECT_EQ(b.steps.size(), 2U);
    EXPECT_EQ(a.shutdown_count, 1);
}

TEST(ParallelSimulationTest, AFinishingNodeEndsTheRunAsInTheSequentialMode) {
    const auto run = [](const RunSettings& settings) {
        TestSystem system;
        system.Add("source", Rational(1, 10), {}, {"view"});
        FakeNode& a = system.Add("a", Rational(1, 10), {"view"});
        const FakeNode& b = system.Add("b", Rational(1, 10), {"view"});
        system.Connect("source", "view", "a", "view");
        system.Connect("source", "view", "b", "view");
        a.on_step = [&a](const StepCall& call) { return StepOutcome {call.time == Rational(3, 10) ? StepStatus::kFinished : StepStatus::kOk, a.DefaultOutputs(call.time)}; };
        const RunResult result = system.Run(settings);
        return std::make_pair(result, b.steps.size());
    };

    EXPECT_EQ(run(UnpacedParallel(Rational(1))), run(Unpaced(Rational(1))));
    EXPECT_EQ(run(UnpacedParallel(Rational(1))).first, RunResult::kStoppedByComponent);
}

}  // namespace
}  // namespace vecosim::cosim
