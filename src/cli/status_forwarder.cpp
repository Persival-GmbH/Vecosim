// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/status_forwarder.h"

#include <utility>

#include "link/engine_link.h"

namespace vecosim::cli {

link::proto::EngineState EngineStateOf(const cosim::RunStatus& status) {
    switch (status.state) {
        case cosim::RunCommandState::kPaused:
            return status.ticks == 0 ? link::proto::ENGINE_STATE_READY : link::proto::ENGINE_STATE_PAUSED;
        case cosim::RunCommandState::kStopping:
            return link::proto::ENGINE_STATE_STOPPING;
        case cosim::RunCommandState::kRunning:
        case cosim::RunCommandState::kStepping:
            break;
    }
    return link::proto::ENGINE_STATE_RUNNING;
}

link::proto::ControlMessage StatusForwarder::Ready(const cosim::Rational& start_time) {
    state_ = link::proto::ENGINE_STATE_READY;
    link::proto::ControlMessage message;
    message.mutable_state_changed()->set_state(link::proto::ENGINE_STATE_READY);
    *message.mutable_state_changed()->mutable_time() = link::ToProto(start_time);
    return message;
}

std::vector<link::proto::ControlMessage> StatusForwarder::OnStatus(const cosim::RunStatus& status, const std::chrono::steady_clock::time_point now) {
    std::vector<link::proto::ControlMessage> messages;
    const link::proto::EngineState state = EngineStateOf(status);
    const bool state_changes = !state_ || *state_ != state;
    const bool interval_passed = !last_progress_ || now - *last_progress_ >= progress_interval_;
    if (status.ticks != reported_ticks_ && (state_changes || interval_passed)) {
        messages.push_back(ProgressOf(status));
        reported_ticks_ = status.ticks;
        last_progress_ = now;
    }
    if (state_changes) {
        link::proto::ControlMessage message;
        message.mutable_state_changed()->set_state(state);
        *message.mutable_state_changed()->mutable_time() = link::ToProto(status.time);
        messages.push_back(std::move(message));
        state_ = state;
    }
    last_status_ = status;
    return messages;
}

std::optional<link::proto::ControlMessage> StatusForwarder::FinalProgress() const {
    if (!last_status_ || last_status_->ticks == reported_ticks_) {
        return std::nullopt;
    }
    return ProgressOf(*last_status_);
}

link::proto::ControlMessage StatusForwarder::ProgressOf(const cosim::RunStatus& status) {
    link::proto::ControlMessage message;
    link::proto::Progress& progress = *message.mutable_progress();
    *progress.mutable_time() = link::ToProto(status.time);
    progress.set_real_time_factor(status.real_time_factor);
    progress.set_ticks(status.ticks);
    return message;
}

}  // namespace vecosim::cli
