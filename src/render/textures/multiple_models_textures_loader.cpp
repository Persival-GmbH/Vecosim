// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/textures/multiple_models_textures_loader.h"

#include <algorithm>
#include <utility>

namespace vecosim::render {

MultipleModelsTexturesLoader::MultipleModelsTexturesLoader(const std::chrono::milliseconds upload_budget, Clock clock)
    : upload_budget_(std::max(upload_budget, std::chrono::milliseconds(0))), clock_(std::move(clock)) {}

void MultipleModelsTexturesLoader::Add(const std::shared_ptr<ModelTextures>& textures) {
    if (textures == nullptr || textures->IsComplete()) {
        return;
    }
    queue_.push_back(textures);
}

int MultipleModelsTexturesLoader::Next() {
    const auto start = clock_();
    int uploads = 0;
    while (!queue_.empty()) {
        const auto textures = queue_.front().lock();
        if (textures == nullptr || textures->IsComplete()) {
            queue_.pop_front();  // destroyed, or done
            continue;
        }
        uploads += textures->UploadNext(1);
        if (textures->IsComplete()) {
            queue_.pop_front();
        }
        // Checked after each upload, so at least one texture is uploaded per call even if it alone exceeds the budget.
        if (clock_() - start >= upload_budget_) {
            break;
        }
    }
    DropFinished();
    return uploads;
}

bool MultipleModelsTexturesLoader::CheckLoadingEnd() const { return PendingModels() == 0; }

std::size_t MultipleModelsTexturesLoader::PendingModels() const {
    return static_cast<std::size_t>(std::count_if(queue_.begin(), queue_.end(), [](const std::weak_ptr<ModelTextures>& entry) {
        const auto textures = entry.lock();
        return textures != nullptr && !textures->IsComplete();
    }));
}

void MultipleModelsTexturesLoader::Reset() { queue_.clear(); }

void MultipleModelsTexturesLoader::SetUploadBudget(const std::chrono::milliseconds upload_budget) { upload_budget_ = std::max(upload_budget, std::chrono::milliseconds(0)); }

void MultipleModelsTexturesLoader::DropFinished() {
    while (!queue_.empty()) {
        const auto textures = queue_.front().lock();
        if (textures != nullptr && !textures->IsComplete()) {
            break;
        }
        queue_.pop_front();
    }
}

}  // namespace vecosim::render
