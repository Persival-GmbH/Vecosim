// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/simulation.h"

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "cosim_test_support.h"

namespace vecosim::cosim {
namespace {

using test::FakeNode;
using test::StepCall;
using test::TestSystem;
using test::TextBuffer;
using test::Unpaced;

std::vector<Rational> Times(std::initializer_list<Rational> times) { return times; }

std::vector<std::string> InputsOf(const FakeNode& node, const std::size_t input = 0) {
    std::vector<std::string> inputs;
    inputs.reserve(node.steps.size());
    for (const StepCall& call : node.steps) {
        inputs.push_back(call.inputs.at(input));
    }
    return inputs;
}

std::vector<std::string> Filtered(const std::vector<std::string>& log, const std::string& prefix) {
    std::vector<std::string> found;
    std::copy_if(log.begin(), log.end(), std::back_inserter(found), [&](const std::string& entry) { return entry.rfind(prefix, 0) == 0; });
    return found;
}

// All nodes step at t = 0, producers first, so consumers receive data on their first step.
TEST(SimulationTest, ProducersStepFirstAtTimeZero) {
    TestSystem system;
    FakeNode& sensor = system.Add("sensor", Rational(1, 10), {"in"});
    const FakeNode& source = system.Add("source", Rational(1, 10));
    system.Connect("source", "out", "sensor", "in");

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 10))), RunResult::kCompleted);

    EXPECT_EQ(Filtered(system.log, "step"), (std::vector<std::string> {"step source t=0", "step sensor t=0 source.out@0"}));
    EXPECT_EQ(source.steps.size(), 1U);
    EXPECT_EQ(sensor.steps[0].step_size, Rational(1, 10));
}

// Each node steps only on the ticks of its own period, at exact times.
TEST(SimulationTest, StepsMixedRatesOnTheirOwnTicks) {
    TestSystem system;
    FakeNode& fast = system.Add("fast", Rational(1, 30));
    FakeNode& medium = system.Add("medium", Rational(1, 10));
    const FakeNode& slow = system.Add("slow", *Rational::Parse("1/3"));

    Simulation& simulation = system.Build(Unpaced(Rational(1)));
    EXPECT_EQ(simulation.Plan().base_period, Rational(1, 30));

    EXPECT_EQ(simulation.Run(system.stop), RunResult::kCompleted);

    ASSERT_EQ(fast.steps.size(), 30U);
    for (std::size_t i = 0; i < fast.steps.size(); ++i) {
        EXPECT_EQ(fast.steps[i].time, Rational(static_cast<std::int64_t>(i), 30));
    }
    ASSERT_EQ(medium.steps.size(), 10U);
    EXPECT_EQ(medium.steps.back().time, Rational(9, 10));
    EXPECT_EQ(slow.StepTimes(), Times({Rational(), Rational(1, 3), Rational(2, 3)}));
}

// A 30 Hz consumer of a 10 Hz producer receives the latest output, three times each.
TEST(SimulationTest, HoldsTheLastValueForAFasterConsumer) {
    TestSystem system;
    system.Add("producer", Rational(1, 10));
    const FakeNode& consumer = system.Add("consumer", Rational(1, 30), {"in"});
    system.Connect("producer", "out", "consumer", "in");

    system.Run(Unpaced(Rational(1, 5)));

    EXPECT_EQ(InputsOf(consumer), (std::vector<std::string> {"producer.out@0", "producer.out@0", "producer.out@0", "producer.out@1/10", "producer.out@1/10", "producer.out@1/10"}));
}

// A 10 Hz consumer of a 30 Hz producer receives the producer's output of the same tick.
TEST(SimulationTest, HoldsTheLastValueForASlowerConsumer) {
    TestSystem system;
    const FakeNode& consumer = system.Add("consumer", Rational(1, 10), {"in"});
    const FakeNode& producer = system.Add("producer", Rational(1, 30));
    system.Connect("producer", "out", "consumer", "in");

    system.Run(Unpaced(Rational(3, 10)));

    EXPECT_EQ(producer.steps.size(), 9U);
    EXPECT_EQ(InputsOf(consumer), (std::vector<std::string> {"producer.out@0", "producer.out@1/10", "producer.out@1/5"}));
}

