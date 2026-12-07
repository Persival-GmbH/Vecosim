// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/screen_projection.h"

#include <limits>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

constexpr float kWidth = 800.0F;
constexpr float kHeight = 600.0F;

// Camera at the origin looking along +x (OSI forward) with z up.
glm::mat4 ClipFromWorld() {
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0F), glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(0.0F, 0.0F, 1.0F));
    const glm::mat4 projection = glm::perspective(glm::radians(60.0F), kWidth / kHeight, 0.1F, 100.0F);
    return projection * view;
}

TEST(ProjectToScreenTest, PointOnTheViewAxisIsInTheCenter) {
    const auto screen = ProjectToScreen(ClipFromWorld(), glm::vec3(10.0F, 0.0F, 0.0F), kWidth, kHeight);

    ASSERT_TRUE(screen);
    EXPECT_NEAR(screen->x, kWidth / 2.0F, 1e-3F);
    EXPECT_NEAR(screen->y, kHeight / 2.0F, 1e-3F);
}

TEST(ProjectToScreenTest, PointAboveIsHigherOnTheScreenWithYDown) {
    const auto screen = ProjectToScreen(ClipFromWorld(), glm::vec3(10.0F, 0.0F, 2.0F), kWidth, kHeight);

    ASSERT_TRUE(screen);
    EXPECT_LT(screen->y, kHeight / 2.0F);
    EXPECT_NEAR(screen->x, kWidth / 2.0F, 1e-3F);
}

TEST(ProjectToScreenTest, PointToTheLeftIsLeftOnTheScreen) {
    // OSI y points to the left.
    const auto screen = ProjectToScreen(ClipFromWorld(), glm::vec3(10.0F, 2.0F, 0.0F), kWidth, kHeight);

    ASSERT_TRUE(screen);
    EXPECT_LT(screen->x, kWidth / 2.0F);
}

TEST(ProjectToScreenTest, CornerOfTheViewMapsToTheScreenCorner) {
    // A point at the top left corner of the view frustum lands at (0, 0).
    const glm::mat4 clip_from_world = ClipFromWorld();
    const glm::vec4 top_left_clip(-1.0F, 1.0F, 0.5F, 1.0F);
    const glm::vec4 world = glm::inverse(clip_from_world) * top_left_clip;

    const auto screen = ProjectToScreen(clip_from_world, glm::vec3(world) / world.w, kWidth, kHeight);

    ASSERT_TRUE(screen);
    EXPECT_NEAR(screen->x, 0.0F, 1e-2F);
    EXPECT_NEAR(screen->y, 0.0F, 1e-2F);
}

TEST(ProjectToScreenTest, ScalesWithTheScreenSize) {
    const glm::vec3 point(10.0F, 1.0F, 1.0F);
    const auto logical = ProjectToScreen(ClipFromWorld(), point, kWidth, kHeight);
    const auto device = ProjectToScreen(ClipFromWorld(), point, 2.0F * kWidth, 2.0F * kHeight);

    ASSERT_TRUE(logical && device);
    EXPECT_NEAR(device->x, 2.0F * logical->x, 1e-2F);
    EXPECT_NEAR(device->y, 2.0F * logical->y, 1e-2F);
}

TEST(ProjectToScreenTest, PointBehindTheCameraHasNoScreenPosition) { EXPECT_FALSE(ProjectToScreen(ClipFromWorld(), glm::vec3(-10.0F, 0.0F, 0.0F), kWidth, kHeight)); }

TEST(ProjectToScreenTest, PointsOutsideTheDepthRangeHaveNoScreenPosition) {
    EXPECT_FALSE(ProjectToScreen(ClipFromWorld(), glm::vec3(0.05F, 0.0F, 0.0F), kWidth, kHeight)) << "closer than the near plane";
    EXPECT_FALSE(ProjectToScreen(ClipFromWorld(), glm::vec3(200.0F, 0.0F, 0.0F), kWidth, kHeight)) << "beyond the far plane";
}

TEST(ProjectToScreenTest, EmptyViewHasNoScreenPosition) {
    EXPECT_FALSE(ProjectToScreen(ClipFromWorld(), glm::vec3(10.0F, 0.0F, 0.0F), 0.0F, kHeight));
    EXPECT_FALSE(ProjectToScreen(ClipFromWorld(), glm::vec3(10.0F, 0.0F, 0.0F), kWidth, 0.0F));
}

TEST(ProjectToScreenTest, PointJustInFrontOfTheCameraToTheSideIsFarOffTheScreen) {
    // Just beyond the near plane, a point some meters to the side projects far outside the view.
    const auto screen = ProjectToScreen(ClipFromWorld(), glm::vec3(0.11F, 10.0F, 0.0F), kWidth, kHeight);

    ASSERT_TRUE(screen);
    EXPECT_LT(screen->x, -32767.0F);
}

TEST(IsNearScreenTest, PointsOnTheScreenAreNear) {
    EXPECT_TRUE(IsNearScreen(glm::vec2(0.0F, 0.0F), kWidth, kHeight, 0.0F));
    EXPECT_TRUE(IsNearScreen(glm::vec2(kWidth / 2.0F, kHeight / 2.0F), kWidth, kHeight, 0.0F));
    EXPECT_TRUE(IsNearScreen(glm::vec2(kWidth, kHeight), kWidth, kHeight, 0.0F));
}

TEST(IsNearScreenTest, PointsWithinTheMarginAreNear) {
    constexpr float kMargin = 50.0F;

    EXPECT_TRUE(IsNearScreen(glm::vec2(-kMargin, 10.0F), kWidth, kHeight, kMargin));
    EXPECT_TRUE(IsNearScreen(glm::vec2(kWidth + kMargin, 10.0F), kWidth, kHeight, kMargin));
    EXPECT_TRUE(IsNearScreen(glm::vec2(10.0F, -kMargin), kWidth, kHeight, kMargin));
    EXPECT_TRUE(IsNearScreen(glm::vec2(10.0F, kHeight + kMargin), kWidth, kHeight, kMargin));
}

TEST(IsNearScreenTest, PointsBeyondTheMarginAreNotNear) {
    constexpr float kMargin = 50.0F;

    EXPECT_FALSE(IsNearScreen(glm::vec2(-kMargin - 1.0F, 10.0F), kWidth, kHeight, kMargin));
    EXPECT_FALSE(IsNearScreen(glm::vec2(kWidth + kMargin + 1.0F, 10.0F), kWidth, kHeight, kMargin));
    EXPECT_FALSE(IsNearScreen(glm::vec2(10.0F, -kMargin - 1.0F), kWidth, kHeight, kMargin));
    EXPECT_FALSE(IsNearScreen(glm::vec2(10.0F, kHeight + kMargin + 1.0F), kWidth, kHeight, kMargin));
    EXPECT_FALSE(IsNearScreen(glm::vec2(-40000.0F, 10.0F), kWidth, kHeight, kMargin));
}

TEST(IsNearScreenTest, NonFinitePointsAreNotNear) {
    EXPECT_FALSE(IsNearScreen(glm::vec2(std::numeric_limits<float>::quiet_NaN(), 10.0F), kWidth, kHeight, 0.0F));
    EXPECT_FALSE(IsNearScreen(glm::vec2(10.0F, std::numeric_limits<float>::infinity()), kWidth, kHeight, 0.0F));
}

}  // namespace
}  // namespace vecosim::scene
