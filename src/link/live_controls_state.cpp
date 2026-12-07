// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/live_controls_state.h"

namespace vecosim::link {

LiveControlsState LiveControlsState::For(const LiveRunFacts& facts) {
    LiveControlsState controls;
    switch (facts.state) {
        case RunState::kNone:
        case RunState::kStopping:
            break;
        case RunState::kStarting:
        case RunState::kLoading:
            controls.pause = facts.play_queued;
            controls.stop = true;
            break;
        case RunState::kPreparing:
            controls.play = !facts.play_queued;
            controls.pause = facts.play_queued;
            controls.stop = true;
            controls.pacing = true;
            break;
        case RunState::kReady:
        case RunState::kPaused:
            controls.play = true;
            controls.step = true;
            controls.stop = true;
            controls.pacing = true;
            break;
        case RunState::kRunning:
            controls.pause = true;
            controls.stop = true;
            controls.pacing = true;
            break;
        case RunState::kFinished:
        case RunState::kFailed:
        case RunState::kCrashed:
            controls.play = facts.system_open && facts.engine_done;
            break;
    }
    return controls;
}

}  // namespace vecosim::link