// Inputs are empty before the producer's first output; unconnected inputs are always empty.
TEST(SimulationTest, InputsAreEmptyBeforeTheFirstOutput) {
    TestSystem system;
    FakeNode& producer = system.Add("producer", Rational(1, 10));
    const FakeNode& consumer = system.Add("consumer", Rational(1, 10), {"in", "unconnected"});
    system.Connect("producer", "out", "consumer", "in");
    // No output in the first step, then normal output.
    producer.on_step = [&producer](const StepCall& call) {
        if (call.time == Rational()) {
            return StepOutcome {StepStatus::kOk, {nullptr}};
        }
        return StepOutcome {StepStatus::kOk, producer.DefaultOutputs(call.time)};
    };

    system.Run(Unpaced(Rational(3, 10)));

    EXPECT_EQ(InputsOf(consumer, 0), (std::vector<std::string> {"-", "producer.out@1/10", "producer.out@1/5"}));
    EXPECT_EQ(InputsOf(consumer, 1), (std::vector<std::string> {"-", "-", "-"}));
}

TEST(SimulationTest, AStepWithoutOutputEmptiesTheOutput) {
    TestSystem system;
    FakeNode& producer = system.Add("producer", Rational(1, 10));
    const FakeNode& consumer = system.Add("consumer", Rational(1, 10), {"in"});
    system.Connect("producer", "out", "consumer", "in");
    producer.on_step = [&producer](const StepCall& call) {
        return StepOutcome {StepStatus::kOk, call.time == Rational(1, 10) ? std::vector<OsiBufferPtr> {} : producer.DefaultOutputs(call.time)};
    };

    system.Run(Unpaced(Rational(3, 10)));

    EXPECT_EQ(InputsOf(consumer), (std::vector<std::string> {"producer.out@0", "-", "producer.out@1/5"}));
}

// In a loop the consumer of the delayed connection receives the producer's previous output.
TEST(SimulationTest, ADelayedConnectionDeliversThePreviousStep) {
    TestSystem system;
    const FakeNode& esmini = system.Add("esmini", Rational(1, 10), {"traffic_update"});
    const FakeNode& driver = system.Add("driver", Rational(1, 10), {"sensor_view"});
    system.Connect("esmini", "out", "driver", "sensor_view");
    system.Connect("driver", "out", "esmini", "traffic_update");

    system.Run(Unpaced(Rational(3, 10)));

    EXPECT_EQ(InputsOf(driver), (std::vector<std::string> {"esmini.out@0", "esmini.out@1/10", "esmini.out@1/5"}));
    EXPECT_EQ(InputsOf(esmini), (std::vector<std::string> {"-", "driver.out@0", "driver.out@1/10"}));
    const auto infos = system.ReportsWith(report::Severity::kInfo, "closes a cycle");
    ASSERT_EQ(infos.size(), 1U);
    EXPECT_NE(infos[0].message.find("driver.out -> esmini.traffic_update"), std::string::npos);
}

// Initial outputs (FMI: after exiting the initialization mode) are held, e.g. for a delayed connection at t = 0.
TEST(SimulationTest, HoldsInitialOutputsWithoutDeliveringThemAsMessages) {
    TestSystem system;
    const FakeNode& esmini = system.Add("esmini", Rational(1, 10), {"in"});
    FakeNode& driver = system.Add("driver", Rational(1, 10), {"in"});
    const FakeNode& writer = system.AddBuiltIn("writer");
    system.Connect("esmini", "out", "driver", "in");
    system.Connect("driver", "out", "esmini", "in");
    system.Connect("driver", "out", "writer", "in");
    driver.initial_outputs = {TextBuffer("driver.init", Rational())};

    system.Run(Unpaced(Rational(1, 10)));

    EXPECT_EQ(InputsOf(esmini), (std::vector<std::string> {"driver.init"}));
    EXPECT_EQ(writer.messages, (std::vector<std::string> {"driver.out@0"}));
}

