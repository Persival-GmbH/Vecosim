// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/clock.h"

#include <thread>

namespace vecosim::cosim {

Clock::TimePoint SteadyClock::Now() const { return std::chrono::steady_clock::now(); }

void SteadyClock::SleepUntil(const TimePoint time) { std::this_thread::sleep_until(time); }

}  // namespace vecosim::cosim
