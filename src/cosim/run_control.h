// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_RUN_CONTROL_H_
#define VECOSIM_COSIM_RUN_CONTROL_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "cosim/clock.h"
#include "cosim/execution_plan.h"
#include "cosim/rational.h"
#include "cosim/run_settings.h"

namespace vecosim::cosim {

/// What the engine thread does, or has been asked to do.
enum class RunCommandState : std::uint8_t {
    kRunning,   ///< Runs tick after tick.
    kPaused,    ///< Waits between two ticks.
    kStepping,  ///< Runs until the step target is reached, then pauses.
    kStopping,  ///< Stops at the next node call; the run ends with RunResult::kInterrupted.
};

/// Status of a run, published to the observer of a RunControl.
struct RunStatus {
    /// What the engine thread does now; kRunning while it initializes, even for a run that starts paused.
    RunCommandState state = RunCommandState::kRunning;
    Rational time;            ///< Simulation time of the last completed tick; the start time before the first.
    std::uint64_t ticks = 0;  ///< Number of completed ticks; 0 while waiting before the first one.
    /// Simulation time advanced over wall-clock time, averaged over about the last second; 0 until known, and
    /// after a pause until the run has advanced again. Sampled at most every 20 ms of wall-clock time.
    double real_time_factor = 0.0;
};

/// What Simulation may do next, returned by RunControl::WaitBeforeTick().
struct TickPermission {
    bool proceed = true;                               ///< False: a stop was requested; the run ends.
    bool resumed = false;                              ///< The engine thread was paused before this tick; the pacer starts a new reference.
    PacingMode pacing = PacingMode::kRealTimeLimited;  ///< The pacing mode for this tick.
};

/**
 * @brief Pause, resume, step, stop and pacing of a running Simulation, at run time.
 *
 * Commands come from any thread and take effect between two ticks, never inside one, so a tick is always complete
 * and every node call stays on the engine thread. Only a stop also takes effect inside a tick, before
 * the next node call, as with the stop flag of Simulation::Run(const std::atomic<bool>&).
 *
 * The engine thread (Simulation) calls WaitBeforeTick() before every tick, which blocks while paused, and AfterTick()
 * after it. The observer is called on the engine thread when the engine thread pauses or continues, and after every
 * tick; it must not call back into Simulation, but it may send commands.
 *
 * A step (StepUntil()) runs ticks until an event-driven node received a message on a given input in a tick, completes
 * that tick and pauses; without a target it runs one tick (requested during a tick: it pauses after that tick). The
 * observer sees the end of a step as a status with kStepping after the tick, then kPaused before the next one. A tick is one iteration of the master loop: the next base
 * tick on which any node steps.
 */
class RunControl {
   public:
    /// Called with the status; see the class description. Must not throw: an exception would leave Simulation::Run().
    using Observer = std::function<void(const RunStatus&)>;

    /**
     * @brief Creates a run control for commands from other threads.
     * @param pacing The initial pacing mode.
     * @param start_paused Whether the run pauses before its first tick, after all nodes are initialized.
     */
    RunControl(PacingMode pacing, bool start_paused);

    /**
     * @brief Creates a run control that only stops: when the given flag is set, as if Stop() had been called. Used by
     * Simulation::Run(const std::atomic<bool>&) for headless runs.
     * @param pacing The pacing mode.
     * @param stop_flag Set from any thread to stop; must outlive the run control.
     */
    RunControl(PacingMode pacing, const std::atomic<bool>& stop_flag);

    ~RunControl() = default;
    RunControl(const RunControl&) = delete;
    RunControl(RunControl&&) = delete;
    RunControl& operator=(const RunControl&) = delete;
    RunControl& operator=(RunControl&&) = delete;

    /// @brief Continues a paused or stepping run. Any thread; ignored once stopping.
    void Resume();

    /// @brief Pauses before the next tick. Any thread; ignored once stopping.
    void Pause();

    /// @brief Stops the run at the next node call, also while paused. Any thread.
    void Stop();

    /**
     * @brief Runs until the target input of an event-driven node received a message in a tick, then pauses after that
     * tick. Any thread; ignored once stopping.
     * @param target Node and input index of an event-driven node (e.g. the visualizer's ground-truth input); no value:
     *        exactly one tick. A target that never receives a message runs the simulation to its end.
     */
    void StepUntil(std::optional<PortIndex> target);

    /**
     * @brief Changes the pacing mode, effective before the next tick; the pacer then starts a new reference.
     * Any thread.
     * @param pacing The new mode.
     */
    void SetPacing(PacingMode pacing);

    /**
     * @brief Sets the observer. Set it before the run starts; calls from other threads are safe but may miss events.
     * @param observer Called on the engine thread; may be empty.
     */
    void SetObserver(Observer observer);

    /// @return The current status. Any thread.
    [[nodiscard]] RunStatus Status() const;

    /// @return The current pacing mode. Any thread.
    [[nodiscard]] PacingMode Pacing() const;

    /// @return Whether a stop was requested. Any thread; cheap, checked before every node call.
    [[nodiscard]] bool StopRequested() const;

    /**
     * @brief Engine thread, before every tick: blocks while paused, until resumed, stepped or stopped.
     * @param time Simulation time of the tick; reported as the status time before the first tick.
     * @return Whether and how the tick may run.
     */
    TickPermission WaitBeforeTick(const Rational& time);

    /**
     * @brief Engine thread: whether a wait of the pacer before a tick shall end early, because of a stop, a pause or a
     * pacing change since the given permission. Simulation then calls WaitBeforeTick() again.
     * @param permission The permission of the current tick.
     * @return True if the wait shall end.
     */
    [[nodiscard]] bool InterruptsWait(const TickPermission& permission) const;

    /**
     * @brief Engine thread, after every completed tick: updates the status and ends a step whose target was reached.
     * @param time Simulation time of the tick.
     * @param wall Wall-clock time at the end of the tick, for the real-time factor.
     * @param delivered Every event-driven input that received a message in the tick.
     */
    void AfterTick(const Rational& time, Clock::TimePoint wall, const std::vector<PortIndex>& delivered);

   private:
    struct Sample {
        Clock::TimePoint wall;
        Rational time;
    };

    void Notify(std::unique_lock<std::mutex>& lock);
    void Request(RunCommandState state);
    [[nodiscard]] double RealTimeFactor() const;

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::atomic<bool> stop_ {false};
    const std::atomic<bool>* external_stop_ = nullptr;
    std::atomic<PacingMode> pacing_;
    RunCommandState requested_;             // guarded by mutex_
    std::optional<PortIndex> step_target_;  // guarded by mutex_
    RunStatus status_;                      // guarded by mutex_
    std::deque<Sample> samples_;            // guarded by mutex_; for the real-time factor
    std::shared_ptr<Observer> observer_;    // guarded by mutex_
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_RUN_CONTROL_H_
