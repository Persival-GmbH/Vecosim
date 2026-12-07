// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/textures/multiple_models_textures_loader.h"

#include <chrono>
#include <memory>

#include <gtest/gtest.h>

#include "textures/fake_texture_uploader.h"

namespace vecosim::render {
namespace {

using test_support::FakeTextureUploader;
using test_support::MakeTexturedModel;

/// A clock that advances by a fixed step on every reading, as if every upload took that long.
MultipleModelsTexturesLoader::Clock SteppingClock(const std::chrono::milliseconds step) {
    auto now = std::make_shared<std::chrono::steady_clock::time_point>();
    return [now, step] {
        *now += step;
        return *now;
    };
}

TEST(MultipleModelsTexturesLoaderTest, EachCallUploadsUntilTheTimeBudgetIsUsedUp) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    const auto first = std::make_shared<ModelTextures>(MakeTexturedModel(2), uploader);
    const auto second = std::make_shared<ModelTextures>(MakeTexturedModel(4), uploader);
    // Every upload takes 20 ms: within 50 ms there is time for three.
    MultipleModelsTexturesLoader loader(std::chrono::milliseconds(50), SteppingClock(std::chrono::milliseconds(20)));
    loader.Add(first);
    loader.Add(second);

    EXPECT_EQ(loader.Next(), 3);
    EXPECT_TRUE(first->IsComplete());
    EXPECT_EQ(second->PendingCount(), 3U);
    EXPECT_FALSE(loader.CheckLoadingEnd());

    EXPECT_EQ(loader.Next(), 3);
    EXPECT_EQ(loader.Next(), 0);
    EXPECT_TRUE(second->IsComplete());
    EXPECT_TRUE(loader.CheckLoadingEnd());
}

// A texture that alone takes longer than the budget (a large texture the driver compresses) is still uploaded, one per
// call, so loading always makes progress.
TEST(MultipleModelsTexturesLoaderTest, AtLeastOneTextureIsUploadedPerCall) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    const auto textures = std::make_shared<ModelTextures>(MakeTexturedModel(2), uploader);
    MultipleModelsTexturesLoader loader(std::chrono::milliseconds(50), SteppingClock(std::chrono::milliseconds(800)));
    loader.Add(textures);

    EXPECT_EQ(loader.Next(), 1);
    EXPECT_EQ(loader.Next(), 1);
    EXPECT_TRUE(loader.CheckLoadingEnd());
}

TEST(MultipleModelsTexturesLoaderTest, ModelsAreLoadedInTheOrderTheyWereAdded) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    const auto first = std::make_shared<ModelTextures>(MakeTexturedModel(2), uploader);
    const auto second = std::make_shared<ModelTextures>(MakeTexturedModel(2), uploader);
    MultipleModelsTexturesLoader loader(std::chrono::milliseconds(0));
    loader.Add(first);
    loader.Add(second);

    loader.Next();
    loader.Next();

    EXPECT_TRUE(first->IsComplete());
    EXPECT_EQ(second->PendingCount(), 2U);
}

// A model may be unloaded while its textures are still queued; the loader must neither keep it alive nor touch it.
TEST(MultipleModelsTexturesLoaderTest, DestroyedModelsAreSkipped) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    auto gone = std::make_shared<ModelTextures>(MakeTexturedModel(3), uploader);
    const auto kept = std::make_shared<ModelTextures>(MakeTexturedModel(1), uploader);
    MultipleModelsTexturesLoader loader(std::chrono::milliseconds(50), SteppingClock(std::chrono::milliseconds(1)));
    loader.Add(gone);
    loader.Add(kept);
    gone.reset();

    EXPECT_EQ(loader.Next(), 1);
    EXPECT_TRUE(kept->IsComplete());
    EXPECT_TRUE(loader.CheckLoadingEnd());
}

TEST(MultipleModelsTexturesLoaderTest, CompleteOrNullModelsAreNotQueued) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    const auto complete = std::make_shared<ModelTextures>(MakeTexturedModel(0), uploader);
    MultipleModelsTexturesLoader loader;
    loader.Add(complete);
    loader.Add(nullptr);

    EXPECT_TRUE(loader.CheckLoadingEnd());
    EXPECT_EQ(loader.PendingModels(), 0U);
}

TEST(MultipleModelsTexturesLoaderTest, ResetForgetsTheQueueButKeepsUploadedTextures) {
    const auto uploader = std::make_shared<FakeTextureUploader>();
    const auto textures = std::make_shared<ModelTextures>(MakeTexturedModel(4), uploader);
    MultipleModelsTexturesLoader loader(std::chrono::milliseconds(0));
    loader.Add(textures);
    loader.Next();

    loader.Reset();

    EXPECT_TRUE(loader.CheckLoadingEnd());
    EXPECT_EQ(loader.Next(), 0);
    EXPECT_NE(textures->TextureForImage(0), 0U);
    EXPECT_TRUE(uploader->deleted.empty());
}

TEST(MultipleModelsTexturesLoaderTest, TheBudgetIsNeverNegativeAndDefaultsTo50Milliseconds) {
    MultipleModelsTexturesLoader loader(std::chrono::milliseconds(-5));
    EXPECT_EQ(loader.UploadBudget(), std::chrono::milliseconds(0));
    loader.SetUploadBudget(std::chrono::milliseconds(20));
    EXPECT_EQ(loader.UploadBudget(), std::chrono::milliseconds(20));
    loader.SetUploadBudget(std::chrono::milliseconds(-1));
    EXPECT_EQ(loader.UploadBudget(), std::chrono::milliseconds(0));
    EXPECT_EQ(MultipleModelsTexturesLoader().UploadBudget(), std::chrono::milliseconds(50));
}

}  // namespace
}  // namespace vecosim::render
