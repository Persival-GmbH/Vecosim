// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/run_state_machine.h"

namespace vecosim::link {

namespace {

// Helper for std::visit with lambdas.
template <typename... Handlers>
struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

template <typename... Handlers>
Overloaded(Handlers...) -> Overloaded<Handlers...>;

// States in which the engine process runs and has not said Finished.
bool EngineActive(const RunState state) {
    switch (state) {
        case RunState::kStarting:
        case RunState::kLoading:
        case RunState::kPreparing:
        case RunState::kReady:
        case RunState::kRunning:
        case RunState::kPaused:
        case RunState::kStopping:
            return true;
        default:
            return false;
    }
}

}  // namespace

std::string_view ToString(const RunState state) {
    switch (state) {
        case RunState::kNone:
            return "None";
        case RunState::kStarting:
            return "Starting";
        case RunState::kLoading:
            return "Loading";
        case RunState::kPreparing:
            return "Preparing";
        case RunState::kReady:
            return "Ready";
        case RunState::kRunning:
            return "Running";
        case RunState::kPaused:
            return "Paused";
        case RunState::kStopping:
            return "Stopping";
        case RunState::kFinished:
            return "Finished";
        case RunState::kFailed:
            return "Failed";
        case RunState::kCrashed:
            return "Crashed";
    }
    return "Unknown";
}

bool RunStateMachine::OnEvent(const LinkEvent& event) {
    const std::optional<RunState> next = Next(event);
    if (!next) {
        return false;
    }
    if (std::holds_alternative<EngineStarted>(event)) {
        finished_ = false;
        result_.reset();
    } else if (std::holds_alternative<PreparationStarted>(event)) {
        engine_paused_ = false;
        frame_set_drawn_ = false;
    } else if (std::holds_alternative<PreparationDone>(event)) {
        frame_set_drawn_ = true;
    } else if (const auto* changed = std::get_if<StateChangedReceived>(&event); changed != nullptr && state_ == RunState::kPreparing) {
        engine_paused_ = changed->state == proto::ENGINE_STATE_PAUSED;
    } else if (const auto* finished = std::get_if<FinishedReceived>(&event)) {
        finished_ = true;
        result_ = finished->result;
    }
    state_ = *next;
    return true;
}

std::optional<RunState> RunStateMachine::Next(const LinkEvent& event) const {
    const RunState state = state_;
    return std::visit(
        Overloaded {
            [state](const EngineStarted&) -> std::optional<RunState> {
                if (state == RunState::kNone || state == RunState::kFinished || state == RunState::kFailed || state == RunState::kCrashed) {
                    return RunState::kStarting;
                }
                return std::nullopt;
            },
            [state](const EngineStartFailed&) -> std::optional<RunState> { return state == RunState::kStarting ? std::optional<RunState>(RunState::kFailed) : std::nullopt; },
            [state](const HelloReceived&) -> std::optional<RunState> {
                if (state == RunState::kStopping) {
                    return state;  // sent before the engine received Stop
                }
                return state == RunState::kStarting ? std::optional<RunState>(RunState::kLoading) : std::nullopt;
            },
            [state](const LoadedReceived&) -> std::optional<RunState> {
                return state == RunState::kLoading || state == RunState::kStopping ? std::optional<RunState>(state) : std::nullopt;
            },
            [this](const StateChangedReceived& changed) { return OnEngineState(changed.state); },
            [state](const FinishedReceived&) -> std::optional<RunState> {
                switch (state) {
                    case RunState::kLoading:
                        return RunState::kFailed;
                    case RunState::kPreparing:
                    case RunState::kReady:
                    case RunState::kRunning:
                    case RunState::kPaused:
                    case RunState::kStopping:
                        return RunState::kFinished;
                    default:
                        return std::nullopt;
                }
            },
            [state](const PreparationStarted&) -> std::optional<RunState> { return state == RunState::kReady ? std::optional<RunState>(RunState::kPreparing) : std::nullopt; },
            [this, state](const PreparationDone&) -> std::optional<RunState> {
                if (state != RunState::kPreparing) {
                    return std::nullopt;
                }
                return engine_paused_ ? RunState::kReady : RunState::kPreparing;
            },
            [state](const StopRequested&) -> std::optional<RunState> {
                return EngineActive(state) && state != RunState::kStopping ? std::optional<RunState>(RunState::kStopping) : std::nullopt;
            },
            [state](const StopTimedOut&) -> std::optional<RunState> { return state == RunState::kStopping ? std::optional<RunState>(RunState::kCrashed) : std::nullopt; },
            [this, state](const ProcessEnded&) -> std::optional<RunState> {
                if (EngineActive(state)) {
                    return RunState::kCrashed;  // No Finished before the end
                }
                // Expected after Finished, after a failed start and after a kill.
                if (finished_ || state == RunState::kFailed || state == RunState::kCrashed) {
                    return state;
                }
                return std::nullopt;
            },
        },
        event);
}

std::optional<RunState> RunStateMachine::OnEngineState(const proto::EngineState state) const {
    if (state == proto::ENGINE_STATE_STOPPING && EngineActive(state_) && state_ != RunState::kStarting) {
        return RunState::kStopping;
    }
    switch (state_) {
        case RunState::kLoading:
            if (state == proto::ENGINE_STATE_LOADING) {
                return RunState::kLoading;
            }
            if (state == proto::ENGINE_STATE_READY) {
                return RunState::kReady;
            }
            return std::nullopt;
        case RunState::kPreparing:
            // The engine runs the first step and pauses; the run is offered once the frame set is drawn as well.
            if (state == proto::ENGINE_STATE_RUNNING || state == proto::ENGINE_STATE_READY) {
                return RunState::kPreparing;
            }
            if (state == proto::ENGINE_STATE_PAUSED) {
                return frame_set_drawn_ ? RunState::kReady : RunState::kPreparing;
            }
            return std::nullopt;
        case RunState::kReady:
        case RunState::kRunning:
        case RunState::kPaused:
            if (state == proto::ENGINE_STATE_RUNNING) {
                return RunState::kRunning;
            }
            if (state == proto::ENGINE_STATE_PAUSED) {
                return RunState::kPaused;
            }
            if (state == proto::ENGINE_STATE_READY && state_ == RunState::kReady) {
                return RunState::kReady;
            }
            return std::nullopt;
        case RunState::kStopping:
            // Sent before the engine received Stop.
            if (state == proto::ENGINE_STATE_LOADING || state == proto::ENGINE_STATE_READY || state == proto::ENGINE_STATE_RUNNING || state == proto::ENGINE_STATE_PAUSED) {
                return RunState::kStopping;
            }
            return std::nullopt;
        default:
            return std::nullopt;
    }
}

AvailableCommands RunStateMachine::Commands() const {
    AvailableCommands commands;
    switch (state_) {
        case RunState::kStarting:
        case RunState::kLoading:
            commands.stop = true;
            break;
        case RunState::kPreparing:
            commands.play = true;  // remembered: the run starts once the first frame set is drawn
            commands.stop = true;
            commands.pacing = true;
            break;
        case RunState::kReady:
        case RunState::kPaused:
            commands.play = true;
            commands.step = true;
            commands.stop = true;
            commands.pacing = true;
            break;
        case RunState::kRunning:
            commands.pause = true;
            commands.stop = true;
            commands.pacing = true;
            break;
        case RunState::kFinished:
        case RunState::kFailed:
        case RunState::kCrashed:
            commands.play = true;
            break;
        case RunState::kNone:
        case RunState::kStopping:
            break;
    }
    return commands;
}

}  // namespace vecosim::link
