// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_LIVE_CONTROLS_STATE_H_
#define VECOSIM_LINK_LIVE_CONTROLS_STATE_H_

#include "link/run_state_machine.h"

namespace vecosim::link {

/// What the GUI knows about a live run besides its state, as far as the controls depend on it.
struct LiveRunFacts {
    RunState state = RunState::kNone;  ///< The state of the run (RunStateMachine).
    bool system_open = false;          ///< A system is open, so a new run can be started.
    bool engine_done = true;           ///< The last engine has ended and its end was handled; a new one may start.
    bool play_queued = false;          ///< Play was pressed before the run was ready; it starts as soon as it is ready.
};

/**
 * @brief Which controls of a live run are enabled: pure logic, no Qt.
 *
 * | State | Play | Pause | Step | Stop | Pacing |
 * |---|---|---|---|---|---|
 * | None, Stopping | | | | | |
 * | Starting, Loading | | if Play is queued | | yes | |
 * | Preparing | unless Play is queued | if Play is queued | | yes | yes |
 * | Ready, Paused | yes | | yes | yes | yes |
 * | Running | | yes | | yes | yes |
 * | Finished, Failed, Crashed | once the engine has ended and a system is open | | | | |
 *
 * Previous (the previous frame) is never offered in a live run: stepping back needs a history buffer of past frames, so
 * the action stays disabled in every state.
 *
 * Play pressed before the run is ready is queued; Pause then withdraws it, so the Play/Pause button shows Pause
 * (shows_pause). One engine runs per run: Play after the end starts a new run only when the last engine
 * has ended. Stop is offered while an engine starts, because a hanging start must be ended as well.
 */
struct LiveControlsState {
    bool play = false;      ///< Play runs, resumes, queues the run while it is prepared, or starts a new run after the end.
    bool pause = false;     ///< Pause pauses the run, or withdraws a queued Play.
    bool step = false;      ///< Next steps to the next ground-truth frame.
    bool stop = false;      ///< Stop ends the run (or the starting engine).
    bool pacing = false;    ///< The pacing can be changed.
    bool previous = false;  ///< Previous steps back to the previous frame; never offered in a live run (needs a history buffer of past frames).

    /// @return Whether the Play/Pause button shows Pause (pause is offered), otherwise Play.
    [[nodiscard]] bool ShowsPause() const { return pause; }

    /**
     * @brief The controls for a run.
     * @param facts The state of the run and what else the controls depend on.
     * @return The enabled controls.
     */
    [[nodiscard]] static LiveControlsState For(const LiveRunFacts& facts);

    /// @return True if both enable the same controls.
    friend bool operator==(const LiveControlsState& lhs, const LiveControlsState& rhs) {
        return lhs.play == rhs.play && lhs.pause == rhs.pause && lhs.step == rhs.step && lhs.previous == rhs.previous && lhs.stop == rhs.stop && lhs.pacing == rhs.pacing;
    }

    /// @return True if they enable different controls.
    friend bool operator!=(const LiveControlsState& lhs, const LiveControlsState& rhs) { return !(lhs == rhs); }
};

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_LIVE_CONTROLS_STATE_H_