// Consumers see the initial outputs of their producers when they finish their initialization.
TEST(SimulationTest, FinishingInitializationReceivesTheProducersInitialOutputs) {
    TestSystem system;
    FakeNode& source = system.Add("source", Rational(1, 10));
    system.Add("sensor", Rational(1, 10), {"in"});
    system.Connect("source", "out", "sensor", "in");
    source.initial_outputs = {TextBuffer("source.init", Rational())};

    system.Run(Unpaced(Rational(1, 10)));

    EXPECT_EQ(Filtered(system.log, "finish"), (std::vector<std::string> {"finish source", "finish sensor source.init"}));
}

// Built-ins receive one message per producer step, not one per tick.
TEST(SimulationTest, BuiltInsReceiveOnlyFreshMessages) {
    TestSystem system;
    system.Add("slow", Rational(1, 10));
    system.Add("fast", Rational(1, 30));
    FakeNode& slow_writer = system.AddBuiltIn("slow writer");
    const FakeNode& fast_writer = system.AddBuiltIn("fast writer");
    system.Connect("slow", "out", "slow writer", "in");
    system.Connect("fast", "out", "fast writer", "in");

    system.Run(Unpaced(Rational(1)));

    ASSERT_EQ(slow_writer.messages.size(), 10U);
    EXPECT_EQ(slow_writer.messages[1], "slow.out@1/10");
    EXPECT_EQ(fast_writer.messages.size(), 30U);
    EXPECT_TRUE(slow_writer.steps.empty());
}

TEST(SimulationTest, BuiltInsReceiveNothingForAnEmptyOutputAndMessagesRightAfterTheProducer) {
    TestSystem system;
    FakeNode& producer = system.Add("producer", Rational(1, 10));
    system.Add("consumer", Rational(1, 10), {"in"});
    const FakeNode& writer = system.AddBuiltIn("writer");
    system.Connect("producer", "out", "consumer", "in");
    system.Connect("producer", "out", "writer", "in");
    producer.on_step = [&producer](const StepCall& call) {
        return StepOutcome {StepStatus::kOk, call.time == Rational() ? std::vector<OsiBufferPtr> {nullptr} : producer.DefaultOutputs(call.time)};
    };

    system.Run(Unpaced(Rational(1, 5)));

    EXPECT_EQ(writer.messages, (std::vector<std::string> {"producer.out@1/10"}));
    EXPECT_EQ(Filtered(system.log, "step producer t=1/10").size(), 1U);
    const auto message = std::find(system.log.begin(), system.log.end(), "message writer 0 producer.out@1/10");
    ASSERT_NE(message, system.log.end());
    EXPECT_EQ(*(message - 1), "step producer t=1/10");
}

// Fan-out shares one immutable buffer between all consumers.
TEST(SimulationTest, FanOutSharesOneBuffer) {
    TestSystem system;
    system.Add("producer", Rational(1, 10));
    FakeNode& a = system.Add("a", Rational(1, 10), {"in"});
    FakeNode& b = system.Add("b", Rational(1, 10), {"in"});
    system.Connect("producer", "out", "a", "in");
    system.Connect("producer", "out", "b", "in");
    a.on_step = [&](const StepCall& /*call*/) { return StepOutcome {}; };
    b.on_step = a.on_step;

    system.Run(Unpaced(Rational(1, 10)));

    ASSERT_NE(a.steps.at(0).buffers.at(0), nullptr);
    EXPECT_EQ(a.steps.at(0).buffers.at(0), b.steps.at(0).buffers.at(0));
}

// No node is stepped beyond the end time, also when its period does not divide it.
TEST(SimulationTest, NeverStepsBeyondTheEndTime) {
    TestSystem system;
    FakeNode& a = system.Add("a", *Rational::Parse("0.3"));
    const FakeNode& b = system.Add("b", *Rational::Parse("0.25"));

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kCompleted);

    EXPECT_EQ(a.StepTimes(), Times({Rational(), Rational(3, 10), Rational(3, 5)}));
    EXPECT_EQ(b.StepTimes(), Times({Rational(), Rational(1, 4), Rational(1, 2), Rational(3, 4)}));
    ASSERT_TRUE(a.init_context);
    EXPECT_EQ(a.init_context->stop_time, Rational(1));
}

