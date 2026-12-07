// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_PACER_H_
#define VECOSIM_COSIM_PACER_H_

#include <atomic>
#include <chrono>
#include <functional>
#include <optional>

#include "cosim/clock.h"
#include "cosim/rational.h"
#include "cosim/run_settings.h"

namespace vecosim::cosim {

/**
 * @brief Keeps a simulation from running faster than real time.
 *
 * The first call of WaitUntil() sets the reference: the wall-clock time `wall_ref` that belongs to the simulation time
 * `t_ref`. Each later call for simulation time t waits until `wall_ref + (t - t_ref)`. If that moment has already
 * passed, the simulation is slower than real time: the pacer does not wait and moves the reference to (now, t), so it
 * never catches up afterwards. Reset() does the same after a pause, and SetMode() after a change of the mode. In
 * Unlimited mode it never waits.
 */
class Pacer {
   public:
    /// Longest single sleep, so a stop request is noticed quickly even with long steps.
    static constexpr std::chrono::milliseconds kMaxSleepSlice {50};

    /**
     * @brief Creates a pacer.
     * @param clock The wall clock; must outlive the pacer.
     * @param mode The pacing mode.
     */
    Pacer(Clock& clock, PacingMode mode) : clock_(&clock), mode_(mode) {}

    /**
     * @brief Waits until the wall-clock time that belongs to a simulation time.
     * @param time The simulation time about to be computed; must not decrease between calls.
     * @param stop_requested Checked between sleep slices.
     * @return False if the wait ended because a stop was requested.
     */
    bool WaitUntil(const Rational& time, const std::atomic<bool>& stop_requested);

    /**
     * @brief Waits until the wall-clock time that belongs to a simulation time, or until interrupted.
     * @param time The simulation time about to be computed; must not decrease between calls.
     * @param interrupt Checked between sleep slices; true ends the wait.
     * @return False if the wait ended because of interrupt.
     */
    bool WaitUntil(const Rational& time, const std::function<bool()>& interrupt);

    /**
     * @brief Changes the mode at run time; a change forgets the reference.
     * @param mode The new mode.
     */
    void SetMode(PacingMode mode);

    /// Forgets the reference, so the next WaitUntil() starts a new one (e.g. after a pause).
    void Reset() { reference_.reset(); }

   private:
    struct Reference {
        Clock::TimePoint wall;
        Rational time;
    };

    Clock* clock_;
    PacingMode mode_;
    std::optional<Reference> reference_;
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_PACER_H_
