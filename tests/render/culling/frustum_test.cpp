// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/culling/frustum.h"

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

/// A sun 20 m straight above the origin, whose cascade covers 20 m x 20 m and reaches 50 m down.
glm::mat4 LightSpaceMatrix() {
    const auto projection = glm::ortho(-10.0F, 10.0F, -10.0F, 10.0F, 1.0F, 50.0F);
    const auto view = glm::lookAt(glm::vec3 {0.0F, 20.0F, 0.0F}, glm::vec3 {0.0F}, glm::vec3 {0.0F, 0.0F, -1.0F});
    return projection * view;
}

bool Intersects(const Frustum& frustum, const glm::vec3& center) { return frustum.IntersectsAabb(center - glm::vec3 {1.0F}, center + glm::vec3 {1.0F}); }

// ---------------------------------------------------------------------------
// FrustumTest
// ---------------------------------------------------------------------------

TEST(FrustumTest, KeepsABoxInsideAPerspectiveFrustum) {
    const auto projection = glm::perspective(glm::radians(45.0F), 1.0F, 0.1F, 100.0F);
    const auto view = glm::lookAt(glm::vec3 {0.0F}, glm::vec3 {0.0F, 0.0F, -1.0F}, glm::vec3 {0.0F, 1.0F, 0.0F});
    const Frustum frustum(projection * view);

    EXPECT_TRUE(Intersects(frustum, {0.0F, 0.0F, -10.0F}));
    EXPECT_FALSE(Intersects(frustum, {0.0F, 0.0F, 10.0F}));
}

TEST(FrustumTest, CullsABoxInFrontOfTheNearPlane) {
    const Frustum frustum(LightSpaceMatrix());
    EXPECT_FALSE(Intersects(frustum, {0.0F, 40.0F, 0.0F}));
}

// ---------------------------------------------------------------------------
// ShadowCasterFrustumTest
// The shadow pass clamps depth, so geometry between the sun and the near plane still casts into the
// cascade and must not be culled.
// ---------------------------------------------------------------------------

TEST(ShadowCasterFrustumTest, KeepsACasterInsideTheLightVolume) { EXPECT_TRUE(Intersects(Frustum::ForShadowCasters(LightSpaceMatrix()), {0.0F, 0.0F, 0.0F})); }

TEST(ShadowCasterFrustumTest, KeepsACasterInFrontOfTheNearPlane) {
    EXPECT_TRUE(Intersects(Frustum::ForShadowCasters(LightSpaceMatrix()), {0.0F, 40.0F, 0.0F}));
    EXPECT_TRUE(Intersects(Frustum::ForShadowCasters(LightSpaceMatrix()), {0.0F, 5000.0F, 0.0F}));
}

TEST(ShadowCasterFrustumTest, CullsACasterBesideTheLightVolume) {
    EXPECT_FALSE(Intersects(Frustum::ForShadowCasters(LightSpaceMatrix()), {100.0F, 0.0F, 0.0F}));
    EXPECT_FALSE(Intersects(Frustum::ForShadowCasters(LightSpaceMatrix()), {0.0F, 0.0F, -100.0F}));
}

// Built from projection * view * model, the frustum tests boxes in model coordinates, which is how models and
// their instance clusters are culled without transforming every box into the world.
TEST(EngineFrustumTest, TestsBoxesInModelCoordinatesWhenTheModelMatrixIsIncluded) {
    const auto projection = glm::perspective(glm::radians(45.0F), 1.0F, 0.1F, 100.0F);
    const auto view = glm::lookAt(glm::vec3 {0.0F}, glm::vec3 {0.0F, 0.0F, -1.0F}, glm::vec3 {0.0F, 1.0F, 0.0F});
    const auto model = glm::translate(glm::mat4(1.0F), glm::vec3 {0.0F, 0.0F, -50.0F});
    const Frustum frustum(projection * view * model);

    EXPECT_TRUE(Intersects(frustum, {0.0F, 0.0F, 0.0F})) << "the model origin lies 50 m in front of the camera";
    EXPECT_FALSE(Intersects(frustum, {0.0F, 0.0F, 60.0F})) << "60 m behind the model origin is behind the camera";
}

TEST(EngineFrustumTest, KeepsABoxEnclosingTheWholeFrustum) {
    const auto projection = glm::perspective(glm::radians(45.0F), 1.0F, 0.1F, 100.0F);
    const Frustum frustum(projection);
    EXPECT_TRUE(frustum.IntersectsAabb(glm::vec3(-1000.0F), glm::vec3(1000.0F)));
}

// Beyond the far plane the clamped depth equals the cleared depth, which never passes GL_LESS.
TEST(ShadowCasterFrustumTest, CullsACasterBeyondTheFarPlane) { EXPECT_FALSE(Intersects(Frustum::ForShadowCasters(LightSpaceMatrix()), {0.0F, -100.0F, 0.0F})); }

}  // namespace
}  // namespace vecosim::render
