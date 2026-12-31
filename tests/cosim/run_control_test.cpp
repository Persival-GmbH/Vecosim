// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/run_control.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "cosim/simulation.h"
#include "cosim_test_support.h"

namespace vecosim::cosim {
namespace {

using std::chrono::milliseconds;
using test::FakeNode;
using test::StepCall;
using test::TestSystem;
using test::Unpaced;

std::vector<std::string> Steps(const std::vector<std::string>& log) {
    std::vector<std::string> steps;
    std::copy_if(log.begin(), log.end(), std::back_inserter(steps), [](const std::string& entry) { return entry.rfind("step ", 0) == 0; });
    return steps;
}

// Records the wall-clock time of every step of a node.
void RecordWallTimes(TestSystem& system, FakeNode& node, std::vector<std::chrono::nanoseconds>& wall_times) {
    node.on_step = [&system, &node, &wall_times](const StepCall& call) {
        wall_times.push_back(system.clock.Elapsed());
        return StepOutcome {StepStatus::kOk, node.DefaultOutputs(call.time)};
    };
}

// Waits until the run control pauses; gives up after a deadline instead of hanging.
bool WaitUntilPaused(const RunControl& control) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (control.Status().state != RunCommandState::kPaused) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}

RunSettings Paced(const std::optional<Rational>& stop_time) {
    RunSettings settings = Unpaced(stop_time);
    settings.pacing = PacingMode::kRealTimeLimited;
    return settings;
}

// The status shows what the engine thread does: a run that starts paused pauses only before its first tick.
TEST(RunControlTest, StartsPausedOnlyBeforeTheFirstTick) {
    RunControl control(PacingMode::kRealTimeLimited, true);
    EXPECT_EQ(control.Status().state, RunCommandState::kRunning);
    EXPECT_EQ(control.Pacing(), PacingMode::kRealTimeLimited);
    std::vector<RunCommandState> states;
    control.SetObserver([&](const RunStatus& status) {
        states.push_back(status.state);
        control.Resume();
    });

    EXPECT_TRUE(control.WaitBeforeTick(Rational(2)).resumed);

    EXPECT_EQ(states, (std::vector<RunCommandState> {RunCommandState::kPaused, RunCommandState::kRunning}));
    EXPECT_EQ(control.Status().time, Rational(2));
    EXPECT_FALSE(RunControl(PacingMode::kUnlimited, false).WaitBeforeTick(Rational()).resumed);
}

TEST(RunControlTest, IgnoresCommandsOnceStopping) {
    RunControl control(PacingMode::kUnlimited, true);
    control.Stop();

    control.Resume();
    control.StepUntil(std::nullopt);
    control.Pause();

    EXPECT_TRUE(control.StopRequested());
    EXPECT_FALSE(control.WaitBeforeTick(Rational()).proceed);
    EXPECT_EQ(control.Status().state, RunCommandState::kStopping);
}

TEST(RunControlTest, FollowsAnExternalStopFlag) {
    std::atomic<bool> stop {false};
    const RunControl control(PacingMode::kUnlimited, stop);
    EXPECT_FALSE(control.StopRequested());

    stop = true;

    EXPECT_TRUE(control.StopRequested());
}

// Simulation time over wall-clock time, averaged over about one second.
TEST(RunControlTest, ComputesTheRealTimeFactor) {
    RunControl control(PacingMode::kUnlimited, false);
    const Clock::TimePoint start;
    control.AfterTick(Rational(), start, {});
    EXPECT_EQ(control.Status().real_time_factor, 0.0);

    control.AfterTick(Rational(1, 10), start + milliseconds(50), {});
    EXPECT_DOUBLE_EQ(control.Status().real_time_factor, 2.0);

    // Two seconds later at half speed: the old samples have left the window.
    for (int i = 1; i <= 40; ++i) {
        control.AfterTick(Rational(1, 10) + Rational(i, 40), start + milliseconds(50) + milliseconds(50 * i), {});
    }
    EXPECT_DOUBLE_EQ(control.Status().real_time_factor, 0.5);
    EXPECT_EQ(control.Status().ticks, 42U);
    EXPECT_EQ(control.Status().time, Rational(11, 10));
}

TEST(RunControlTest, InterruptsAWaitForAPauseAStopOrAPacingChange) {
    RunControl control(PacingMode::kRealTimeLimited, false);
    const TickPermission permission = control.WaitBeforeTick(Rational());
    EXPECT_FALSE(control.InterruptsWait(permission));

    control.SetPacing(PacingMode::kUnlimited);
    EXPECT_TRUE(control.InterruptsWait(permission));
    control.SetPacing(PacingMode::kRealTimeLimited);
    EXPECT_FALSE(control.InterruptsWait(permission));

    control.Pause();
    EXPECT_TRUE(control.InterruptsWait(permission));
    control.Resume();
    control.Stop();
    EXPECT_TRUE(control.InterruptsWait(permission));
}

// A GUI run is initialized completely and waits before its first tick.
TEST(SimulationRunControlTest, StartsPausedAfterInitialization) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    std::vector<RunStatus> pauses;
    std::vector<std::string> log_at_pause;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            pauses.push_back(status);
            log_at_pause = system.log;
            control.Stop();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1)), control), RunResult::kInterrupted);

    ASSERT_EQ(pauses.size(), 1U);
    EXPECT_EQ(pauses[0].ticks, 0U);
    EXPECT_EQ(pauses[0].time, Rational());
    EXPECT_EQ(log_at_pause, (std::vector<std::string> {"init a", "finish a"}));
    EXPECT_TRUE(Steps(system.log).empty());
    EXPECT_EQ(system.ReportsWith(report::Severity::kInfo, "stopped at t = 0").size(), 1U);
}

