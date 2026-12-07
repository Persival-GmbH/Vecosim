// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/environment_map/sky_load_state.h"

#include <algorithm>
#include <iterator>

namespace vecosim::render {

void SkyLoadState::SetDirectory(const std::filesystem::path& directory) {
    directory_ = directory;
    loaded_.clear();
    failed_.clear();
    loading_is_stale_ = loading_.has_value();
}

bool SkyLoadState::NeedsLoad(const SkyType requested) const { return !IsLoaded(requested) && !IsFailed(requested) && loading_ != requested; }

bool SkyLoadState::IsLoaded(const SkyType requested) const { return std::find(loaded_.begin(), loaded_.end(), requested) != loaded_.end(); }

void SkyLoadState::BeginLoad(const SkyType sky) {
    loading_ = sky;
    loading_is_stale_ = false;
}

bool SkyLoadState::FinishLoad() {
    const bool valid = loading_.has_value() && !loading_is_stale_;
    loading_.reset();
    loading_is_stale_ = false;
    return valid;
}

std::optional<SkyType> SkyLoadState::MarkLoaded(const SkyType sky) {
    failed_.erase(sky);
    loaded_.erase(std::remove(loaded_.begin(), loaded_.end(), sky), loaded_.end());
    loaded_.insert(loaded_.begin(), sky);
    if (loaded_.size() <= kCachedSkies) {
        return std::nullopt;
    }
    const SkyType evicted = loaded_.back();
    loaded_.pop_back();
    return evicted;
}

void SkyLoadState::MarkFailed(const SkyType sky) {
    failed_.insert(sky);
    loaded_.erase(std::remove(loaded_.begin(), loaded_.end(), sky), loaded_.end());
}

void SkyLoadState::MarkShown(const SkyType sky) {
    const auto it = std::find(loaded_.begin(), loaded_.end(), sky);
    if (it != loaded_.end()) {
        std::rotate(loaded_.begin(), it, std::next(it));
    }
}

std::optional<SkyType> SkyLoadState::SkyToShow(const SkyType requested, const std::optional<SkyType> previously_shown) const {
    if (IsLoaded(requested)) {
        return requested;
    }
    if (!IsFailed(requested) && previously_shown && IsLoaded(*previously_shown)) {
        return previously_shown;
    }
    return std::nullopt;
}

}  // namespace vecosim::render
