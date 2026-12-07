// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/run_control.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace vecosim::cosim {

namespace {

// The real-time factor is averaged over about this wall-clock time.
constexpr std::chrono::seconds kRealTimeFactorWindow {1};

// Shortest wall-clock distance between two samples of the real-time factor, so fast unpaced runs keep few samples.
constexpr std::chrono::milliseconds kSampleInterval {20};

// Longest wait while paused before the stop flags are checked again; a stop through Stop() wakes the wait at once.
constexpr std::chrono::milliseconds kPausePollInterval {50};

bool SamePort(const PortIndex& lhs, const PortIndex& rhs) { return lhs.node == rhs.node && lhs.port == rhs.port; }

}  // namespace

RunControl::RunControl(const PacingMode pacing, const bool start_paused) : pacing_(pacing), requested_(start_paused ? RunCommandState::kPaused : RunCommandState::kRunning) {}

RunControl::RunControl(const PacingMode pacing, const std::atomic<bool>& stop_flag) : RunControl(pacing, false) { external_stop_ = &stop_flag; }

void RunControl::Resume() { Request(RunCommandState::kRunning); }

void RunControl::Pause() { Request(RunCommandState::kPaused); }

void RunControl::Stop() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
        requested_ = RunCommandState::kStopping;
        step_target_.reset();
    }
    changed_.notify_all();
}

void RunControl::StepUntil(const std::optional<PortIndex> target) {
    {
        const std::lock_guard lock(mutex_);
        if (requested_ == RunCommandState::kStopping) {
            return;
        }
        requested_ = RunCommandState::kStepping;
        step_target_ = target;
    }
    changed_.notify_all();
}

void RunControl::SetPacing(const PacingMode pacing) { pacing_ = pacing; }

void RunControl::SetObserver(Observer observer) {
    const std::lock_guard lock(mutex_);
    observer_ = observer ? std::make_shared<Observer>(std::move(observer)) : nullptr;
}

RunStatus RunControl::Status() const {
    const std::lock_guard lock(mutex_);
    return status_;
}

PacingMode RunControl::Pacing() const { return pacing_.load(); }

bool RunControl::StopRequested() const { return stop_.load() || (external_stop_ != nullptr && external_stop_->load()); }

TickPermission RunControl::WaitBeforeTick(const Rational& time) {
    std::unique_lock lock(mutex_);
    if (status_.ticks == 0) {
        status_.time = time;
    }
    bool resumed = false;
    if (requested_ == RunCommandState::kPaused && !StopRequested()) {
        status_.state = RunCommandState::kPaused;
        status_.real_time_factor = 0.0;
        samples_.clear();
        Notify(lock);
        while (requested_ == RunCommandState::kPaused && !StopRequested()) {
            changed_.wait_for(lock, kPausePollInterval);
        }
        resumed = true;
    }
    const PacingMode pacing = pacing_.load();
    if (StopRequested()) {
        if (status_.state != RunCommandState::kStopping) {
            status_.state = RunCommandState::kStopping;
            Notify(lock);
        }
        return TickPermission {false, resumed, pacing};
    }
    if (status_.state != requested_) {
        status_.state = requested_;
        Notify(lock);
    }
    return TickPermission {true, resumed, pacing};
}

bool RunControl::InterruptsWait(const TickPermission& permission) const {
    if (StopRequested() || pacing_.load() != permission.pacing) {
        return true;
    }
    const std::lock_guard lock(mutex_);
    return requested_ == RunCommandState::kPaused;
}

void RunControl::AfterTick(const Rational& time, const Clock::TimePoint wall, const std::vector<PortIndex>& delivered) {
    std::unique_lock lock(mutex_);
    status_.time = time;
    status_.ticks += 1;
    if (samples_.empty() || wall - samples_.back().wall >= kSampleInterval) {
        samples_.push_back(Sample {wall, time});
    }
    while (samples_.size() > 2 && samples_[1].wall <= wall - kRealTimeFactorWindow) {
        samples_.pop_front();
    }
    status_.real_time_factor = RealTimeFactor();
    if (requested_ == RunCommandState::kStepping) {
        const bool reached = !step_target_ || std::any_of(delivered.begin(), delivered.end(), [this](const PortIndex& port) { return SamePort(port, *step_target_); });
        if (reached) {
            requested_ = RunCommandState::kPaused;
            step_target_.reset();
        }
    }
    Notify(lock);
}

void RunControl::Notify(std::unique_lock<std::mutex>& lock) {
    if (!observer_) {
        return;
    }
    // Called without the lock, so the observer may send commands. The same callable on every call, so it may keep state.
    const std::shared_ptr<Observer> observer = observer_;
    const RunStatus status = status_;
    lock.unlock();
    (*observer)(status);
    lock.lock();
}

void RunControl::Request(const RunCommandState state) {
    {
        const std::lock_guard lock(mutex_);
        if (requested_ == RunCommandState::kStopping) {
            return;
        }
        requested_ = state;
        step_target_.reset();
    }
    changed_.notify_all();
}

double RunControl::RealTimeFactor() const {
    if (samples_.size() < 2) {
        return 0.0;
    }
    const auto wall = std::chrono::duration_cast<std::chrono::nanoseconds>(samples_.back().wall - samples_.front().wall).count();
    if (wall <= 0) {
        return 0.0;
    }
    return static_cast<double>((samples_.back().time - samples_.front().time).ToNanoseconds()) / static_cast<double>(wall);
}

}  // namespace vecosim::cosim