// A run that ends before any node can step still waits once at the start time, so a GUI run says it is ready and
// ends only after Play.
TEST(SimulationRunControlTest, ARunWithoutTicksStillWaitsOnceBeforeItEnds) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    std::vector<RunStatus> pauses;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            pauses.push_back(status);
            control.Resume();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 20)), control), RunResult::kCompleted);

    ASSERT_EQ(pauses.size(), 1U);
    EXPECT_EQ(pauses[0].ticks, 0U);
    EXPECT_EQ(pauses[0].time, Rational());
    EXPECT_TRUE(a.steps.empty());
    EXPECT_EQ(system.ReportsWith(report::Severity::kWarning, "No node was stepped").size(), 1U);
}

// A stop at that wait ends the run without ticks as interrupted.
TEST(SimulationRunControlTest, ARunWithoutTicksCanBeStoppedWhileItWaits) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            control.Stop();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1, 20)), control), RunResult::kInterrupted);
    EXPECT_EQ(system.ReportsWith(report::Severity::kWarning, "No node was stepped").size(), 0U);
}

// No node call while paused; the run continues where it was.
TEST(SimulationRunControlTest, ResumesWhereItPaused) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    std::size_t log_size_at_pause = 0;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            log_size_at_pause = system.log.size();
            control.Resume();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1)), control), RunResult::kCompleted);

    EXPECT_EQ(log_size_at_pause, 2U);
    EXPECT_EQ(a.steps.size(), 10U);
    EXPECT_EQ(control.Status().ticks, 10U);
    EXPECT_EQ(control.Status().time, Rational(9, 10));
}

