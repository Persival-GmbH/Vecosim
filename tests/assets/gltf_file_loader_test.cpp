// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/gltf_file_loader.h"

#include <filesystem>
#include <vector>

#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "assets/gltf_bounds.h"
#include "support/temp_directory.h"

namespace vecosim::assets {
namespace {

class GltfFileLoaderTest : public ::testing::Test {
   protected:
    test::TempDirectory directory_;
};

TEST_F(GltfFileLoaderTest, LoadsGltfWithEmbeddedBuffer) {
    const auto result = LoadGltfFile(test::WriteTriangleGltf(directory_.Path() / "triangle.gltf"));

    ASSERT_TRUE(result.model.has_value()) << result.error;
    EXPECT_TRUE(result.error.empty());
    ASSERT_EQ(result.model->meshes.size(), 1U);
    const auto bounds = ComputeSceneBounds(*result.model);
    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->max, glm::vec3(1.0F, 2.0F, 0.0F));
}

TEST_F(GltfFileLoaderTest, LoadsGlb) {
    const auto result = LoadGltfFile(test::WriteTriangleGlb(directory_.Path() / "triangle.glb"));

    ASSERT_TRUE(result.model.has_value()) << result.error;
    ASSERT_EQ(result.model->buffers.size(), 1U);
    EXPECT_EQ(result.model->buffers[0].data.size(), 36U);
}

TEST_F(GltfFileLoaderTest, ExtensionIsCaseInsensitive) {
    const auto result = LoadGltfFile(test::WriteTriangleGlb(directory_.Path() / "triangle.GLB"));

    EXPECT_TRUE(result.model.has_value()) << result.error;
}

TEST_F(GltfFileLoaderTest, CompressesDecodedImagesAndReleasesThePixels) {
    const auto result = LoadGltfFile(test::WriteTriangleGltf(directory_.Path() / "textured.gltf", true));

    ASSERT_TRUE(result.model.has_value()) << result.error;
    ASSERT_EQ(result.model->images.size(), 1U);
    const auto& image = result.model->images[0];
    EXPECT_EQ(image.width, 1);
    EXPECT_EQ(image.height, 1);
    EXPECT_EQ(image.component, 4);
    EXPECT_EQ(image.bits, 8);
    EXPECT_TRUE(image.image.empty());
    ASSERT_EQ(result.compressed_images.size(), 1U);
    ASSERT_TRUE(result.compressed_images[0].has_value());
    const auto& compressed = *result.compressed_images[0];
    EXPECT_EQ(compressed.format, texture::BlockFormat::kBc1);  // one opaque red pixel
    ASSERT_EQ(compressed.levels.size(), 1U);
    EXPECT_EQ(compressed.levels[0].width, 1);
    EXPECT_TRUE(texture::IsValid(compressed));
}

TEST_F(GltfFileLoaderTest, CompressesManyImages) {
    auto gltf = test::TriangleGltfJson(true, true);
    constexpr int kImageCount = 40;  // more than there are cores on most machines, so threads take several images
    for (int i = 1; i < kImageCount; ++i) {
        gltf["images"].push_back(gltf["images"][0]);
    }

    const auto result = LoadGltfFile(test::WriteTextFile(directory_.Path() / "many.gltf", gltf.dump()));

    ASSERT_TRUE(result.model.has_value()) << result.error;
    ASSERT_EQ(result.compressed_images.size(), static_cast<std::size_t>(kImageCount));
    for (const auto& compressed : result.compressed_images) {
        EXPECT_TRUE(compressed.has_value());
    }
}

TEST_F(GltfFileLoaderTest, UndecodableImageFails) {
    auto gltf = test::TriangleGltfJson(true, true);
    gltf["images"].push_back({{"uri", "data:image/png;base64,bm90IGFuIGltYWdl"}});  // "not an image"

    const auto result = LoadGltfFile(test::WriteTextFile(directory_.Path() / "broken_image.gltf", gltf.dump()));

    EXPECT_FALSE(result.model.has_value());
    EXPECT_NE(result.error.find("image[1]"), std::string::npos) << result.error;
    EXPECT_TRUE(result.compressed_images.empty());
}

TEST_F(GltfFileLoaderTest, MissingExternalImageIsOnlyAWarning) {
    auto gltf = test::TriangleGltfJson(true, false);
    gltf["images"] = {{{"uri", "missing.png"}}};

    const auto result = LoadGltfFile(test::WriteTextFile(directory_.Path() / "missing_image.gltf", gltf.dump()));

    ASSERT_TRUE(result.model.has_value()) << result.error;
    EXPECT_FALSE(result.warning.empty());
    ASSERT_EQ(result.compressed_images.size(), 1U);
    EXPECT_FALSE(result.compressed_images[0].has_value());
    EXPECT_TRUE(result.model->images[0].image.empty());
}

TEST_F(GltfFileLoaderTest, LoadsExternalBufferRelativeToTheFile) {
    const auto bytes = test::TrianglePositionBytes();
    test::WriteTextFile(directory_.Path() / "models" / "triangle.bin", std::string(bytes.begin(), bytes.end()));
    auto gltf = test::TriangleGltfJson(false, false);
    gltf["buffers"][0]["uri"] = "triangle.bin";
    const auto path = test::WriteTextFile(directory_.Path() / "models" / "triangle.gltf", gltf.dump());

    const auto result = LoadGltfFile(path);

    ASSERT_TRUE(result.model.has_value()) << result.error;
    EXPECT_EQ(result.model->buffers[0].data.size(), bytes.size());
}

TEST_F(GltfFileLoaderTest, MissingFileFails) {
    const auto result = LoadGltfFile(directory_.Path() / "missing.gltf");

    EXPECT_FALSE(result.model.has_value());
    EXPECT_FALSE(result.error.empty());
}

TEST_F(GltfFileLoaderTest, InvalidFileFails) {
    const auto result = LoadGltfFile(test::WriteTextFile(directory_.Path() / "broken.gltf", "{ this is not json"));

    EXPECT_FALSE(result.model.has_value());
    EXPECT_FALSE(result.error.empty());
}

TEST_F(GltfFileLoaderTest, MissingExternalBufferFails) {
    auto gltf = test::TriangleGltfJson(false, false);
    gltf["buffers"][0]["uri"] = "missing.bin";

    const auto result = LoadGltfFile(test::WriteTextFile(directory_.Path() / "triangle.gltf", gltf.dump()));

    EXPECT_FALSE(result.model.has_value());
    EXPECT_FALSE(result.error.empty());
}

TEST_F(GltfFileLoaderTest, UnsupportedExtensionFails) {
    const auto result = LoadGltfFile(test::WriteTriangleGltf(directory_.Path() / "triangle.obj"));

    EXPECT_FALSE(result.model.has_value());
    EXPECT_NE(result.error.find(".obj"), std::string::npos);
}

TEST(GltfExternalFilesTest, ListsExternalBuffersAndImagesOnceRelativeToTheFile) {
    tinygltf::Model model;
    model.buffers.resize(3);
    model.buffers[0].uri = "road%20data.bin";
    model.buffers[1].uri = "data:application/octet-stream;base64,AAAA";
    model.buffers[2].uri = "./road%20data.bin";  // the same file again
    model.images.resize(3);
    model.images[0].uri = "textures/asphalt.png";
    model.images[1].uri = "";  // stored in a buffer view
    model.images[2].uri = "../shared/grass.jpg";

    const auto files = GltfExternalFiles(model, std::filesystem::path("/models/road/road.gltf"));

    const std::vector<std::filesystem::path> expected {std::filesystem::path("/models/road/road data.bin"), std::filesystem::path("/models/road/textures/asphalt.png"),
                                                       std::filesystem::path("/models/shared/grass.jpg")};
    EXPECT_EQ(files, expected);
}

TEST(GltfExternalFilesTest, GlbWithEmbeddedDataHasNoExternalFiles) {
    const test::TempDirectory directory;
    const auto result = LoadGltfFile(test::WriteTriangleGlb(directory.Path() / "car.glb"));
    ASSERT_TRUE(result.model.has_value()) << result.error;

    EXPECT_TRUE(GltfExternalFiles(*result.model, directory.Path() / "car.glb").empty());
}

}  // namespace
}  // namespace vecosim::assets
