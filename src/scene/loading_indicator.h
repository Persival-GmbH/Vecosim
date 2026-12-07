// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_LOADING_INDICATOR_H_
#define VECOSIM_SCENE_LOADING_INDICATOR_H_

#include <chrono>
#include <cstdint>
#include <optional>

namespace vecosim::scene {

/// What the 3D view is waiting for; decides the text of the loading indicator.
enum class LoadPhase : std::uint8_t {
    kNone,       ///< Nothing loads.
    kTraceFile,  ///< The trace file is opened, or a requested frame is still read from it.
    kScene,      ///< Models, textures or the sky of the shown frame are still loading.
};

/**
 * @brief Combines the loading states into the phase shown; reading the trace file comes first, since the scene can only
 * be drawn completely once its frame has arrived.
 * @param trace_file_loading True while the trace file is opened or a requested frame is read.
 * @param scene_loading True if the last drawn frame was not complete.
 * @return The phase.
 */
[[nodiscard]] LoadPhase LoadPhaseOf(bool trace_file_loading, bool scene_loading);

/**
 * @brief Decides when the 3D view shows that something is still loading, and what.
 *
 * The indicator appears only if loading lasts longer than a short delay, so quick loads do not flicker, and stays
 * visible over all frames of one load until nothing loads anymore. A change from one phase to another (e.g. from
 * reading the trace file to drawing the scene) continues the load and only changes the text. Once shown, the indicator
 * lingers briefly after loading has ended, so short pauses between loads (e.g. between slowly read frames during
 * playback) do not make it blink. When loading starts again later, it can appear again after the delay.
 */
class LoadingIndicator {
   public:
    /// Default delay before the indicator appears.
    static constexpr std::chrono::milliseconds kDefaultDelay {250};
    /// Default time a shown indicator stays after loading has ended.
    static constexpr std::chrono::milliseconds kDefaultLinger {150};

    /**
     * @brief Creates a hidden indicator.
     * @param delay How long loading must last before the indicator appears.
     * @param linger How long a shown indicator stays after loading has ended.
     */
    explicit LoadingIndicator(std::chrono::milliseconds delay = kDefaultDelay, std::chrono::milliseconds linger = kDefaultLinger);

    /**
     * @brief Updates the indicator with a drawn frame.
     * @param phase What is still loading at the time of the frame.
     * @param now Time of the frame.
     * @return True if the indicator is shown.
     */
    bool Update(LoadPhase phase, std::chrono::steady_clock::time_point now);

    /// @return True if the indicator is shown.
    [[nodiscard]] bool IsVisible() const;

    /// @return True if the indicator is shown only because it lingers after loading has ended; draw again soon to hide it.
    [[nodiscard]] bool IsLingering() const;

    /// @return The phase whose text is shown: the last phase other than LoadPhase::kNone while the indicator lingers.
    [[nodiscard]] LoadPhase Phase() const;

    /// @return Start of the current load, or no value while nothing loads.
    [[nodiscard]] std::optional<std::chrono::steady_clock::time_point> LoadingSince() const;

   private:
    void Reset();

    std::chrono::milliseconds delay_;
    std::chrono::milliseconds linger_;
    std::optional<std::chrono::steady_clock::time_point> loading_since_;
    std::optional<std::chrono::steady_clock::time_point> idle_since_;  ///< End of the last load while the indicator lingers.
    LoadPhase phase_ = LoadPhase::kNone;
    bool visible_ = false;
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_LOADING_INDICATOR_H_
