// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/live_controls_state.h"

#include <gtest/gtest.h>

namespace vecosim::link {
namespace {

// The controls in a state, for an open system whose last engine has ended.
LiveControlsState In(const RunState state, const bool play_queued = false, const bool engine_done = true, const bool system_open = true) {
    return LiveControlsState::For({state, system_open, engine_done, play_queued});
}

LiveControlsState Controls(const bool play, const bool pause, const bool step, const bool stop, const bool pacing) { return {play, pause, step, stop, pacing}; }

TEST(LiveControlsStateTest, NothingIsOfferedWithoutASystem) { EXPECT_EQ(In(RunState::kNone, false, true, false), Controls(false, false, false, false, false)); }

TEST(LiveControlsStateTest, AStartingEngineCanOnlyBeStopped) {
    EXPECT_EQ(In(RunState::kStarting), Controls(false, false, false, true, false));
    EXPECT_EQ(In(RunState::kLoading), Controls(false, false, false, true, false));
}

TEST(LiveControlsStateTest, AQueuedPlayWhileStartingCanBeWithdrawnWithPause) {
    // Play after the end starts a new run that runs once it is ready; Pause withdraws that.
    const LiveControlsState starting = In(RunState::kStarting, true);
    EXPECT_EQ(starting, Controls(false, true, false, true, false));
    EXPECT_TRUE(starting.ShowsPause());
    EXPECT_EQ(In(RunState::kLoading, true), Controls(false, true, false, true, false));
}

TEST(LiveControlsStateTest, PreparingOffersPlayUntilItIsQueued) {
    const LiveControlsState preparing = In(RunState::kPreparing);
    EXPECT_EQ(preparing, Controls(true, false, false, true, true));
    EXPECT_FALSE(preparing.ShowsPause());

    const LiveControlsState queued = In(RunState::kPreparing, true);
    EXPECT_EQ(queued, Controls(false, true, false, true, true));
    EXPECT_TRUE(queued.ShowsPause());
}

TEST(LiveControlsStateTest, ReadyAndPausedOfferPlayStepStopAndPacing) {
    EXPECT_EQ(In(RunState::kReady), Controls(true, false, true, true, true));
    EXPECT_EQ(In(RunState::kPaused), Controls(true, false, true, true, true));
    EXPECT_FALSE(In(RunState::kPaused).ShowsPause());
}

TEST(LiveControlsStateTest, RunningOffersPauseStopAndPacing) {
    const LiveControlsState running = In(RunState::kRunning);
    EXPECT_EQ(running, Controls(false, true, false, true, true));
    EXPECT_TRUE(running.ShowsPause());
}

TEST(LiveControlsStateTest, NothingIsOfferedWhileStopping) { EXPECT_EQ(In(RunState::kStopping), Controls(false, false, false, false, false)); }

TEST(LiveControlsStateTest, AfterTheEndPlayStartsANewRunOnceTheEngineHasEnded) {
    for (const RunState state : {RunState::kFinished, RunState::kFailed, RunState::kCrashed}) {
        EXPECT_EQ(In(state), Controls(true, false, false, false, false)) << ToString(state);
        EXPECT_EQ(In(state, false, false), Controls(false, false, false, false, false)) << ToString(state);
        EXPECT_EQ(In(state, false, true, false), Controls(false, false, false, false, false)) << ToString(state);
    }
}

TEST(LiveControlsStateTest, PreviousIsNeverOfferedInALiveRun) {
    // Stepping back needs a history buffer of past frames; the playback bar shows Previous disabled in every state.
    for (const RunState state : {RunState::kNone, RunState::kStarting, RunState::kLoading, RunState::kPreparing, RunState::kReady, RunState::kRunning, RunState::kPaused,
                                 RunState::kStopping, RunState::kFinished, RunState::kFailed, RunState::kCrashed}) {
        for (const bool queued : {false, true}) {
            EXPECT_FALSE(In(state, queued).previous) << ToString(state);
        }
    }
}

TEST(LiveControlsStateTest, ThePlayPauseButtonHasOneMeaningInEveryState) {
    // Play and Pause share one button, so they are never offered together, queued or not.
    for (const RunState state : {RunState::kNone, RunState::kStarting, RunState::kLoading, RunState::kPreparing, RunState::kReady, RunState::kRunning, RunState::kPaused,
                                 RunState::kStopping, RunState::kFinished, RunState::kFailed, RunState::kCrashed}) {
        for (const bool queued : {false, true}) {
            const LiveControlsState controls = In(state, queued);
            EXPECT_FALSE(controls.play && controls.pause) << ToString(state);
        }
    }
}

}  // namespace
}  // namespace vecosim::link
