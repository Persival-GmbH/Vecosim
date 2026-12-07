// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/false_color.h"

#include <array>
#include <cstddef>
#include <cstdint>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-6F;

TEST(FalseColorTest, EachModeSwitchesOnItsColoring) {
    const auto none = SwitchesOf(FalseColorMode::kOff);
    EXPECT_FALSE(none.primitive_id || none.geometry_id || none.material_id || none.open_material_existence || none.open_material_id);

    EXPECT_TRUE(SwitchesOf(FalseColorMode::kPrimitiveId).primitive_id);
    EXPECT_TRUE(SwitchesOf(FalseColorMode::kGeometryId).geometry_id);
    EXPECT_TRUE(SwitchesOf(FalseColorMode::kMaterialId).material_id);
    EXPECT_TRUE(SwitchesOf(FalseColorMode::kOpenMaterialExistence).open_material_existence);
    const auto open_material_id = SwitchesOf(FalseColorMode::kOpenMaterialId);
    EXPECT_TRUE(open_material_id.open_material_id);
    EXPECT_FALSE(open_material_id.primitive_id || open_material_id.geometry_id || open_material_id.material_id || open_material_id.open_material_existence);
}

TEST(FalseColorTest, IdOffsetIsAPortableHashBelowOneThousand) {
    // 32-bit FNV-1a modulo 1000.
    EXPECT_EQ(FalseColorIdOffset(""), 261);
    EXPECT_EQ(FalseColorIdOffset("a"), 220);
    EXPECT_EQ(FalseColorIdOffset("/models/car.xoma"), 34);
    for (const char* key : {"x", "/a/b/c.xoma", "environment.xoma"}) {
        EXPECT_GE(FalseColorIdOffset(key), 0);
        EXPECT_LT(FalseColorIdOffset(key), 1000);
    }
}

TEST(FalseColorTest, IdsStartAtOnePlusTheOffset) {
    EXPECT_EQ(GeometryId(0, 0), 1);
    EXPECT_EQ(GeometryId(4, 100), 105);
    EXPECT_EQ(MaterialId(-1, 100), 100) << "primitives without material";
    EXPECT_EQ(MaterialId(2, 100), 103);
}

TEST(FalseColorTest, MaterialsWithoutEntryAreMissing) {
    ModelFalseColors colors;
    colors.materials.push_back({1, glm::vec3(0.2F, 0.3F, 0.4F)});

    EXPECT_EQ(colors.For(0).open_material_existence, 1);
    EXPECT_EQ(colors.For(0).open_material_id_color, glm::vec3(0.2F, 0.3F, 0.4F));
    for (const int material : {-1, 1, 7}) {
        EXPECT_EQ(colors.For(material).open_material_existence, 0);
        EXPECT_EQ(colors.For(material).open_material_id_color, glm::vec3(1.0F, 0.0F, 0.0F));
    }
}

TEST(FalseColorTest, CheckerHasFourQuarters) {
    static constexpr int kSize = kOpenMaterialTileTextureSize;  // static: MSVC does not capture constexpr locals implicitly
    const auto image = TwoColorCheckerImage(kSize, kSize, glm::vec3(0.0F), glm::vec3(1.0F, 165.0F / 255.0F, 0.0F));

    static constexpr std::size_t kChannels = 3;
    ASSERT_EQ(image.size(), static_cast<std::size_t>(kSize) * kSize * kChannels);
    const auto pixel = [&image](const int x, const int y) {
        const std::size_t index = (static_cast<std::size_t>(y) * kSize + static_cast<std::size_t>(x)) * kChannels;
        return std::array<std::uint8_t, 3> {image[index], image[index + 1], image[index + 2]};
    };
    const std::array<std::uint8_t, 3> black {0, 0, 0};
    const std::array<std::uint8_t, 3> orange {255, 165, 0};
    EXPECT_EQ(pixel(0, 0), black);
    EXPECT_EQ(pixel(kSize - 1, kSize - 1), black);
    EXPECT_EQ(pixel(kSize - 1, 0), orange);
    EXPECT_EQ(pixel(0, kSize - 1), orange);
    EXPECT_EQ(pixel(kSize / 2 - 1, kSize / 2 - 1), black);
    EXPECT_EQ(pixel(kSize / 2, kSize / 2 - 1), orange);
}

TEST(FalseColorTest, EmptyCheckerForNoPixels) { EXPECT_TRUE(TwoColorCheckerImage(0, 4, glm::vec3(0.0F), glm::vec3(1.0F)).empty()); }

TEST(FalseColorTest, TileViewsLookAlongTheAxesAtTheOrigin) {
    for (const auto axis : {TileAxis::kPositiveX, TileAxis::kPositiveY, TileAxis::kPositiveZ}) {
        const glm::mat4 view = TileViewMatrix(axis);
        const glm::vec4 origin = view * glm::vec4(0.0F, 0.0F, 0.0F, 1.0F);
        // The origin lies one unit in front of the camera, which looks along -z in view space.
        EXPECT_NEAR(origin.x, 0.0F, kTolerance);
        EXPECT_NEAR(origin.y, 0.0F, kTolerance);
        EXPECT_NEAR(origin.z, -1.0F, kTolerance);
    }
    // Surfaces facing x are mapped with y and z as tile coordinates.
    const glm::vec4 on_x_face = TileViewMatrix(TileAxis::kPositiveX) * glm::vec4(0.0F, 1.0F, 0.0F, 1.0F);
    EXPECT_NEAR(on_x_face.y, 1.0F, kTolerance);
    const glm::vec4 on_y_face = TileViewMatrix(TileAxis::kPositiveY) * glm::vec4(0.0F, 0.0F, 1.0F, 1.0F);
    EXPECT_NEAR(on_y_face.y, 1.0F, kTolerance);
}

}  // namespace
}  // namespace vecosim::render
