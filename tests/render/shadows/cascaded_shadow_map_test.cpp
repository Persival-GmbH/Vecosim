// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shadows/cascaded_shadow_map.h"

#include <cmath>
#include <cstddef>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-4F;

std::vector<ShadowQuality> ShadowingQualities() { return {ShadowQuality::kLow, ShadowQuality::kMedium, ShadowQuality::kHigh, ShadowQuality::kUltra}; }

/// A camera 2 m above the ground looking along +x (OSI frame), with the trace projection (near 0.5 m, far 15 km).
glm::mat4 CameraView() { return glm::lookAt(glm::vec3(0.0F, 0.0F, 2.0F), glm::vec3(10.0F, 0.0F, 2.0F), glm::vec3(0.0F, 0.0F, 1.0F)); }

glm::mat4 CameraProjection() { return glm::perspective(glm::radians(45.0F), 16.0F / 9.0F, 0.5F, 15000.0F); }

TEST(CascadedShadowMapTest, QualityLevelsHaveTheirCascadeCountsAndResolutions) {
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kOff).cascade_count, 0);
    EXPECT_TRUE(CascadeSettingsFor(ShadowQuality::kOff).cascade_splits.empty());
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kLow).cascade_count, 3);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kLow).resolution, 2048);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kMedium).cascade_count, 4);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kMedium).resolution, 4096);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kHigh).cascade_count, 5);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kHigh).resolution, 8192);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kUltra).cascade_count, 5);
    EXPECT_EQ(CascadeSettingsFor(ShadowQuality::kUltra).resolution, 12288);
}

TEST(CascadedShadowMapTest, EverySplitListMatchesItsCascadeCount) {
    for (const auto quality : ShadowingQualities()) {
        const auto settings = CascadeSettingsFor(quality);
        // A cascade is bounded by two consecutive splits, so N cascades need N+1 splits. The shadow sampler indexes
        // cascade_distances[cascade_index + 1], so a short list reads out of bounds.
        EXPECT_EQ(settings.cascade_splits.size(), static_cast<std::size_t>(settings.cascade_count) + 1) << "quality " << static_cast<int>(quality);
        EXPECT_LE(settings.cascade_count, kMaxShadowCascades);
    }
}

TEST(CascadedShadowMapTest, EveryQualityStopsCastingAtTheShadowDistance) {
    for (const auto quality : ShadowingQualities()) {
        EXPECT_FLOAT_EQ(CascadeSettingsFor(quality).cascade_splits.back(), kShadowMaxDistance) << "quality " << static_cast<int>(quality);
    }
}

TEST(CascadedShadowMapTest, SplitsIncreaseMonotonically) {
    for (const auto quality : ShadowingQualities()) {
        const auto splits = CascadeSettingsFor(quality).cascade_splits;
        for (std::size_t i = 1; i < splits.size(); ++i) {
            // The shader returns the first cascade whose far split exceeds the fragment depth, so an out-of-order list
            // would make some cascades unreachable.
            EXPECT_GT(splits[i], splits[i - 1]) << "quality " << static_cast<int>(quality) << " split " << i;
        }
    }
}

TEST(CascadedShadowMapTest, UltraDoesNotOpenWithACascadeInsideTheTraceNearPlane) {
    // A cascade ending at or before the camera near plane of trace scenes could never be selected.
    constexpr float kTraceNearPlane = 0.5F;
    EXPECT_GE(CascadeSettingsFor(ShadowQuality::kUltra).cascade_splits.front(), kTraceNearPlane);
}

TEST(CascadedShadowMapTest, FrustumCornersAndCenter) {
    const ShadowFrustum frustum = ComputeShadowFrustum(glm::mat4(1.0F), glm::mat4(1.0F));

    glm::vec3 average(0.0F);
    for (const auto& corner : frustum.corners) {
        average += corner;
    }
    average /= 8.0F;
    EXPECT_NEAR(glm::length(frustum.center - average), 0.0F, 1e-5F);
    // With identity matrices the corners are the corners of the clip cube.
    EXPECT_EQ(frustum.corners[0], glm::vec3(-1.0F, -1.0F, -1.0F));
    EXPECT_EQ(frustum.corners[6], glm::vec3(1.0F, 1.0F, 1.0F));
}

TEST(CascadedShadowMapTest, FrustumCornersLieOnTheNearAndFarPlanes) {
    const ShadowFrustum frustum = ComputeShadowFrustum(CameraView(), glm::perspective(glm::radians(60.0F), 1.0F, 1.0F, 100.0F));

    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_NEAR(frustum.corners.at(i).x, 1.0F, kTolerance) << "near corner " << i;
        EXPECT_NEAR(frustum.corners.at(i + 4).x, 100.0F, 1e-2F) << "far corner " << i;
    }
}

TEST(CascadedShadowMapTest, ReplacingTheDepthRangeEqualsANewPerspective) {
    const float fov = glm::radians(45.0F);
    const float aspect = 1920.0F / 1080.0F;
    const glm::mat4 expected = glm::perspective(fov, aspect, 30.0F, 800.0F);

    const glm::mat4 actual = PerspectiveWithDepthRange(glm::perspective(fov, aspect, 0.5F, 15000.0F), 30.0F, 800.0F);

    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            EXPECT_NEAR(actual[column][row], expected[column][row], 1e-5F) << column << "," << row;
        }
    }
}