TEST(SimulationTest, StartsAtTheStartTime) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 2));
    RunSettings settings = Unpaced(Rational(2));
    settings.start_time = Rational(1);

    system.Run(settings);

    EXPECT_EQ(a.StepTimes(), Times({Rational(1), Rational(3, 2)}));
    EXPECT_EQ(a.init_context->start_time, Rational(1));
}

TEST(SimulationTest, WarnsIfNoNodeCanStepBeforeTheEndTime) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 20))), RunResult::kCompleted);

    EXPECT_TRUE(a.steps.empty());
    EXPECT_EQ(system.ReportsWith(report::Severity::kWarning, "No node was stepped").size(), 1U);
}

TEST(SimulationTest, RejectsAnEndTimeBeforeTheStartTime) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    RunSettings settings = Unpaced(Rational(1));
    settings.start_time = Rational(2);

    EXPECT_THROW(system.Build(settings), ConfigurationError);
}

TEST(SimulationTest, RejectsDuplicateNodeNames) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    system.Add("a", Rational(1, 10));

    EXPECT_THROW(system.Build(Unpaced(Rational(1))), ConfigurationError);
}

StepOutcome FinishAt(FakeNode& node, const StepCall& call, const Rational& finish_time) {
    return StepOutcome {call.time == finish_time ? StepStatus::kFinished : StepStatus::kOk, node.DefaultOutputs(call.time)};
}

// With end type First component the run ends after the tick in which the first node finished.
TEST(SimulationTest, FirstComponentEndsTheRunAfterTheFinishingTick) {
    TestSystem system;
    FakeNode& scenario = system.Add("scenario", Rational(1, 10));
    const FakeNode& sensor = system.Add("sensor", Rational(1, 10), {"in"});
    system.Connect("scenario", "out", "sensor", "in");
    scenario.on_step = [&scenario](const StepCall& call) { return FinishAt(scenario, call, Rational(1, 5)); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1), EndType::kFirstComponent)), RunResult::kStoppedByComponent);

    EXPECT_EQ(scenario.steps.size(), 3U);
    EXPECT_EQ(InputsOf(sensor).back(), "scenario.out@1/5");
    EXPECT_EQ(sensor.steps.size(), 3U);
    EXPECT_EQ(system.ReportsWith(report::Severity::kInfo, "scenario has finished").size(), 1U);
}

// With end type End time the other nodes go on and hold the finished node's last output.
TEST(SimulationTest, EndTimeKeepsSteppingTheOtherNodes) {
    TestSystem system;
    FakeNode& scenario = system.Add("scenario", Rational(1, 10));
    const FakeNode& sensor = system.Add("sensor", Rational(1, 10), {"in"});
    system.Connect("scenario", "out", "sensor", "in");
    scenario.on_step = [&scenario](const StepCall& call) { return FinishAt(scenario, call, Rational(1, 5)); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 2), EndType::kEndTime)), RunResult::kCompleted);

    EXPECT_EQ(scenario.steps.size(), 3U);
    EXPECT_EQ(InputsOf(sensor), (std::vector<std::string> {"scenario.out@0", "scenario.out@1/10", "scenario.out@1/5", "scenario.out@1/5", "scenario.out@1/5"}));
}

// With either end type the run ends when all nodes have finished.
TEST(SimulationTest, EndsWhenAllNodesHaveFinished) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    FakeNode& b = system.Add("b", Rational(1, 10));
    a.on_step = [&a](const StepCall& call) { return FinishAt(a, call, Rational(1, 10)); };
    b.on_step = [&b](const StepCall& call) { return FinishAt(b, call, Rational(3, 10)); };

    EXPECT_EQ(system.Run(Unpaced(std::nullopt, EndType::kEndTime)), RunResult::kStoppedByComponent);

    EXPECT_EQ(a.steps.size(), 2U);
    EXPECT_EQ(b.steps.size(), 4U);
}