// A pause requested inside a tick takes effect after the tick, never between two nodes of one tick.
TEST(SimulationRunControlTest, PausesOnlyBetweenTicks) {
    TestSystem system;
    FakeNode& source = system.Add("source", Rational(1, 10));
    system.Add("sensor", Rational(1, 10), {"in"});
    system.Connect("source", "out", "sensor", "in");
    RunControl control(PacingMode::kUnlimited, false);
    source.on_step = [&](const StepCall& call) {
        if (call.time == Rational(3, 10)) {
            control.Pause();
        }
        return StepOutcome {StepStatus::kOk, source.DefaultOutputs(call.time)};
    };
    std::vector<std::string> steps_at_pause;
    std::vector<RunStatus> pauses;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            pauses.push_back(status);
            steps_at_pause = Steps(system.log);
            control.Resume();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1)), control), RunResult::kCompleted);

    ASSERT_EQ(pauses.size(), 1U);
    EXPECT_EQ(pauses[0].ticks, 4U);
    EXPECT_EQ(pauses[0].time, Rational(3, 10));
    ASSERT_EQ(steps_at_pause.size(), 8U);
    EXPECT_EQ(steps_at_pause.back(), "step sensor t=3/10 source.out@3/10");
}

// Without a target, a step runs exactly one tick, i.e. the next base tick on which a node steps.
TEST(SimulationRunControlTest, AStepWithoutTargetRunsOneTick) {
    TestSystem system;
    const FakeNode& fast = system.Add("fast", Rational(1, 30));
    const FakeNode& slow = system.Add("slow", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    std::vector<Rational> pause_times;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state != RunCommandState::kPaused) {
            return;
        }
        pause_times.push_back(status.time);
        if (pause_times.size() <= 3) {
            control.StepUntil(std::nullopt);
        } else {
            control.Stop();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1)), control), RunResult::kInterrupted);

    EXPECT_EQ(pause_times, (std::vector<Rational> {Rational(), Rational(), Rational(1, 30), Rational(2, 30)}));
    EXPECT_EQ(fast.StepTimes(), (std::vector<Rational> {Rational(), Rational(1, 30), Rational(2, 30)}));
    EXPECT_EQ(slow.StepTimes(), (std::vector<Rational> {Rational()}));
}

// A step runs until the target input received a message, across producers of different rates.
TEST(SimulationRunControlTest, AStepRunsUntilTheTargetInputReceivedAMessage) {
    TestSystem system;
    system.Add("fast", Rational(1, 30));
    system.Add("slow", Rational(1, 10));
    const FakeNode& visualizer = system.AddBuiltIn("visualizer", {"fast", "slow"});
    system.Connect("fast", "out", "visualizer", "fast");
    system.Connect("slow", "out", "visualizer", "slow");
    const PortIndex ground_truth {system.IndexOf("visualizer"), 1};
    RunControl control(PacingMode::kUnlimited, true);
    std::vector<Rational> pause_times;
    std::vector<std::size_t> messages_at_pause;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state != RunCommandState::kPaused) {
            return;
        }
        pause_times.push_back(status.time);
        messages_at_pause.push_back(visualizer.messages.size());
        if (pause_times.size() <= 3) {
            control.StepUntil(ground_truth);
        } else {
            control.Stop();
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1)), control), RunResult::kInterrupted);

    EXPECT_EQ(pause_times, (std::vector<Rational> {Rational(), Rational(), Rational(1, 10), Rational(2, 10)}));
    // Tick 0: both producers; then three fast messages per slow one.
    EXPECT_EQ(messages_at_pause, (std::vector<std::size_t> {0, 2, 6, 10}));
    EXPECT_EQ(visualizer.messages.back(), "slow.out@1/5");
}

TEST(SimulationRunControlTest, AStepWhoseTargetNeverReceivesRunsToTheEnd) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    system.AddBuiltIn("visualizer");
    RunControl control(PacingMode::kUnlimited, true);
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            control.StepUntil(PortIndex {system.IndexOf("visualizer"), 0});
        }
    });

    EXPECT_EQ(system.Run(Unpaced(Rational(1)), control), RunResult::kCompleted);

    EXPECT_EQ(control.Status().ticks, 10U);
}

TEST(SimulationRunControlTest, StopsWhilePausedFromAnotherThread) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    bool paused = false;
    std::thread commander([&control, &paused] {
        paused = WaitUntilPaused(control);
        control.Stop();
    });

    const RunResult result = system.Run(Unpaced(std::nullopt), control);
    commander.join();

    EXPECT_TRUE(paused);
    EXPECT_EQ(result, RunResult::kInterrupted);
    EXPECT_EQ(control.Status().state, RunCommandState::kStopping);
    EXPECT_TRUE(Steps(system.log).empty());
}

