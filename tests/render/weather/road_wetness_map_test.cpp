// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/weather/road_wetness_map.h"

#include <cmath>

#include <gtest/gtest.h>

namespace vecosim::render {

namespace {

/// Where the forward shader samples a world position, as in utils/road_wetness.glsl.
glm::vec2 ShaderUv(const RoadWetnessMapLevel& level, const glm::vec2& position) {
    const glm::vec4 parameters = level.ShaderParameters();
    return ((position - glm::vec2(parameters.x, parameters.y)) * parameters.z) + glm::vec2(0.5F);
}

/// Where the projection of the level draws a world position, in texture coordinates.
glm::vec2 DrawnUv(const RoadWetnessMapLevel& level, const glm::vec2& position) {
    const glm::vec4 clip = level.Projection() * glm::vec4(position, 0.0F, 1.0F);
    return (glm::vec2(clip.x, clip.y) / clip.w * 0.5F) + glm::vec2(0.5F);
}

}  // namespace

TEST(RoadWetnessMapLevelTest, IsCenteredOnTheFocusSnappedToWholeTexels) {
    const RoadWetnessMapLevel level = PlaceRoadWetnessMapLevel(glm::vec2(10.03F, -5.07F), 64.0F, 1024);
    const float texel = 128.0F / 1024.0F;
    EXPECT_NEAR(level.center.x, 10.0F, texel);
    EXPECT_NEAR(level.center.y, -5.0F, texel);
    EXPECT_NEAR(std::remainder(level.center.x, texel), 0.0F, 1e-4F);
    EXPECT_NEAR(std::remainder(level.center.y, texel), 0.0F, 1e-4F);
    EXPECT_EQ(level.half_extent, 64.0F);
}

TEST(RoadWetnessMapLevelTest, TheShaderSamplesWhereTheProjectionDraws) {
    const RoadWetnessMapLevel level = PlaceRoadWetnessMapLevel(glm::vec2(1234.5F, -678.9F), 64.0F, 1024);
    for (const glm::vec2 offset : {glm::vec2(0.0F), glm::vec2(-63.0F, 20.0F), glm::vec2(40.0F, -60.0F)}) {
        const glm::vec2 position = level.center + offset;
        const glm::vec2 sampled = ShaderUv(level, position);
        const glm::vec2 drawn = DrawnUv(level, position);
        EXPECT_NEAR(sampled.x, drawn.x, 1e-4F);
        EXPECT_NEAR(sampled.y, drawn.y, 1e-4F);
    }
    // the corners of the square are the corners of the texture
    const glm::vec2 corner = ShaderUv(level, level.center + glm::vec2(64.0F, -64.0F));
    EXPECT_NEAR(corner.x, 1.0F, 1e-5F);
    EXPECT_NEAR(corner.y, 0.0F, 1e-5F);
}

TEST(RoadWetnessMapLevelTest, ANonFiniteFocusStaysAtTheOrigin) {
    const RoadWetnessMapLevel level = PlaceRoadWetnessMapLevel(glm::vec2(std::nanf(""), 3.0F), 64.0F, 1024);
    EXPECT_EQ(level.center, glm::vec2(0.0F));
}

}  // namespace vecosim::render