// Without an end time the run goes on until it is stopped.
TEST(SimulationTest, RunsWithoutEndTimeUntilStopped) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    a.on_step = [&](const StepCall& call) {
        if (a.steps.size() == 100) {
            system.stop = true;
        }
        return StepOutcome {StepStatus::kOk, a.DefaultOutputs(call.time)};
    };

    EXPECT_EQ(system.Run(Unpaced(std::nullopt)), RunResult::kInterrupted);

    EXPECT_EQ(a.steps.size(), 100U);
    EXPECT_EQ(a.shutdown_count, 1);
    EXPECT_EQ(system.ReportsWith(report::Severity::kInfo, "stopped at t = 10 s").size(), 1U);
}

TEST(SimulationTest, StopsBetweenNodeCallsOfATick) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    const FakeNode& b = system.Add("b", Rational(1, 10));
    a.on_step = [&](const StepCall& call) {
        system.stop = true;
        return StepOutcome {StepStatus::kOk, a.DefaultOutputs(call.time)};
    };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kInterrupted);

    EXPECT_EQ(a.steps.size(), 1U);
    EXPECT_TRUE(b.steps.empty());
    EXPECT_EQ(b.shutdown_count, 1);
}

// A stop request during the delivery of a step's messages does not cut the delivery short.
TEST(SimulationTest, AStopDuringDeliveryStillDeliversTheStepsMessages) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    FakeNode& first = system.AddBuiltIn("first");
    const FakeNode& second = system.AddBuiltIn("second");
    system.Connect("a", "out", "first", "in");
    system.Connect("a", "out", "second", "in");
    first.on_message = [&system] { system.stop = true; };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kInterrupted);

    EXPECT_EQ(second.messages, (std::vector<std::string> {"a.out@0"}));
}

TEST(SimulationTest, TwoNodesFinishingInTheSameTickEndTheRunOnce) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    FakeNode& b = system.Add("b", Rational(1, 10));
    a.on_step = [&a](const StepCall& call) { return FinishAt(a, call, Rational(1, 10)); };
    b.on_step = [&b](const StepCall& call) { return FinishAt(b, call, Rational(1, 10)); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kStoppedByComponent);

    EXPECT_EQ(a.steps.size(), 2U);
    EXPECT_EQ(b.steps.size(), 2U);
    EXPECT_EQ(system.ReportsWith(report::Severity::kInfo, "has finished").size(), 2U);
}

TEST(SimulationTest, AStopRequestedBeforeTheRunInitializesNothing) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));
    system.stop = true;

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kInterrupted);

    EXPECT_EQ(system.log, (std::vector<std::string> {"shutdown a"}));
    EXPECT_EQ(a.shutdown_count, 1);
}

// The whole lifecycle in order: initialize and finish initialization in execution order (built-ins last), shut down
// in reverse.
TEST(SimulationTest, CallsTheLifecycleInOrder) {
    TestSystem system;
    system.AddBuiltIn("writer");
    system.Add("sensor", Rational(1, 10), {"in"});
    system.Add("source", Rational(1, 10));
    system.Connect("source", "out", "sensor", "in");
    system.Connect("sensor", "out", "writer", "in");

    system.Run(Unpaced(Rational(1, 10)));

    EXPECT_EQ(system.log, (std::vector<std::string> {"init source", "init sensor", "init writer", "finish source", "finish sensor -", "finish writer -", "step source t=0",
                                                     "step sensor t=0 source.out@0", "message writer 0 sensor.out@0", "tick end writer t=0", "shutdown writer", "shutdown sensor",
                                                     "shutdown source"}));
}

