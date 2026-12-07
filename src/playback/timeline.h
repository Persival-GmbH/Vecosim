// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLAYBACK_TIMELINE_H_
#define VECOSIM_PLAYBACK_TIMELINE_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vecosim::playback {

/// Frame interval used when a trace has no usable timestamps, in nanoseconds.
constexpr std::int64_t kFallbackFrameInterval = 100'000'000;

/**
 * @brief Maps the frames of a trace to times relative to its first frame.
 *
 * Built from the OSI timestamps of all frames. If the timestamps are missing or not strictly increasing, the
 * timeline falls back to a fixed interval of kFallbackFrameInterval per frame.
 */
class Timeline {
   public:
    /**
     * @brief Creates a timeline from the timestamps of all frames.
     * @param timestamps Timestamp of each frame in nanoseconds; no value for a frame without timestamp.
     * @return The timeline.
     */
    static Timeline FromTimestamps(const std::vector<std::optional<std::int64_t>>& timestamps);

    /// @return Number of frames.
    [[nodiscard]] std::size_t FrameCount() const;

    /**
     * @param frame Frame index; must be below FrameCount().
     * @return Time of the frame relative to the first frame, in nanoseconds.
     */
    [[nodiscard]] std::int64_t TimeOf(std::size_t frame) const;

    /// @return Time of the last frame relative to the first frame, in nanoseconds; 0 for an empty timeline.
    [[nodiscard]] std::int64_t Duration() const;

    /**
     * @param time Time relative to the first frame, in nanoseconds.
     * @return The last frame at or before the time; 0 for times before the first frame.
     */
    [[nodiscard]] std::size_t FrameAtOrBefore(std::int64_t time) const;

    /// @return True if the trace timestamps were unusable and the fixed fallback interval is used.
    [[nodiscard]] bool UsesFallbackInterval() const;

   private:
    Timeline(std::vector<std::int64_t> times, bool uses_fallback_interval);

    std::vector<std::int64_t> times_;
    bool uses_fallback_interval_ = false;
};

}  // namespace vecosim::playback

#endif  // VECOSIM_PLAYBACK_TIMELINE_H_
