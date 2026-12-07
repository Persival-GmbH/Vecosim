// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/run_state_machine.h"

#include <initializer_list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::link {
namespace {

const std::vector<RunState> kAllStates {RunState::kNone,   RunState::kStarting, RunState::kLoading,  RunState::kPreparing, RunState::kReady,  RunState::kRunning,
                                        RunState::kPaused, RunState::kStopping, RunState::kFinished, RunState::kFailed,    RunState::kCrashed};

StateChangedReceived Engine(const proto::EngineState state) { return StateChangedReceived {state}; }

// Applies events that must all be accepted.
void Apply(RunStateMachine& machine, std::initializer_list<LinkEvent> events) {
    for (const LinkEvent& event : events) {
        ASSERT_TRUE(machine.OnEvent(event)) << "in state " << ToString(machine.State());
    }
}

// A machine brought into the given state by valid events.
RunStateMachine InState(const RunState state) {
    RunStateMachine machine;
    switch (state) {
        case RunState::kNone:
            break;
        case RunState::kStarting:
            Apply(machine, {EngineStarted {}});
            break;
        case RunState::kLoading:
            Apply(machine, {EngineStarted {}, HelloReceived {}, LoadedReceived {}});
            break;
        case RunState::kReady:
            Apply(machine, {EngineStarted {}, HelloReceived {}, LoadedReceived {}, Engine(proto::ENGINE_STATE_READY)});
            break;
        case RunState::kPreparing:
            machine = InState(RunState::kReady);
            Apply(machine, {PreparationStarted {}});
            break;
        case RunState::kRunning:
            machine = InState(RunState::kReady);
            Apply(machine, {Engine(proto::ENGINE_STATE_RUNNING)});
            break;
        case RunState::kPaused:
            machine = InState(RunState::kRunning);
            Apply(machine, {Engine(proto::ENGINE_STATE_PAUSED)});
            break;
        case RunState::kStopping:
            machine = InState(RunState::kRunning);
            Apply(machine, {StopRequested {}});
            break;
        case RunState::kFinished:
            machine = InState(RunState::kRunning);
            Apply(machine, {FinishedReceived {cosim::RunResult::kCompleted}, ProcessEnded {0, false}});
            break;
        case RunState::kFailed:
            Apply(machine, {EngineStarted {}, EngineStartFailed {}});
            break;
        case RunState::kCrashed:
            machine = InState(RunState::kRunning);
            Apply(machine, {ProcessEnded {0, true}});
            break;
    }
    EXPECT_EQ(machine.State(), state);
    return machine;
}

// The state after an event in a state; the state itself if the event is rejected.
RunState After(const RunState state, const LinkEvent& event, bool* accepted = nullptr) {
    RunStateMachine machine = InState(state);
    const bool result = machine.OnEvent(event);
    if (accepted != nullptr) {
        *accepted = result;
    }
    return machine.State();
}

TEST(RunStateMachineTest, GoesThroughARegularRun) {
    RunStateMachine machine;
    EXPECT_EQ(machine.State(), RunState::kNone);

    Apply(machine, {EngineStarted {}});
    EXPECT_EQ(machine.State(), RunState::kStarting);
    Apply(machine, {HelloReceived {}, Engine(proto::ENGINE_STATE_LOADING), LoadedReceived {}});
    EXPECT_EQ(machine.State(), RunState::kLoading);
    Apply(machine, {Engine(proto::ENGINE_STATE_READY)});
    EXPECT_EQ(machine.State(), RunState::kReady);
    Apply(machine, {Engine(proto::ENGINE_STATE_RUNNING), Engine(proto::ENGINE_STATE_PAUSED), Engine(proto::ENGINE_STATE_RUNNING)});
    EXPECT_EQ(machine.State(), RunState::kRunning);
    Apply(machine, {Engine(proto::ENGINE_STATE_STOPPING)});
    EXPECT_EQ(machine.State(), RunState::kStopping);
    Apply(machine, {FinishedReceived {cosim::RunResult::kCompleted}});
    EXPECT_EQ(machine.State(), RunState::kFinished);
    Apply(machine, {ProcessEnded {0, false}});

    EXPECT_EQ(machine.State(), RunState::kFinished);
    EXPECT_EQ(machine.Result(), cosim::RunResult::kCompleted);
}

// A runtime error ends the run as Finished with the result Failed.
TEST(RunStateMachineTest, ARuntimeErrorFinishesWithAFailedResult) {
    RunStateMachine machine = InState(RunState::kRunning);

    Apply(machine, {FinishedReceived {cosim::RunResult::kFailed}, ProcessEnded {1, false}});

    EXPECT_EQ(machine.State(), RunState::kFinished);
    EXPECT_EQ(machine.Result(), cosim::RunResult::kFailed);
}

// A system that cannot be loaded ends in Failed.
TEST(RunStateMachineTest, ALoadingErrorFails) {
    RunStateMachine machine = InState(RunState::kLoading);

    Apply(machine, {FinishedReceived {std::nullopt}, ProcessEnded {2, false}});

    EXPECT_EQ(machine.State(), RunState::kFailed);
    EXPECT_FALSE(machine.Result());
}

TEST(RunStateMachineTest, AnEngineThatCannotStartFails) { EXPECT_EQ(After(RunState::kStarting, EngineStartFailed {}), RunState::kFailed); }

// The process ending without Finished is a crash in every state with a running engine.
TEST(RunStateMachineTest, AnEndWithoutFinishedIsACrash) {
    for (const RunState state : {RunState::kStarting, RunState::kLoading, RunState::kReady, RunState::kRunning, RunState::kPaused, RunState::kStopping}) {
        for (const bool crashed : {false, true}) {
            bool accepted = false;
            EXPECT_EQ(After(state, ProcessEnded {crashed ? 139 : 0, crashed}, &accepted), RunState::kCrashed) << ToString(state);
            EXPECT_TRUE(accepted);
        }
    }
}

// After Finished, a failed start or a kill, the end of the process is expected, whatever its exit code.
TEST(RunStateMachineTest, AnEndAfterFinishedChangesNothing) {
    for (const RunState state : {RunState::kFinished, RunState::kFailed, RunState::kCrashed}) {
        for (const bool crashed : {false, true}) {
            bool accepted = false;
            EXPECT_EQ(After(state, ProcessEnded {1, crashed}, &accepted), state) << ToString(state);
            EXPECT_TRUE(accepted);
        }
    }
    bool accepted = true;
    EXPECT_EQ(After(RunState::kNone, ProcessEnded {}, &accepted), RunState::kNone);
    EXPECT_FALSE(accepted);
}

// An engine that does not stop in time is killed.
TEST(RunStateMachineTest, AStopTimeoutIsACrash) {
    RunStateMachine machine = InState(RunState::kStopping);

    Apply(machine, {StopTimedOut {}, ProcessEnded {9, true}});

    EXPECT_EQ(machine.State(), RunState::kCrashed);
    EXPECT_FALSE(machine.Result());
}

TEST(RunStateMachineTest, StopIsPossibleWhileTheEngineRuns) {
    for (const RunState state : kAllStates) {
        bool accepted = false;
        const RunState after = After(state, StopRequested {}, &accepted);
        const bool expected = state == RunState::kStarting || state == RunState::kLoading || state == RunState::kPreparing || state == RunState::kReady ||
                              state == RunState::kRunning || state == RunState::kPaused;
        EXPECT_EQ(accepted, expected) << ToString(state);
        EXPECT_EQ(after, expected ? RunState::kStopping : state) << ToString(state);
    }
}

// While stopping, state changes the engine sent before it received Stop are accepted and ignored.
TEST(RunStateMachineTest, IgnoresStaleStatesWhileStopping) {
    RunStateMachine machine = InState(RunState::kStopping);

    Apply(machine, {Engine(proto::ENGINE_STATE_RUNNING), Engine(proto::ENGINE_STATE_PAUSED), Engine(proto::ENGINE_STATE_STOPPING)});

    EXPECT_EQ(machine.State(), RunState::kStopping);
    Apply(machine, {FinishedReceived {cosim::RunResult::kInterrupted}});
    EXPECT_EQ(machine.State(), RunState::kFinished);
    EXPECT_EQ(machine.Result(), cosim::RunResult::kInterrupted);
}

// A stop while starting or loading crosses the engine's Hello and Loaded; they are not protocol errors.
TEST(RunStateMachineTest, AcceptsHelloAndLoadedWhileStopping) {
    RunStateMachine machine = InState(RunState::kStarting);

    Apply(machine, {StopRequested {}, HelloReceived {}, LoadedReceived {}, Engine(proto::ENGINE_STATE_READY), FinishedReceived {cosim::RunResult::kInterrupted}});

    EXPECT_EQ(machine.State(), RunState::kFinished);
}

// Play after the end starts a new engine process for a new run (one process per run).
TEST(RunStateMachineTest, StartsANewRunAfterTheEnd) {
    for (const RunState state : kAllStates) {
        bool accepted = false;
        RunStateMachine machine = InState(state);
        accepted = machine.OnEvent(EngineStarted {});
        const bool expected = state == RunState::kNone || state == RunState::kFinished || state == RunState::kFailed || state == RunState::kCrashed;
        EXPECT_EQ(accepted, expected) << ToString(state);
        if (expected) {
            EXPECT_EQ(machine.State(), RunState::kStarting);
            EXPECT_FALSE(machine.Result());
        }
    }
}

TEST(RunStateMachineTest, RejectsEventsInTheWrongState) {
    struct Case {
        RunState state;
        LinkEvent event;
    };

    const std::vector<Case> cases {
        {RunState::kNone, HelloReceived {}},
        {RunState::kLoading, HelloReceived {}},
        {RunState::kRunning, HelloReceived {}},
        {RunState::kStarting, LoadedReceived {}},
        {RunState::kReady, LoadedReceived {}},
        {RunState::kStarting, Engine(proto::ENGINE_STATE_READY)},
        {RunState::kStarting, Engine(proto::ENGINE_STATE_STOPPING)},
        {RunState::kLoading, Engine(proto::ENGINE_STATE_RUNNING)},
        {RunState::kRunning, Engine(proto::ENGINE_STATE_LOADING)},
        {RunState::kRunning, Engine(proto::ENGINE_STATE_READY)},
        {RunState::kRunning, Engine(proto::ENGINE_STATE_UNSPECIFIED)},
        {RunState::kStopping, Engine(proto::ENGINE_STATE_UNSPECIFIED)},
        {RunState::kFinished, Engine(proto::ENGINE_STATE_RUNNING)},
        {RunState::kNone, FinishedReceived {}},
        {RunState::kStarting, FinishedReceived {}},
        {RunState::kFinished, FinishedReceived {}},
        {RunState::kFailed, FinishedReceived {}},
        {RunState::kCrashed, FinishedReceived {}},
        {RunState::kRunning, EngineStartFailed {}},
        {RunState::kRunning, StopTimedOut {}},
        {RunState::kFinished, StopTimedOut {}},
        {RunState::kRunning, PreparationStarted {}},
        {RunState::kLoading, PreparationStarted {}},
        {RunState::kReady, PreparationDone {}},
        {RunState::kRunning, PreparationDone {}},
        {RunState::kPreparing, Engine(proto::ENGINE_STATE_LOADING)},
    };
    for (const Case& test_case : cases) {
        bool accepted = true;
        EXPECT_EQ(After(test_case.state, test_case.event, &accepted), test_case.state) << ToString(test_case.state) << " event " << test_case.event.index();
        EXPECT_FALSE(accepted) << ToString(test_case.state) << " event " << test_case.event.index();
    }
}

// The first frame set is produced by one step and drawn completely before the run is offered.
TEST(RunStateMachineTest, IsReadyOnlyWhenTheFirstFrameSetIsDrawnAndTheEngineHasPaused) {
    RunStateMachine drawn_last = InState(RunState::kPreparing);
    Apply(drawn_last, {Engine(proto::ENGINE_STATE_RUNNING), Engine(proto::ENGINE_STATE_PAUSED)});
    EXPECT_EQ(drawn_last.State(), RunState::kPreparing);
    Apply(drawn_last, {PreparationDone {}});
    EXPECT_EQ(drawn_last.State(), RunState::kReady);

    RunStateMachine paused_last = InState(RunState::kPreparing);
    Apply(paused_last, {Engine(proto::ENGINE_STATE_RUNNING), PreparationDone {}});
    EXPECT_EQ(paused_last.State(), RunState::kPreparing);
    Apply(paused_last, {Engine(proto::ENGINE_STATE_PAUSED)});
    EXPECT_EQ(paused_last.State(), RunState::kReady);
    Apply(paused_last, {Engine(proto::ENGINE_STATE_RUNNING)});
    EXPECT_EQ(paused_last.State(), RunState::kRunning);
}

TEST(RunStateMachineTest, ARunEndingWhilePreparingFinishes) {
    EXPECT_EQ(After(RunState::kPreparing, FinishedReceived {cosim::RunResult::kFailed}), RunState::kFinished);
    EXPECT_EQ(After(RunState::kPreparing, ProcessEnded {0, true}), RunState::kCrashed);
    EXPECT_EQ(After(RunState::kPreparing, Engine(proto::ENGINE_STATE_STOPPING)), RunState::kStopping);
}

// Which controls are enabled in which state.
TEST(RunStateMachineTest, OffersTheCommandsOfEachState) {
    const auto commands = [](const bool play, const bool pause, const bool step, const bool stop, const bool pacing) {
        return AvailableCommands {play, pause, step, stop, pacing};
    };
    EXPECT_EQ(InState(RunState::kNone).Commands(), commands(false, false, false, false, false));
    EXPECT_EQ(InState(RunState::kStarting).Commands(), commands(false, false, false, true, false));
    EXPECT_EQ(InState(RunState::kLoading).Commands(), commands(false, false, false, true, false));
    EXPECT_EQ(InState(RunState::kPreparing).Commands(), commands(true, false, false, true, true));
    EXPECT_EQ(InState(RunState::kReady).Commands(), commands(true, false, true, true, true));
    EXPECT_EQ(InState(RunState::kRunning).Commands(), commands(false, true, false, true, true));
    EXPECT_EQ(InState(RunState::kPaused).Commands(), commands(true, false, true, true, true));
    EXPECT_EQ(InState(RunState::kStopping).Commands(), commands(false, false, false, false, false));
    EXPECT_EQ(InState(RunState::kFinished).Commands(), commands(true, false, false, false, false));
    EXPECT_EQ(InState(RunState::kFailed).Commands(), commands(true, false, false, false, false));
    EXPECT_EQ(InState(RunState::kCrashed).Commands(), commands(true, false, false, false, false));
}

TEST(RunStateMachineTest, NamesEveryState) {
    for (const RunState state : kAllStates) {
        EXPECT_NE(ToString(state), "Unknown");
    }
    EXPECT_EQ(ToString(RunState::kRunning), "Running");
}

}  // namespace
}  // namespace vecosim::link
