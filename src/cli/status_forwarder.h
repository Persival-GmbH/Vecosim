// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_STATUS_FORWARDER_H_
#define VECOSIM_CLI_STATUS_FORWARDER_H_

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "cosim/rational.h"
#include "cosim/run_control.h"
#include "link/engine_link.pb.h"

namespace vecosim::cli {

/// Shortest wall-clock distance between two Progress messages: at most 10 per second.
inline constexpr std::chrono::milliseconds kProgressInterval {100};

/// @return The engine state of a run status: Ready while paused before the first tick, else Running, Paused or Stopping.
link::proto::EngineState EngineStateOf(const cosim::RunStatus& status);

/**
 * @brief Turns the run control's status, published after every tick, into the control messages StateChanged and
 * Progress: a StateChanged for every change of the engine state, and a Progress at most every kProgressInterval,
 * plus one right before a state change, so the GUI's time is current when the run pauses. Pure logic; used on the
 * engine thread.
 */
class StatusForwarder {
   public:
    /// @param progress_interval Shortest wall-clock distance between two Progress messages.
    explicit StatusForwarder(std::chrono::milliseconds progress_interval = kProgressInterval) : progress_interval_(progress_interval) {}

    /**
     * @brief The state after loading: Ready at the start time.
     * @param start_time The start time of the run.
     * @return StateChanged(Ready).
     */
    link::proto::ControlMessage Ready(const cosim::Rational& start_time);

    /**
     * @brief Translates a status.
     * @param status The status.
     * @param now The current wall-clock time.
     * @return The messages to send, in order; often none.
     */
    std::vector<link::proto::ControlMessage> OnStatus(const cosim::RunStatus& status, std::chrono::steady_clock::time_point now);

    /// @return A Progress for the last status, if it has completed ticks not reported yet; sent before Finished.
    [[nodiscard]] std::optional<link::proto::ControlMessage> FinalProgress() const;

   private:
    static link::proto::ControlMessage ProgressOf(const cosim::RunStatus& status);

    std::chrono::milliseconds progress_interval_;
    std::optional<link::proto::EngineState> state_;
    std::optional<std::chrono::steady_clock::time_point> last_progress_;
    std::uint64_t reported_ticks_ = 0;
    std::optional<cosim::RunStatus> last_status_;
};

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_STATUS_FORWARDER_H_
