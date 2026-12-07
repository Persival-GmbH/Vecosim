// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_RUN_STATE_MACHINE_H_
#define VECOSIM_LINK_RUN_STATE_MACHINE_H_

#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>

#include "cosim/simulation.h"
#include "link/engine_link.pb.h"

namespace vecosim::link {

/// State of a live run as the GUI sees it.
enum class RunState : std::uint8_t {
    kNone,       ///< No system is open.
    kStarting,   ///< The engine process is starting; it has not said Hello yet.
    kLoading,    ///< The engine loads, checks and initializes the system.
    kPreparing,  ///< The first frame set is produced (one step) and drawn completely; Play waits for it.
    kReady,      ///< Initialized and paused before the first tick, or after the first frame set; Play starts the run.
    kRunning,    ///< The simulation runs (or steps).
    kPaused,     ///< Paused between two ticks.
    kStopping,   ///< A stop was requested; the engine shuts every node down.
    kFinished,   ///< The run ended and the engine said Finished (also after a runtime error, see Result()).
    kFailed,     ///< The engine could not start, or the system could not be loaded.
    kCrashed,    ///< The engine ended without saying Finished, or was killed.
};

/// @return The name of the state, e.g. "Running", for logs and tests.
std::string_view ToString(RunState state);

/// The GUI started the engine process.
struct EngineStarted {};

/// The engine process could not be started (e.g. missing executable).
struct EngineStartFailed {};

/// The engine's Hello arrived and was accepted (CheckHello()).
struct HelloReceived {};

/// The engine's Loaded arrived.
struct LoadedReceived {};

/// The engine's StateChanged arrived.
struct StateChangedReceived {
    proto::EngineState state = proto::ENGINE_STATE_UNSPECIFIED;  ///< The engine's new state.
};

/// The engine's Finished arrived.
struct FinishedReceived {
    std::optional<cosim::RunResult> result;  ///< How the run ended; no value if it never started.
};

/// The GUI asked the ready engine for the first frame set (one step to the ground-truth source's first message).
struct PreparationStarted {};

/// The GUI drew the first frame set completely, with all models, textures and the sky.
struct PreparationDone {};

/// The GUI sent Stop.
struct StopRequested {};

/// The engine did not exit within the stop timeout and is killed.
struct StopTimedOut {};

/// The engine process ended.
struct ProcessEnded {
    int exit_code = 0;     ///< Its exit code.
    bool crashed = false;  ///< Whether it ended by a signal or exception rather than by exiting.
};

/// Everything that changes the state of a live run.
using LinkEvent = std::variant<EngineStarted, EngineStartFailed, HelloReceived, LoadedReceived, StateChangedReceived, FinishedReceived, PreparationStarted, PreparationDone,
                               StopRequested, StopTimedOut, ProcessEnded>;

/// Which commands the GUI offers in a state.
struct AvailableCommands {
    bool play = false;    ///< Run or resume; from Finished, Failed and Crashed: start a new run (one engine per run).
    bool pause = false;   ///< Pause.
    bool step = false;    ///< Step to the next ground-truth frame.
    bool stop = false;    ///< Stop the run (or the starting engine).
    bool pacing = false;  ///< Change the pacing.

    /// @return True if both offer the same commands.
    friend bool operator==(const AvailableCommands& lhs, const AvailableCommands& rhs) {
        return lhs.play == rhs.play && lhs.pause == rhs.pause && lhs.step == rhs.step && lhs.stop == rhs.stop && lhs.pacing == rhs.pacing;
    }
};

/**
 * @brief The GUI's view of one engine run: pure logic, no I/O.
 *
 * ```
 * None/Finished/Failed/Crashed --EngineStarted--> Starting --Hello--> Loading --Ready--> Ready --Running--> Running <--> Paused
 * Starting --EngineStartFailed--> Failed;   Starting/Loading --Finished--> Failed (the system could not be loaded)
 * Ready/Running/Paused --Finished--> Finished;   Loading/Ready/Running/Paused --StopRequested/Stopping--> Stopping
 * Stopping --Finished--> Finished;   Stopping --StopTimedOut--> Crashed;   any running state --ProcessEnded--> Crashed
 * ```
 *
 * An event that does not fit the state (e.g. a Hello while running, or a second Finished) is rejected and changes
 * nothing; for the engine's messages, that is a protocol error the caller reports. While stopping, the engine's
 * remaining Hello, Loaded and state changes are accepted but ignored, because they were sent before it received Stop.
 * After Finished, the end of the process is expected and changes nothing, whatever its exit code.
 *
 * The engine exits right after sending Finished, and the GUI learns of both through different channels. The caller
 * must therefore read every pending control message before it applies ProcessEnded; otherwise a clean end would look
 * like a crash.
 */
class RunStateMachine {
   public:
    /**
     * @brief Applies an event.
     * @param event The event.
     * @return False if the event does not fit the current state; the state is then unchanged.
     */
    bool OnEvent(const LinkEvent& event);

    /// @return The current state.
    [[nodiscard]] RunState State() const { return state_; }

    /// @return How the last run ended, as the engine said in Finished; no value before that or after a crash.
    [[nodiscard]] std::optional<cosim::RunResult> Result() const { return result_; }

    /// @return The commands the GUI offers now.
    [[nodiscard]] AvailableCommands Commands() const;

   private:
    std::optional<RunState> Next(const LinkEvent& event) const;
    std::optional<RunState> OnEngineState(proto::EngineState state) const;

    RunState state_ = RunState::kNone;
    bool engine_paused_ = false;    // while preparing: the engine paused after the first step
    bool frame_set_drawn_ = false;  // while preparing: the first frame set was drawn completely
    bool finished_ = false;         // the engine said Finished in this run
    std::optional<cosim::RunResult> result_;
};

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_RUN_STATE_MACHINE_H_
