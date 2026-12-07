// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/pacer.h"

#include <algorithm>

namespace vecosim::cosim {

bool Pacer::WaitUntil(const Rational& time, const std::atomic<bool>& stop_requested) {
    return WaitUntil(time, [&stop_requested] { return stop_requested.load(); });
}

bool Pacer::WaitUntil(const Rational& time, const std::function<bool()>& interrupt) {
    if (mode_ == PacingMode::kUnlimited) {
        return !interrupt();
    }
    Clock::TimePoint now = clock_->Now();
    if (!reference_) {
        reference_ = Reference {now, time};
        return !interrupt();
    }
    const Clock::TimePoint target = reference_->wall + std::chrono::nanoseconds((time - reference_->time).ToNanoseconds());
    if (now > target) {
        // Slower than real time: continue from here instead of catching up.
        reference_ = Reference {now, time};
        return !interrupt();
    }
    while (now < target) {
        if (interrupt()) {
            return false;
        }
        clock_->SleepUntil(std::min<Clock::TimePoint>(target, now + kMaxSleepSlice));
        now = clock_->Now();
    }
    return !interrupt();
}

void Pacer::SetMode(const PacingMode mode) {
    if (mode != mode_) {
        mode_ = mode;
        reference_.reset();
    }
}

}  // namespace vecosim::cosim