// An Error status stops the run cleanly; every node is shut down once.
TEST(SimulationTest, AnErrorStatusStopsTheRunCleanly) {
    for (const StepStatus status : {StepStatus::kError, StepStatus::kFatal}) {
        TestSystem system;
        FakeNode& failing = system.Add("failing", Rational(1, 10));
        FakeNode& other = system.Add("other", Rational(1, 10), {"in"});
        FakeNode& writer = system.AddBuiltIn("writer");
        system.Connect("failing", "out", "other", "in");
        system.Connect("failing", "out", "writer", "in");
        failing.on_step = [&failing, status](const StepCall& call) {
            return call.time == Rational(1, 5) ? StepOutcome {status, {}} : StepOutcome {StepStatus::kOk, failing.DefaultOutputs(call.time)};
        };

        EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

        EXPECT_EQ(failing.steps.size(), 3U);
        EXPECT_EQ(other.steps.size(), 2U);
        EXPECT_EQ(writer.messages.size(), 2U);
        for (const FakeNode* node : {&failing, &other, &writer}) {
            EXPECT_EQ(node->shutdown_count, 1);
        }
        const auto errors = system.ReportsWith(report::Severity::kError, "failed in the step at t = 0.2 s");
        ASSERT_EQ(errors.size(), 1U);
        EXPECT_EQ(errors[0].source, "failing");
        EXPECT_NE(errors[0].message.find(status == StepStatus::kFatal ? "Fatal" : "Error"), std::string::npos);
    }
}

// FMI fmi2Warning: the node reports the warning itself, the run goes on.
TEST(SimulationTest, AWarningStatusContinues) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    a.on_step = [&a](const StepCall& call) { return StepOutcome {StepStatus::kWarning, a.DefaultOutputs(call.time)}; };

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 2))), RunResult::kCompleted);

    EXPECT_EQ(a.steps.size(), 5U);
    EXPECT_EQ(system.reporter.sink->Count(report::Severity::kError), 0U);
}

TEST(SimulationTest, AnExceptionInAStepIsReportedAndStopsTheRun) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    a.on_step = [](const StepCall& /*call*/) -> StepOutcome { throw std::runtime_error("disk full"); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    const auto errors = system.ReportsWith(report::Severity::kError, "disk full");
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_EQ(errors[0].source, "a");
    EXPECT_EQ(a.shutdown_count, 1);
}

TEST(SimulationTest, ARuntimeErrorIsReportedUnchanged) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    const report::Report report {report::Severity::kError, "a", "fmi2DoStep returned fmi2Error.", "Check the FMU's log."};
    a.on_step = [&report](const StepCall& /*call*/) -> StepOutcome { throw RuntimeError(report); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    const auto reports = system.reporter.sink->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].message, report.message);
    EXPECT_EQ(reports[0].hint, report.hint);
}

TEST(SimulationTest, AFailingInitializationShutsDownEveryNode) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    const FakeNode& b = system.Add("b", Rational(1, 10));
    a.on_initialize = [] { throw std::runtime_error("cannot instantiate"); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    EXPECT_EQ(system.log, (std::vector<std::string> {"init a", "shutdown b", "shutdown a"}));
    EXPECT_EQ(b.shutdown_count, 1);
    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "cannot instantiate").size(), 1U);
}

TEST(SimulationTest, AFailingEndOfInitializationShutsDownEveryNodeOnce) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));
    FakeNode& b = system.Add("b", Rational(1, 10));
    const FakeNode& writer = system.AddBuiltIn("writer");
    b.on_finish_initialization = [] { throw std::runtime_error("exit failed"); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    for (const FakeNode* node : std::initializer_list<const FakeNode*> {&a, &b, &writer}) {
        EXPECT_EQ(node->shutdown_count, 1);
        EXPECT_TRUE(node->steps.empty());
    }
    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "exit failed").size(), 1U);
}

TEST(SimulationTest, AnExceptionOfAnyTypeStopsTheRunCleanly) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    a.on_step = [](const StepCall& /*call*/) -> StepOutcome { throw 42; };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    EXPECT_EQ(a.shutdown_count, 1);
    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "unknown error").size(), 1U);
}

TEST(SimulationTest, AFailingBuiltInStopsTheRun) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));
    FakeNode& writer = system.AddBuiltIn("writer");
    system.Connect("a", "out", "writer", "in");
    writer.on_message = [] { throw std::runtime_error("cannot write"); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    EXPECT_EQ(a.steps.size(), 1U);
    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "cannot write").at(0).source, "writer");
}

TEST(SimulationTest, AWrongNumberOfOutputsIsAnError) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10), {}, {"x", "y"});
    a.on_step = [](const StepCall& call) { return StepOutcome {StepStatus::kOk, {TextBuffer("x", call.time)}}; };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "returned 1 outputs instead of 2").size(), 1U);
}

