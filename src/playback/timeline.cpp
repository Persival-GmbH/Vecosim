// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "playback/timeline.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace vecosim::playback {

namespace {

// True if all timestamps are set, strictly increasing, and their offsets from the first one fit into 64 bits.
bool AreUsable(const std::vector<std::optional<std::int64_t>>& timestamps) {
    std::optional<std::int64_t> previous;
    const std::int64_t start = timestamps.empty() ? 0 : timestamps.front().value_or(0);
    for (const auto& timestamp : timestamps) {
        if (!timestamp.has_value()) {
            return false;
        }
        if (previous.has_value() && *timestamp <= *previous) {
            return false;
        }
        if (start < 0 && *timestamp > std::numeric_limits<std::int64_t>::max() + start) {
            return false;
        }
        previous = timestamp;
    }
    return true;
}

}  // namespace

Timeline Timeline::FromTimestamps(const std::vector<std::optional<std::int64_t>>& timestamps) {
    // Zero or one frame: a valid timeline at time 0, with or without timestamp.
    if (timestamps.size() <= 1) {
        return {std::vector<std::int64_t>(timestamps.size(), 0), false};
    }
    const bool usable = AreUsable(timestamps);
    std::vector<std::int64_t> times(timestamps.size());
    // If usable, all timestamps are set; value_or() only satisfies the type.
    const std::int64_t start = timestamps.front().value_or(0);
    for (std::size_t i = 0; i < timestamps.size(); ++i) {
        times[i] = usable ? timestamps[i].value_or(0) - start : static_cast<std::int64_t>(i) * kFallbackFrameInterval;
    }
    return {std::move(times), !usable};
}

Timeline::Timeline(std::vector<std::int64_t> times, const bool uses_fallback_interval) : times_(std::move(times)), uses_fallback_interval_(uses_fallback_interval) {}

std::size_t Timeline::FrameCount() const { return times_.size(); }

std::int64_t Timeline::TimeOf(const std::size_t frame) const { return times_.at(frame); }

std::int64_t Timeline::Duration() const { return times_.empty() ? 0 : times_.back(); }

std::size_t Timeline::FrameAtOrBefore(const std::int64_t time) const {
    const auto after = std::upper_bound(times_.cbegin(), times_.cend(), time);
    if (after == times_.cbegin()) {
        return 0;
    }
    return static_cast<std::size_t>(std::distance(times_.cbegin(), after) - 1);
}

bool Timeline::UsesFallbackInterval() const { return uses_fallback_interval_; }

}  // namespace vecosim::playback
