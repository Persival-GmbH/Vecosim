// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_LOAD_STATE_H_
#define VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_LOAD_STATE_H_

#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
#include <vector>

#include "render/lighting/light_settings.h"

namespace vecosim::render {

/**
 * @brief Decides when the sky environment maps are loaded, which skies stay cached and which sky is shown.
 *
 * Skies are loaded lazily and in the background: nothing is read until a sky is requested, and at most one load runs
 * at a time. A load is begun (BeginLoad()), runs while frames keep being drawn, and is finished (FinishLoad()) with
 * either MarkLoaded() or MarkFailed(). A sky requested while another load runs is loaded after it.
 *
 * The last kCachedSkies loaded skies stay cached (their textures are kept), so switching back to one of them is
 * instant; loading another sky evicts the least recently shown one. While the requested sky is loading, the previously
 * shown sky is shown if it is still cached (see SkyToShow()).
 *
 * A sky that failed to load is not retried until the sky directory is set again, so that a broken installation is
 * reported once instead of on every frame.
 */
class SkyLoadState {
   public:
    /// Number of loaded skies whose textures are kept.
    static constexpr std::size_t kCachedSkies = 2;

    /**
     * @brief Sets the directory containing one directory per sky. Forgets the cached skies and all failures; a load
     * that is still running belongs to the old directory, so FinishLoad() will report its result as stale.
     * @param directory The sky root, e.g. "<installation>/assets/sky".
     */
    void SetDirectory(const std::filesystem::path& directory);

    /// @return The sky root, empty if none was set.
    [[nodiscard]] const std::filesystem::path& Directory() const { return directory_; }

    /**
     * @param requested The sky requested for this frame.
     * @return True if a load of it has to be begun: it is neither cached, nor failed, nor being loaded.
     */
    [[nodiscard]] bool NeedsLoad(SkyType requested) const;

    /**
     * @param requested The sky requested for this frame.
     * @return True if this sky is loaded (cached) and can be shown.
     */
    [[nodiscard]] bool IsLoaded(SkyType requested) const;

    /**
     * @param sky A sky.
     * @return True if the sky failed to load and is not retried.
     */
    [[nodiscard]] bool IsFailed(SkyType sky) const { return failed_.count(sky) != 0; }

    /**
     * @param requested The sky requested for this frame.
     * @return True while the requested sky is neither shown-ready nor failed, i.e. it is loading or waits for its load
     *   to begin; the caller keeps drawing frames until this turns false.
     */
    [[nodiscard]] bool IsAwaited(SkyType requested) const { return !IsLoaded(requested) && !IsFailed(requested); }

    /// @return The cached skies, the most recently shown or loaded first.
    [[nodiscard]] const std::vector<SkyType>& Loaded() const { return loaded_; }

    /// @return The sky whose load is running, if any.
    [[nodiscard]] std::optional<SkyType> Loading() const { return loading_; }

    /// @return True if a load is running; another one can only begin once it is finished.
    [[nodiscard]] bool IsLoading() const { return loading_.has_value(); }

    /**
     * @brief Records that loading a sky begins. Cached skies stay cached; the least recently shown one is only evicted
     * once the new one is loaded (MarkLoaded()).
     * @param sky The sky to load.
     */
    void BeginLoad(SkyType sky);

    /**
     * @brief Records that the running load ended (successfully or not, or canceled).
     * @return True if its result is valid for the current directory; false if SetDirectory() or CancelLoad() was
     *   called while it ran (the result is then dropped and neither MarkLoaded() nor MarkFailed() is called).
     */
    bool FinishLoad();

    /// @brief Records that the running load was abandoned (e.g. its textures can no longer be uploaded).
    void CancelLoad() {
        loading_.reset();
        loading_is_stale_ = false;
    }

    /**
     * @brief Records a successful load: the sky becomes the most recently used cached sky.
     * @param sky The loaded sky.
     * @return The sky evicted from the cache to stay within kCachedSkies, whose textures the caller releases.
     */
    std::optional<SkyType> MarkLoaded(SkyType sky);

    /**
     * @brief Records a failed load; the sky is removed from the cache and not retried until SetDirectory() is called.
     * @param sky The sky that failed.
     */
    void MarkFailed(SkyType sky);

    /**
     * @brief Records that a cached sky is shown, which makes it the most recently used one.
     * @param sky A cached sky; other skies are ignored.
     */
    void MarkShown(SkyType sky);

    /**
     * @brief The sky to show this frame.
     * @param requested The requested sky.
     * @param previously_shown The sky shown in the previous frame, if any.
     * @return The requested sky if it is cached; while it is still awaited, the previously shown sky if that is still
     *   cached; otherwise no sky (also if the requested sky failed).
     */
    [[nodiscard]] std::optional<SkyType> SkyToShow(SkyType requested, std::optional<SkyType> previously_shown) const;

    /// @brief Forgets all cached skies (e.g. after their textures were released); failures are kept.
    void ForgetLoaded() { loaded_.clear(); }

   private:
    std::filesystem::path directory_;
    std::vector<SkyType> loaded_;  ///< Cached skies, most recently used first.
    std::set<SkyType> failed_;
    std::optional<SkyType> loading_;
    bool loading_is_stale_ = false;  ///< The running load belongs to a previous directory.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_ENVIRONMENT_MAP_SKY_LOAD_STATE_H_
