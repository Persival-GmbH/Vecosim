// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLAYBACK_PLAYBACK_CONTROLLER_H_
#define VECOSIM_PLAYBACK_PLAYBACK_CONTROLLER_H_

#include <chrono>
#include <cstddef>
#include <cstdint>

#include "playback/timeline.h"

namespace vecosim::playback {

/**
 * @brief Playback state of a trace: current frame, play/pause, stepping and seeking.
 *
 * Pure logic without timers: the owner calls Advance() with the elapsed real time while playing. Playback runs in
 * real time along the trace timestamps and stops at the last frame.
 */
class PlaybackController {
   public:
    /**
     * @brief Creates a controller positioned at the first frame, paused.
     * @param timeline Timeline of the trace.
     */
    explicit PlaybackController(Timeline timeline);

    /// @return The timeline.
    [[nodiscard]] const Timeline& GetTimeline() const;

    /// @return Index of the current frame.
    [[nodiscard]] std::size_t CurrentFrame() const;

    /// @return True while playing.
    [[nodiscard]] bool IsPlaying() const;

    /**
     * @brief Starts playback. At the last frame, playback restarts from the first frame.
     */
    void Play();

    /// @brief Pauses playback.
    void Pause();

    /**
     * @brief Steps to the next frame and pauses.
     * @return True if the current frame changed.
     */
    bool Next();

    /**
     * @brief Steps to the previous frame and pauses.
     * @return True if the current frame changed.
     */
    bool Previous();

    /**
     * @brief Jumps to a frame; playback continues if it was running.
     * @param frame Frame index; clamped to the last frame.
     * @return True if the current frame changed.
     */
    bool Seek(std::size_t frame);

    /**
     * @brief Advances the playback time while playing; pauses at the last frame.
     * @param elapsed Real time elapsed since the last call.
     * @return True if the current frame changed.
     */
    bool Advance(std::chrono::nanoseconds elapsed);

   private:
    bool SetFrame(std::size_t frame);

    Timeline timeline_;
    std::size_t current_frame_ = 0;
    std::int64_t play_time_ = 0;
    bool playing_ = false;
};

}  // namespace vecosim::playback

#endif  // VECOSIM_PLAYBACK_PLAYBACK_CONTROLLER_H_