TEST(SimulationTest, RunsOnlyOnce) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    Simulation& simulation = system.Build(Unpaced(Rational(1, 10)));
    simulation.Run(system.stop);

    EXPECT_THROW(simulation.Run(system.stop), std::logic_error);
}

TEST(SimulationTest, RejectsNullNodes) {
    std::vector<std::unique_ptr<Node>> nodes;
    nodes.push_back(nullptr);
    test::FakeClock clock;
    vecosim::test::CollectingReporter reporter;

    EXPECT_THROW(Simulation(std::move(nodes), {}, Unpaced(Rational(1)), reporter.reporter, clock, "system"), std::invalid_argument);
}

// Real-time limited never runs ahead of the wall clock.
TEST(SimulationTest, RealTimeLimitedWaitsForTheWallClock) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    std::vector<std::chrono::nanoseconds> wall_times;
    a.on_step = [&](const StepCall& call) {
        wall_times.push_back(system.clock.Elapsed());
        return StepOutcome {StepStatus::kOk, a.DefaultOutputs(call.time)};
    };
    RunSettings settings = Unpaced(Rational(1));
    settings.pacing = PacingMode::kRealTimeLimited;

    system.Run(settings);

    ASSERT_EQ(wall_times.size(), 10U);
    for (std::size_t i = 0; i < wall_times.size(); ++i) {
        EXPECT_EQ(wall_times[i], std::chrono::milliseconds(100 * i));
    }
}

TEST(SimulationTest, UnlimitedNeverWaits) {
    TestSystem system;
    system.Add("a", Rational(1, 10));

    system.Run(Unpaced(Rational(1)));

    EXPECT_TRUE(system.clock.Sleeps().empty());
}

// After a slow phase, the simulation continues from there and does not catch up.
TEST(SimulationTest, RealTimeLimitedDoesNotCatchUpAfterASlowStep) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    std::vector<std::chrono::nanoseconds> wall_times;
    a.on_step = [&](const StepCall& call) {
        wall_times.push_back(system.clock.Elapsed());
        if (call.time == Rational(3, 10)) {
            system.clock.Advance(std::chrono::milliseconds(500));
        }
        return StepOutcome {StepStatus::kOk, a.DefaultOutputs(call.time)};
    };
    RunSettings settings = Unpaced(Rational(6, 10));
    settings.pacing = PacingMode::kRealTimeLimited;

    system.Run(settings);

    using std::chrono::milliseconds;
    EXPECT_EQ(wall_times, (std::vector<std::chrono::nanoseconds> {milliseconds(0), milliseconds(100), milliseconds(200), milliseconds(300), milliseconds(800), milliseconds(900)}));
}

// The same system gives the same calls in the same order.
TEST(SimulationTest, TwoRunsGiveIdenticalCallLogs) {
    const auto run = [] {
        TestSystem system;
        system.Add("driver", Rational(1, 50), {"in"});
        system.Add("esmini", Rational(1, 30), {"traffic"}, {"view"});
        system.Add("camera", Rational(1, 10), {"view"});
        system.Add("lidar", *Rational::Parse("0.05"), {"view"});
        system.AddBuiltIn("camera writer");
        system.AddBuiltIn("lidar writer");
        system.Connect("esmini", "view", "camera", "view");
        system.Connect("esmini", "view", "lidar", "view");
        system.Connect("lidar", "out", "driver", "in");
        system.Connect("driver", "out", "esmini", "traffic");
        system.Connect("camera", "out", "camera writer", "in");
        system.Connect("lidar", "out", "lidar writer", "in");
        system.Run(Unpaced(Rational(2)));
        return std::make_pair(system.log, system.reporter.sink->Reports().size());
    };

    const auto first = run();
    const auto second = run();

    EXPECT_EQ(first.first, second.first);
    EXPECT_EQ(first.second, second.second);
    // 100 + 60 + 20 + 40 steps, 60 messages, 60 tick ends and 3 lifecycle calls for each of the 6 nodes.
    EXPECT_EQ(first.first.size(), 358U);
}

}  // namespace
}  // namespace vecosim::cosim
