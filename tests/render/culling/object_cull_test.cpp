// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/culling/object_cull.h"

#include <limits>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

/// A camera at the origin looking down the negative z axis.
Frustum LookingForward() {
    const auto projection = glm::perspective(glm::radians(45.0F), 1.0F, 0.1F, 100.0F);
    const auto view = glm::lookAt(glm::vec3 {0.0F, 0.0F, 0.0F}, glm::vec3 {0.0F, 0.0F, -1.0F}, glm::vec3 {0.0F, 1.0F, 0.0F});
    return Frustum {projection * view};
}

/// A small box centered on the given point.
Aabb BoxAt(const glm::vec3& center, const float half_extent = 1.0F) { return {center - glm::vec3 {half_extent}, center + glm::vec3 {half_extent}}; }

TEST(IsCulledTest, KeepsAnObjectInsideTheFrustum) { EXPECT_FALSE(IsCulled(LookingForward(), BoxAt({0.0F, 0.0F, -10.0F}), true)); }

TEST(IsCulledTest, CullsAnObjectBehindTheCamera) { EXPECT_TRUE(IsCulled(LookingForward(), BoxAt({0.0F, 0.0F, 50.0F}), true)); }

TEST(IsCulledTest, CullsAnObjectFarOffToTheSide) { EXPECT_TRUE(IsCulled(LookingForward(), BoxAt({500.0F, 0.0F, -10.0F}), true)); }

TEST(IsCulledTest, KeepsAnObjectStraddlingTheFrustumBoundary) {
    // A box large enough to reach into the view must be drawn even though its center is outside.
    EXPECT_FALSE(IsCulled(LookingForward(), BoxAt({6.0F, 0.0F, -10.0F}, 5.0F), true));
}

// The shadow pass is given the cascade's shadow caster frustum and culls against it like the color pass does against
// the camera's.
TEST(IsCulledTest, CullsInTheShadowPassAgainstTheFrustumItIsGiven) {
    const auto projection = glm::ortho(-10.0F, 10.0F, -10.0F, 10.0F, 1.0F, 50.0F);
    const auto view = glm::lookAt(glm::vec3 {0.0F, 20.0F, 0.0F}, glm::vec3 {0.0F}, glm::vec3 {0.0F, 0.0F, -1.0F});
    const auto casters = Frustum::ForShadowCasters(projection * view);

    EXPECT_FALSE(IsCulled(casters, BoxAt({0.0F, 0.0F, 0.0F}), true));
    EXPECT_FALSE(IsCulled(casters, BoxAt({0.0F, 100.0F, 0.0F}), true)) << "between the sun and the near plane";
    EXPECT_TRUE(IsCulled(casters, BoxAt({500.0F, 0.0F, 0.0F}), true));
    EXPECT_FALSE(IsCulled(casters, BoxAt({500.0F, 0.0F, 0.0F}), false));
}

TEST(IsCulledTest, DrawsEverythingWhenCullingIsDisabled) { EXPECT_FALSE(IsCulled(LookingForward(), BoxAt({0.0F, 0.0F, 50.0F}), false)); }

// An object whose extent is unknown cannot be proven to be invisible, so it has to be drawn.
TEST(IsCulledTest, KeepsAnObjectWithoutABoundingBox) { EXPECT_FALSE(IsCulled(LookingForward(), std::nullopt, true)); }

TEST(IsCulledTest, KeepsAnObjectWithANonFiniteBoundingBox) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    EXPECT_FALSE(IsCulled(LookingForward(), Aabb {glm::vec3(nan), glm::vec3(nan)}, true));
    EXPECT_FALSE(IsCulled(LookingForward(), Aabb {glm::vec3(0.0F, 0.0F, 40.0F), glm::vec3(std::numeric_limits<float>::infinity())}, true));
}

}  // namespace
}  // namespace vecosim::render