TEST(CascadedShadowMapTest, CalculatesOneMatrixPerCascade) {
    for (const auto quality : ShadowingQualities()) {
        const auto settings = CascadeSettingsFor(quality);
        EXPECT_EQ(CalculateLightSpaceMatrices(settings, CameraView(), CameraProjection(), glm::normalize(glm::vec3(0.3F, 0.2F, 1.0F))).size(),
                  static_cast<std::size_t>(settings.cascade_count));
    }
}

TEST(CascadedShadowMapTest, NoShadowsGiveNoMatrices) {
    EXPECT_TRUE(CalculateLightSpaceMatrices(CascadeSettingsFor(ShadowQuality::kOff), CameraView(), CameraProjection(), glm::vec3(0.0F, 0.0F, 1.0F)).empty());
}

// Every cascade has to see the whole slice of the camera frustum it is responsible for, otherwise parts of the view
// are left without shadows.
TEST(CascadedShadowMapTest, EachCascadeContainsItsSliceOfTheCameraFrustum) {
    const auto settings = CascadeSettingsFor(ShadowQuality::kMedium);
    for (const glm::vec3 light_direction :
         {glm::vec3(0.0F, 0.0F, 1.0F), glm::normalize(glm::vec3(-0.516231F, -0.705057F, 0.48621F)), glm::normalize(glm::vec3(1.0F, 0.0F, 0.1F))}) {
        const auto matrices = CalculateLightSpaceMatrices(settings, CameraView(), CameraProjection(), light_direction);
        ASSERT_EQ(matrices.size(), 4U);
        for (int cascade = 0; cascade < settings.cascade_count; ++cascade) {
            const auto near_plane = settings.cascade_splits.at(static_cast<std::size_t>(cascade));
            const auto far_plane = settings.cascade_splits.at(static_cast<std::size_t>(cascade) + 1);
            const auto slice = ComputeShadowFrustum(CameraView(), PerspectiveWithDepthRange(CameraProjection(), near_plane, far_plane));
            for (const auto& corner : slice.corners) {
                const glm::vec4 clip = matrices.at(static_cast<std::size_t>(cascade)) * glm::vec4(corner, 1.0F);
                // Orthographic projection: w stays 1. A little slack for the texel snapping.
                EXPECT_LE(std::abs(clip.x), 1.01F) << "cascade " << cascade;
                EXPECT_LE(std::abs(clip.y), 1.01F) << "cascade " << cascade;
                EXPECT_LE(std::abs(clip.z), 1.0F + kTolerance) << "cascade " << cascade;
            }
        }
    }
}

// The light looks along -light_direction: points further toward the light are closer to the light's near plane.
TEST(CascadedShadowMapTest, TheLightLooksAlongTheLightDirection) {
    const glm::vec3 straight_down(0.0F, 0.0F, 1.0F);
    const auto matrices = CalculateLightSpaceMatrices(CascadeSettingsFor(ShadowQuality::kLow), CameraView(), CameraProjection(), straight_down);
    const glm::vec4 ground = matrices.at(0) * glm::vec4(20.0F, 0.0F, 0.0F, 1.0F);
    const glm::vec4 roof = matrices.at(0) * glm::vec4(20.0F, 0.0F, 5.0F, 1.0F);

    EXPECT_LT(roof.z, ground.z) << "the roof is nearer to a sun straight above than the ground";
    EXPECT_NEAR(roof.x, ground.x, kTolerance);
    EXPECT_NEAR(roof.y, ground.y, kTolerance);
}

// Moving the camera by less than a texel must not move the shadow map by a fraction of a texel (shimmering).
TEST(CascadedShadowMapTest, TheWorldOriginIsSnappedToWholeTexels) {
    const auto settings = CascadeSettingsFor(ShadowQuality::kLow);
    const auto matrices = CalculateLightSpaceMatrices(settings, CameraView(), CameraProjection(), glm::normalize(glm::vec3(0.2F, 0.4F, 1.0F)));
    for (const auto& matrix : matrices) {
        const glm::vec4 origin = matrix * glm::vec4(0.0F, 0.0F, 0.0F, 1.0F);
        const float texel_x = origin.x * static_cast<float>(settings.resolution) / 2.0F;
        const float texel_y = origin.y * static_cast<float>(settings.resolution) / 2.0F;
        EXPECT_NEAR(texel_x, std::round(texel_x), 1e-2F);
        EXPECT_NEAR(texel_y, std::round(texel_y), 1e-2F);
    }
}

TEST(CascadedShadowMapTest, ALightStraightAlongTheUpAxisStillGivesFiniteMatrices) {
    for (const glm::vec3 direction : {glm::vec3(0.0F, 0.0F, 1.0F), glm::vec3(0.0F, 0.0F, -1.0F)}) {
        for (const auto& matrix : CalculateLightSpaceMatrices(CascadeSettingsFor(ShadowQuality::kHigh), CameraView(), CameraProjection(), direction)) {
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) {
                    EXPECT_TRUE(std::isfinite(matrix[column][row]));
                }
            }
        }
    }
}

}  // namespace
}  // namespace vecosim::render
