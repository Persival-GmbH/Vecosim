// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "playback/playback_controller.h"

#include <algorithm>
#include <utility>

namespace vecosim::playback {

PlaybackController::PlaybackController(Timeline timeline) : timeline_(std::move(timeline)) {}

const Timeline& PlaybackController::GetTimeline() const { return timeline_; }

std::size_t PlaybackController::CurrentFrame() const { return current_frame_; }

bool PlaybackController::IsPlaying() const { return playing_; }

void PlaybackController::Play() {
    if (timeline_.FrameCount() < 2) {
        return;
    }
    if (current_frame_ + 1 >= timeline_.FrameCount()) {
        SetFrame(0);
    }
    playing_ = true;
}

void PlaybackController::Pause() { playing_ = false; }

bool PlaybackController::Next() {
    playing_ = false;
    if (current_frame_ + 1 >= timeline_.FrameCount()) {
        return false;
    }
    return SetFrame(current_frame_ + 1);
}

bool PlaybackController::Previous() {
    playing_ = false;
    if (current_frame_ == 0) {
        return false;
    }
    return SetFrame(current_frame_ - 1);
}

bool PlaybackController::Seek(const std::size_t frame) {
    if (timeline_.FrameCount() == 0) {
        return false;
    }
    return SetFrame(std::min(frame, timeline_.FrameCount() - 1));
}

bool PlaybackController::Advance(const std::chrono::nanoseconds elapsed) {
    if (!playing_) {
        return false;
    }
    play_time_ = std::min(play_time_ + static_cast<std::int64_t>(elapsed.count()), timeline_.Duration());
    const std::size_t frame = timeline_.FrameAtOrBefore(play_time_);
    if (frame + 1 >= timeline_.FrameCount()) {
        playing_ = false;
    }
    if (frame == current_frame_) {
        return false;
    }
    current_frame_ = frame;
    return true;
}

bool PlaybackController::SetFrame(const std::size_t frame) {
    play_time_ = timeline_.TimeOf(frame);
    if (frame == current_frame_) {
        return false;
    }
    current_frame_ = frame;
    return true;
}

}  // namespace vecosim::playback
