// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/loading_indicator.h"

namespace vecosim::scene {

LoadPhase LoadPhaseOf(const bool trace_file_loading, const bool scene_loading) {
    if (trace_file_loading) {
        return LoadPhase::kTraceFile;
    }
    return scene_loading ? LoadPhase::kScene : LoadPhase::kNone;
}

LoadingIndicator::LoadingIndicator(const std::chrono::milliseconds delay, const std::chrono::milliseconds linger) : delay_(delay), linger_(linger) {}

bool LoadingIndicator::Update(const LoadPhase phase, const std::chrono::steady_clock::time_point now) {
    if (phase == LoadPhase::kNone) {
        // A shown indicator keeps its text while it lingers; one that was not shown yet disappears at once.
        if (!visible_) {
            Reset();
            return visible_;
        }
        if (!idle_since_) {
            idle_since_ = now;
        }
        if (now - *idle_since_ >= linger_) {
            Reset();
        }
        return visible_;
    }
    idle_since_.reset();
    phase_ = phase;
    if (!loading_since_) {
        loading_since_ = now;
    }
    visible_ = now - *loading_since_ >= delay_;
    return visible_;
}

void LoadingIndicator::Reset() {
    loading_since_.reset();
    idle_since_.reset();
    phase_ = LoadPhase::kNone;
    visible_ = false;
}

bool LoadingIndicator::IsVisible() const { return visible_; }

bool LoadingIndicator::IsLingering() const { return visible_ && idle_since_.has_value(); }

LoadPhase LoadingIndicator::Phase() const { return phase_; }

std::optional<std::chrono::steady_clock::time_point> LoadingIndicator::LoadingSince() const { return loading_since_; }

}  // namespace vecosim::scene