TEST(SimulationRunControlTest, ResumesFromAnotherThread) {
    TestSystem system;
    const FakeNode& a = system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kUnlimited, true);
    bool paused = false;
    std::thread commander([&control, &paused] {
        paused = WaitUntilPaused(control);
        if (!paused) {
            control.Stop();
        }
        control.Resume();
    });

    const RunResult result = system.Run(Unpaced(Rational(1, 2)), control);
    commander.join();

    EXPECT_TRUE(paused);
    EXPECT_EQ(result, RunResult::kCompleted);
    EXPECT_EQ(a.steps.size(), 5U);
}

// Changing the pacing at run time starts a new real-time reference.
TEST(SimulationRunControlTest, APacingChangeResetsThePacer) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kRealTimeLimited, false);
    std::vector<std::chrono::nanoseconds> wall_times;
    a.on_step = [&](const StepCall& call) {
        wall_times.push_back(system.clock.Elapsed());
        if (call.time == Rational(3, 10)) {
            control.SetPacing(PacingMode::kUnlimited);
        } else if (call.time == Rational(6, 10)) {
            control.SetPacing(PacingMode::kRealTimeLimited);
        }
        return StepOutcome {StepStatus::kOk, a.DefaultOutputs(call.time)};
    };

    EXPECT_EQ(system.Run(Paced(Rational(1)), control), RunResult::kCompleted);

    EXPECT_EQ(wall_times, (std::vector<std::chrono::nanoseconds> {milliseconds(0), milliseconds(100), milliseconds(200), milliseconds(300), milliseconds(300), milliseconds(300),
                                                                  milliseconds(300), milliseconds(300), milliseconds(400), milliseconds(500)}));
}

// After a pause, the simulation continues from the moment of resuming and does not catch up.
TEST(SimulationRunControlTest, APauseResetsThePacer) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    RunControl control(PacingMode::kRealTimeLimited, false);
    std::vector<std::chrono::nanoseconds> wall_times;
    RecordWallTimes(system, a, wall_times);
    a.on_step = [&, step = a.on_step](const StepCall& call) {
        if (call.time == Rational(2, 10)) {
            control.Pause();
        }
        return step(call);
    };
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            system.clock.Advance(std::chrono::seconds(5));
            control.Resume();
        }
    });

    EXPECT_EQ(system.Run(Paced(Rational(5, 10)), control), RunResult::kCompleted);

    EXPECT_EQ(wall_times, (std::vector<std::chrono::nanoseconds> {milliseconds(0), milliseconds(100), milliseconds(200), milliseconds(5200), milliseconds(5300)}));
}

// A pause requested while the pacer sleeps takes effect without waiting for the end of the sleep.
TEST(SimulationRunControlTest, APauseEndsTheWaitOfThePacer) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1));
    RunControl control(PacingMode::kRealTimeLimited, false);
    std::vector<std::chrono::nanoseconds> wall_times;
    RecordWallTimes(system, a, wall_times);
    system.clock.on_sleep = [&control] { control.Pause(); };
    int pauses = 0;
    control.SetObserver([&](const RunStatus& status) {
        if (status.state == RunCommandState::kPaused) {
            ++pauses;
            system.clock.on_sleep = nullptr;
            control.Resume();
        }
    });

    EXPECT_EQ(system.Run(Paced(Rational(2)), control), RunResult::kCompleted);

    EXPECT_EQ(pauses, 1);
    EXPECT_EQ(wall_times, (std::vector<std::chrono::nanoseconds> {milliseconds(0), milliseconds(50)}));
}

