// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/overlay/overlay_geometry.h"

#include <algorithm>
#include <limits>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

/// [1][1] element of a 45 degree vertical field of view perspective projection, i.e. 1 / tan(fovy / 2).
constexpr float kProjectionScale45Deg = 2.4142136F;
constexpr int kViewportHeight = 1000;
constexpr float kLineWidthPixels = 3.0F;

/// Projects a world-space half width back to the line width it covers on screen, which is the relation
/// ComputeWorldThicknessForScreenWidth() inverts. Used to assert the requested width is actually produced.
float ScreenWidthOf(const float thickness, const float view_distance, const float projection_scale_y = kProjectionScale45Deg, const int viewport_height = kViewportHeight) {
    return projection_scale_y * thickness * static_cast<float>(viewport_height) / view_distance;
}

// The geometry shader expands the lines in world space, so this conversion is what keeps an outline at a constant width
// on screen while zooming.

TEST(ComputeWorldThicknessForScreenWidthTest, ProducesTheRequestedWidthAtAnyDistance) {
    for (const float view_distance : {1.0F, 5.0F, 20.0F, 250.0F, 5000.0F}) {
        const float thickness = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, view_distance, kProjectionScale45Deg, kViewportHeight);

        EXPECT_NEAR(ScreenWidthOf(thickness, view_distance), kLineWidthPixels, 1e-3F)
            << "The outline must cover the requested pixel width at a distance of " << view_distance << " m.";
    }
}

TEST(ComputeWorldThicknessForScreenWidthTest, GrowsProportionallyWithTheViewDistance) {
    const float near_thickness = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 10.0F, kProjectionScale45Deg, kViewportHeight);
    const float far_thickness = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 40.0F, kProjectionScale45Deg, kViewportHeight);

    EXPECT_NEAR(far_thickness, 4.0F * near_thickness, 1e-6F) << "Four times the distance needs four times the world-space thickness to look unchanged.";
}

TEST(ComputeWorldThicknessForScreenWidthTest, ShrinksWithATallerViewport) {
    const float small_viewport = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale45Deg, 500);
    const float large_viewport = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale45Deg, 2000);

    EXPECT_NEAR(large_viewport, small_viewport / 4.0F, 1e-6F) << "A pixel covers less of the world on a taller viewport.";
}

TEST(ComputeWorldThicknessForScreenWidthTest, ShrinksWithANarrowerFieldOfView) {
    // A narrower field of view has a larger projection scale, so the same pixel width needs a thinner world line.
    constexpr float kProjectionScale20Deg = 5.6712818F;
    const float wide_fov = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale45Deg, kViewportHeight);
    const float narrow_fov = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale20Deg, kViewportHeight);

    EXPECT_LT(narrow_fov, wide_fov);
    EXPECT_NEAR(ScreenWidthOf(narrow_fov, 20.0F, kProjectionScale20Deg), kLineWidthPixels, 1e-3F);
}

TEST(ComputeWorldThicknessForScreenWidthTest, TreatsAViewDistanceBehindTheCameraAsAMagnitude) {
    const float in_front = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale45Deg, kViewportHeight);
    const float behind = ComputeWorldThicknessForScreenWidth(kLineWidthPixels, -20.0F, kProjectionScale45Deg, kViewportHeight);

    EXPECT_FLOAT_EQ(behind, in_front) << "A box center behind the camera must not produce a negative thickness.";
}

TEST(ComputeWorldThicknessForScreenWidthTest, ReturnsZeroForInputsThatDescribeNoProjection) {
    EXPECT_FLOAT_EQ(ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale45Deg, 0), 0.0F);
    EXPECT_FLOAT_EQ(ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, kProjectionScale45Deg, -100), 0.0F);
    EXPECT_FLOAT_EQ(ComputeWorldThicknessForScreenWidth(kLineWidthPixels, 20.0F, 0.0F, kViewportHeight), 0.0F);
}

glm::mat4 Projection45Deg() { return glm::perspective(glm::radians(45.0F), 1.5F, 0.1F, 1000.0F); }

TEST(ResolveHalfWidthTest, UsesTheWorldHalfWidthWithoutAScreenWidth) {
    LineSet lines;
    lines.half_width = 0.01F;

    EXPECT_FLOAT_EQ(ResolveHalfWidth(lines, glm::mat4(1.0F), Projection45Deg(), kViewportHeight), 0.01F);
}

TEST(ResolveHalfWidthTest, CoversTheScreenWidthAtTheAnchorDistance) {
    LineSet lines;
    lines.screen_width_pixels = kLineWidthPixels;
    lines.screen_width_anchor = glm::vec3(5.0F, 0.0F, 0.0F);
    // Camera at the origin looking along +x (OSI forward), z up: the anchor is 5 m in front of it.
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0F), glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(0.0F, 0.0F, 1.0F));
    const glm::mat4 projection = Projection45Deg();

    const float half_width = ResolveHalfWidth(lines, view, projection, kViewportHeight);

    EXPECT_NEAR(ScreenWidthOf(half_width, 5.0F, projection[1][1]), kLineWidthPixels, 1e-3F);
}

TEST(ResolveHalfWidthTest, FallsBackToTheWorldHalfWidthWithoutAViewport) {
    LineSet lines;
    lines.half_width = 0.02F;
    lines.screen_width_pixels = kLineWidthPixels;

    EXPECT_FLOAT_EQ(ResolveHalfWidth(lines, glm::mat4(1.0F), Projection45Deg(), 0), 0.02F);
}

