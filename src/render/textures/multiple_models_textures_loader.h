// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_TEXTURES_MULTIPLE_MODELS_TEXTURES_LOADER_H_
#define VECOSIM_RENDER_TEXTURES_MULTIPLE_MODELS_TEXTURES_LOADER_H_

#include <chrono>
#include <deque>
#include <functional>
#include <memory>

#include "render/textures/model_textures.h"

namespace vecosim::render {

/**
 * @brief Uploads the textures of many models in chunks, so that loading a scene does not block the GUI thread.
 *
 * Every call of Next(), once per frame, uploads textures one by one, in the order the models were added, until its time
 * budget is used up, but at least one texture. A time budget instead of a number of textures, because the time an
 * upload takes varies by orders of magnitude: the driver may compress a texture on the calling thread, and a large
 * texture then takes up to a second, so ten of them in one frame blocked the GUI for several seconds, long enough for
 * the desktop to report the window as not responding. A single large texture still makes its frame that long. Models
 * are referenced weakly: a model destroyed before its textures are complete is simply skipped.
 */
class MultipleModelsTexturesLoader {
   public:
    /// The clock the budget is measured with; steady_clock::now() except in tests.
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    /// Default time budget of one Next() call: a few frames' worth, so that loading still progresses quickly.
    static constexpr std::chrono::milliseconds kDefaultUploadBudget {50};

    /**
     * @brief Creates an empty loader.
     * @param upload_budget Time budget of one Next() call; negative values count as 0 (one texture per call).
     * @param clock The clock the budget is measured with.
     */
    explicit MultipleModelsTexturesLoader(std::chrono::milliseconds upload_budget = kDefaultUploadBudget, Clock clock = std::chrono::steady_clock::now);

    /**
     * @brief Queues the textures of a model.
     * @param textures The textures; ignored if null or already complete.
     */
    void Add(const std::shared_ptr<ModelTextures>& textures);

    /**
     * @brief Uploads textures until the time budget is used up, at least one. Requires the OpenGL context to be current.
     * @return The number of textures uploaded.
     */
    int Next();

    /// @return True if all queued textures are processed (or their models are gone).
    [[nodiscard]] bool CheckLoadingEnd() const;

    /// @return Number of queued models whose textures are not complete yet.
    [[nodiscard]] std::size_t PendingModels() const;

    /// @brief Forgets all queued models; textures already uploaded stay with their models.
    void Reset();

    /// @return The time budget of one Next() call.
    [[nodiscard]] std::chrono::milliseconds UploadBudget() const { return upload_budget_; }

    /**
     * @brief Changes the time budget of one Next() call.
     * @param upload_budget The budget; negative values count as 0 (one texture per call).
     */
    void SetUploadBudget(std::chrono::milliseconds upload_budget);

   private:
    void DropFinished();

    std::deque<std::weak_ptr<ModelTextures>> queue_;
    std::chrono::milliseconds upload_budget_;
    Clock clock_;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_TEXTURES_MULTIPLE_MODELS_TEXTURES_LOADER_H_