// The run control publishes the real-time factor of the run.
TEST(SimulationRunControlTest, PublishesTheRealTimeFactor) {
    TestSystem system;
    FakeNode& a = system.Add("a", Rational(1, 10));
    a.on_step = [&](const StepCall& call) {
        system.clock.Advance(milliseconds(50));
        return StepOutcome {StepStatus::kOk, a.DefaultOutputs(call.time)};
    };
    RunControl control(PacingMode::kUnlimited, false);
    std::vector<double> factors;
    control.SetObserver([&factors](const RunStatus& status) { factors.push_back(status.real_time_factor); });

    system.Run(Unpaced(Rational(1)), control);

    ASSERT_EQ(factors.size(), 10U);
    EXPECT_EQ(factors.front(), 0.0);
    EXPECT_DOUBLE_EQ(factors.back(), 2.0);
}

// Event-driven nodes get one tick end after every tick in which they received a message, and none otherwise.
TEST(SimulationRunControlTest, EndsTicksOnlyForNodesThatReceivedMessages) {
    TestSystem system;
    system.Add("fast", Rational(1, 30));
    FakeNode& slow = system.Add("slow", Rational(1, 10));
    const FakeNode& writer = system.AddBuiltIn("writer", {"a", "b"});
    const FakeNode& idle = system.AddBuiltIn("idle");
    system.Connect("slow", "out", "writer", "a");
    system.Connect("slow", "out", "writer", "b");
    slow.on_step = [&slow](const StepCall& call) {
        // No message at 1/10.
        return StepOutcome {StepStatus::kOk, call.time == Rational(1, 10) ? std::vector<OsiBufferPtr> {} : slow.DefaultOutputs(call.time)};
    };

    system.Run(Unpaced(Rational(4, 10)));

    EXPECT_EQ(writer.messages.size(), 6U);
    EXPECT_EQ(writer.tick_ends, (std::vector<Rational> {Rational(), Rational(2, 10), Rational(3, 10)}));
    EXPECT_TRUE(idle.tick_ends.empty());
}

TEST(SimulationRunControlTest, AFailingTickEndStopsTheRun) {
    TestSystem system;
    system.Add("a", Rational(1, 10));
    FakeNode& writer = system.AddBuiltIn("writer");
    system.Connect("a", "out", "writer", "in");
    writer.on_tick_end = [] { throw std::runtime_error("disk full"); };

    EXPECT_EQ(system.Run(Unpaced(Rational(1))), RunResult::kFailed);

    EXPECT_EQ(system.ReportsWith(report::Severity::kError, "writer failed at the end of the tick at t = 0 s: disk full").size(), 1U);
    EXPECT_EQ(writer.shutdown_count, 1);
}

// Pausing and stepping change nothing but the wall-clock timing.
TEST(SimulationRunControlTest, PausesDoNotChangeTheCalls) {
    const auto run = [](const bool with_pauses) {
        TestSystem system;
        system.Add("driver", Rational(1, 50), {"in"});
        system.Add("esmini", Rational(1, 30), {"traffic"}, {"view"});
        system.Add("lidar", *Rational::Parse("0.05"), {"view"});
        system.AddBuiltIn("lidar writer");
        system.Connect("esmini", "view", "lidar", "view");
        system.Connect("lidar", "out", "driver", "in");
        system.Connect("driver", "out", "esmini", "traffic");
        system.Connect("lidar", "out", "lidar writer", "in");
        RunControl control(PacingMode::kUnlimited, with_pauses);
        if (with_pauses) {
            // Pause after every tick; alternately resume and step.
            control.SetObserver([&control, paused_after = std::uint64_t {0}](const RunStatus& status) mutable {
                if (status.state == RunCommandState::kPaused) {
                    if (status.ticks % 2 == 0) {
                        control.Resume();
                    } else {
                        control.StepUntil(std::nullopt);
                    }
                } else if (status.ticks > paused_after) {
                    paused_after = status.ticks;
                    control.Pause();
                }
            });
        }
        system.Run(Unpaced(Rational(1)), control);
        return system.log;
    };

    EXPECT_EQ(run(true), run(false));
}

}  // namespace
}  // namespace vecosim::cosim