TEST(BuildLineVerticesTest, EmitsTwoVerticesPerSegmentWithTheSetsColorAndWidth) {
    LineSet first;
    first.segments = {glm::vec3(0.0F), glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(1.0F, 0.0F, 0.0F), glm::vec3(1.0F, 1.0F, 0.0F)};
    first.color = glm::vec4(1.0F, 0.0F, 0.0F, 1.0F);
    first.half_width = 0.01F;
    LineSet second;
    second.segments = {glm::vec3(0.0F), glm::vec3(0.0F, 0.0F, 1.0F), glm::vec3(5.0F)};  // the unpaired last point is ignored
    second.color = glm::vec4(0.0F, 0.0F, 1.0F, 1.0F);
    second.half_width = 0.05F;

    const auto vertices = BuildLineVertices({first, second}, glm::mat4(1.0F), Projection45Deg(), kViewportHeight);

    ASSERT_EQ(vertices.size(), 6U);
    EXPECT_EQ(vertices[3].position, glm::vec3(1.0F, 1.0F, 0.0F));
    EXPECT_FLOAT_EQ(vertices[0].half_width, 0.01F);
    EXPECT_EQ(vertices[0].color, first.color);
    EXPECT_FLOAT_EQ(vertices[5].half_width, 0.05F);
    EXPECT_EQ(vertices[5].color, second.color);
    EXPECT_EQ(vertices[5].position, glm::vec3(0.0F, 0.0F, 1.0F));
}

TEST(BuildLineVerticesTest, SelectsTheSetsByTheKindOfWidth) {
    LineSet world;
    world.segments = {glm::vec3(0.0F), glm::vec3(1.0F, 0.0F, 0.0F)};
    LineSet screen;
    screen.segments = {glm::vec3(0.0F, 0.0F, -10.0F), glm::vec3(0.0F, 1.0F, -10.0F), glm::vec3(0.0F, 2.0F, -10.0F), glm::vec3(0.0F, 3.0F, -10.0F)};
    screen.screen_width_pixels = kLineWidthPixels;
    screen.screen_width_anchor = glm::vec3(0.0F, 0.0F, -10.0F);
    const std::vector<LineSet> sets {world, screen};

    EXPECT_EQ(BuildLineVertices(sets, glm::mat4(1.0F), Projection45Deg(), kViewportHeight).size(), 6U);
    EXPECT_EQ(BuildLineVertices(sets, glm::mat4(1.0F), Projection45Deg(), kViewportHeight, LineWidthKind::kWorldWidth).size(), 2U);
    EXPECT_EQ(BuildLineVertices(sets, glm::mat4(1.0F), Projection45Deg(), kViewportHeight, LineWidthKind::kScreenWidth).size(), 4U);
}

TEST(BuildLineVerticesTest, SegmentsWithNonFinitePointsAreLeftOut) {
    LineSet lines;
    const float infinity = std::numeric_limits<float>::infinity();
    lines.segments = {glm::vec3(0.0F), glm::vec3(infinity, 0.0F, 0.0F), glm::vec3(std::numeric_limits<float>::quiet_NaN()), glm::vec3(1.0F), glm::vec3(2.0F), glm::vec3(3.0F)};

    const auto vertices = BuildLineVertices({lines}, glm::mat4(1.0F), Projection45Deg(), kViewportHeight);

    ASSERT_EQ(vertices.size(), 2U);
    EXPECT_EQ(vertices[0].position, glm::vec3(2.0F));
}

TEST(ResolveHalfWidthTest, NonFiniteAnchorFallsBackToTheWorldHalfWidth) {
    LineSet lines;
    lines.half_width = 0.02F;
    lines.screen_width_pixels = kLineWidthPixels;
    lines.screen_width_anchor = glm::vec3(0.0F, 0.0F, -std::numeric_limits<float>::infinity());

    EXPECT_FLOAT_EQ(ResolveHalfWidth(lines, glm::mat4(1.0F), Projection45Deg(), kViewportHeight), 0.02F);
}

TEST(BoxEdgeSegmentsTest, ReturnsTheTwelveEdgesOfTheTransformedBox) {
    const glm::mat4 box = glm::scale(glm::translate(glm::mat4(1.0F), glm::vec3(10.0F, 0.0F, 0.75F)), glm::vec3(4.0F, 2.0F, 1.5F));

    const auto segments = BoxEdgeSegments(box);

    ASSERT_EQ(segments.size(), 24U);
    for (std::size_t i = 0; i < segments.size(); i += 2) {
        const glm::vec3 edge = glm::abs(segments[i + 1] - segments[i]);
        // Every edge runs along exactly one axis and has the box extent along it.
        const int axes = static_cast<int>(edge.x > 1e-5F) + static_cast<int>(edge.y > 1e-5F) + static_cast<int>(edge.z > 1e-5F);
        EXPECT_EQ(axes, 1) << "edge " << i / 2;
        EXPECT_NEAR(std::max({edge.x, edge.y, edge.z}), edge.x > 1e-5F ? 4.0F : (edge.y > 1e-5F ? 2.0F : 1.5F), 1e-5F);
    }
    const auto [min_z, max_z] = std::minmax_element(segments.begin(), segments.end(), [](const glm::vec3& a, const glm::vec3& b) { return a.z < b.z; });
    EXPECT_NEAR(min_z->z, 0.0F, 1e-5F);
    EXPECT_NEAR(max_z->z, 1.5F, 1e-5F);
}

}  // namespace
}  // namespace vecosim::render
