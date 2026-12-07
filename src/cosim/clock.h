// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_CLOCK_H_
#define VECOSIM_COSIM_CLOCK_H_

#include <chrono>

namespace vecosim::cosim {

/**
 * @brief Wall-clock time for pacing, injectable so tests run with a fake clock and without real sleeps.
 */
class Clock {
   public:
    /// A point in wall-clock time.
    using TimePoint = std::chrono::steady_clock::time_point;

    Clock() = default;
    virtual ~Clock() = default;
    Clock(const Clock&) = delete;
    Clock(Clock&&) = delete;
    Clock& operator=(const Clock&) = delete;
    Clock& operator=(Clock&&) = delete;

    /// @return The current time.
    [[nodiscard]] virtual TimePoint Now() const = 0;

    /**
     * @brief Blocks the calling thread until the given time (or returns at once if it has passed).
     * @param time The time to wake up at.
     */
    virtual void SleepUntil(TimePoint time) = 0;
};

/// The real clock: std::chrono::steady_clock and std::this_thread::sleep_until.
class SteadyClock final : public Clock {
   public:
    /// @return The current time of std::chrono::steady_clock.
    [[nodiscard]] TimePoint Now() const override;

    /// @param time Time to wake up at.
    void SleepUntil(TimePoint time) override;
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_CLOCK_H_
