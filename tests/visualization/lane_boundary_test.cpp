// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/lane_boundary.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <gtest/gtest.h>

namespace vecosim::visualization {
namespace {

// ---------------------------------------------------------------------------
// ColorFromOsiColor
// ---------------------------------------------------------------------------

TEST(LaneBoundaryColorTest, WhiteColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_FLOAT_EQ(color.g, 1.0F);
    EXPECT_FLOAT_EQ(color.b, 1.0F);
}

TEST(LaneBoundaryColorTest, YellowColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW);
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_FLOAT_EQ(color.g, 1.0F);
    EXPECT_FLOAT_EQ(color.b, 0.0F);
}

TEST(LaneBoundaryColorTest, RedColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_RED);
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_GT(color.r, color.g);
    EXPECT_GT(color.r, color.b);
}

TEST(LaneBoundaryColorTest, BlueColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_BLUE);
    EXPECT_GT(color.b, color.r);
}

TEST(LaneBoundaryColorTest, GreenColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_GREEN);
    EXPECT_GT(color.g, color.r);
    EXPECT_GT(color.g, color.b);
}

TEST(LaneBoundaryColorTest, VioletColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_VIOLET);
    EXPECT_GT(color.b, color.g);
}

TEST(LaneBoundaryColorTest, OrangeColorMapped) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_ORANGE);
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_FLOAT_EQ(color.b, 0.0F);
}

TEST(LaneBoundaryColorTest, NoneColorMappedToGray) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_NONE);
    EXPECT_FLOAT_EQ(color.r, color.g);
    EXPECT_FLOAT_EQ(color.g, color.b);
    EXPECT_GT(color.r, 0.0F);
    EXPECT_LT(color.r, 1.0F);
}

TEST(LaneBoundaryColorTest, UnknownColorFallsBackToWhite) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_UNKNOWN);
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_FLOAT_EQ(color.g, 1.0F);
    EXPECT_FLOAT_EQ(color.b, 1.0F);
}

TEST(LaneBoundaryColorTest, OtherColorFallsBackToWhite) {
    const glm::vec3 color = LaneBoundary::ColorFromOsiColor(osi3::LaneBoundary_Classification_Color_COLOR_OTHER);
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_FLOAT_EQ(color.g, 1.0F);
    EXPECT_FLOAT_EQ(color.b, 1.0F);
}

// ---------------------------------------------------------------------------
// UpdateBoundaryInformation — state stored correctly
// ---------------------------------------------------------------------------

osi3::LaneBoundary MakeBoundary(osi3::LaneBoundary_Classification_Color color, int point_count) {
    osi3::LaneBoundary boundary;
    boundary.mutable_id()->set_value(42);
    boundary.mutable_classification()->set_color(color);
    for (int i = 0; i < point_count; ++i) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(static_cast<double>(i));
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
    }
    return boundary;
}

TEST(LaneBoundaryUpdateTest, BoundaryWithNoClassificationDefaultsToWhite) {
    osi3::LaneBoundary boundary;
    boundary.mutable_id()->set_value(1);
    // No classification set.
    auto* pt = boundary.add_boundary_line();
    pt->mutable_position()->set_x(0.0);
    pt->mutable_position()->set_y(0.0);
    pt->mutable_position()->set_z(0.0);

    // LaneBoundary constructor calls UpdateBoundaryInformation; we just check it
    // doesn't crash and the object is constructible.
    EXPECT_NO_THROW({ const LaneBoundary lb(boundary); });
}

TEST(LaneBoundaryUpdateTest, ConstructsFromYellowClassification) {
    const auto boundary = MakeBoundary(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW, 3);
    EXPECT_NO_THROW({ const LaneBoundary lb(boundary); });
}

TEST(LaneBoundaryUpdateTest, UpdateReplacesExistingData) {
    auto boundary = MakeBoundary(osi3::LaneBoundary_Classification_Color_COLOR_WHITE, 2);
    LaneBoundary lb(boundary);

    // Update with a different boundary (different color and point count).
    auto updated = MakeBoundary(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW, 5);
    EXPECT_NO_THROW(lb.UpdateBoundaryInformation(updated));
}

// ---------------------------------------------------------------------------
// Dash states: constructing a LaneBoundary with gap points does not crash.
// ---------------------------------------------------------------------------

TEST(LaneBoundaryDashTest, AllGapPointsConstructsWithoutCrash) {
    osi3::LaneBoundary boundary;
    boundary.mutable_id()->set_value(7);
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    for (int i = 0; i < 3; ++i) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(static_cast<double>(i));
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
        pt->set_dash(osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    }
    EXPECT_NO_THROW({ const LaneBoundary lb(boundary); });
}

TEST(LaneBoundaryDashTest, MixedDashAndGapPointsConstructsWithoutCrash) {
    osi3::LaneBoundary boundary;
    boundary.mutable_id()->set_value(8);
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW);

    auto add_pt = [&](double x, osi3::LaneBoundary_BoundaryPoint_Dash dash) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(x);
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
        pt->set_dash(dash);
    };

    add_pt(0.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_START);
    add_pt(1.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_END);
    add_pt(2.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    add_pt(3.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    add_pt(4.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_START);
    add_pt(5.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_END);

    EXPECT_NO_THROW({ const LaneBoundary lb(boundary); });
}

TEST(LaneBoundaryDashTest, EmptyBoundaryConstructsWithoutCrash) {
    osi3::LaneBoundary boundary;
    boundary.mutable_id()->set_value(9);
    EXPECT_NO_THROW({ const LaneBoundary lb(boundary); });
}

// ---------------------------------------------------------------------------
// AppendMeshData — geometry generation
// ---------------------------------------------------------------------------

TEST(LaneBoundaryMeshTest, NoVerticesForSinglePoint) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    auto* pt = boundary.add_boundary_line();
    pt->mutable_position()->set_x(0.0);
    pt->mutable_position()->set_y(0.0);
    pt->mutable_position()->set_z(0.0);

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_TRUE(verts.empty());
}

TEST(LaneBoundaryMeshTest, TwoNonGapPointsGenerateTopFace) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    for (int i = 0; i < 2; ++i) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(static_cast<double>(i));
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
    }

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    // 2 triangles × 3 vertices × 3 floats = 18 floats (no side faces: h=0)
    EXPECT_EQ(verts.size(), 18U);
}

TEST(LaneBoundaryMeshTest, GapSegmentProducesNoVertices) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    auto add_pt = [&](double x, osi3::LaneBoundary_BoundaryPoint_Dash dash) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(x);
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
        pt->set_dash(dash);
    };
    add_pt(0.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    add_pt(1.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_TRUE(verts.empty());
}

TEST(LaneBoundaryMeshTest, HeightGeneratesSideFaces) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    for (int i = 0; i < 2; ++i) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(static_cast<double>(i));
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
        pt->set_height(0.2);
    }

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    // 2 top + 2 left + 2 right = 6 triangles × 3 vertices × 3 floats = 54 floats
    EXPECT_EQ(verts.size(), 54U);
}

TEST(LaneBoundaryMeshTest, MixedDashAndNonDashProducesOnlyNonGapSegments) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW);
    auto add_pt = [&](double x, osi3::LaneBoundary_BoundaryPoint_Dash dash) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(x);
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
        pt->set_dash(dash);
    };
    // Segment [0,1]: non-gap → 18 floats
    add_pt(0.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_START);
    add_pt(1.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_END);
    // Segment [1,2]: gap → skipped
    add_pt(2.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    // Segment [2,3]: gap → skipped
    add_pt(3.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    // Segment [3,4]: starts at a gap point → skipped
    add_pt(4.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_START);

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    // Segment [3,4] is skipped as well, since the point at x=3 is a gap: only segment [0,1] produces geometry.
    EXPECT_EQ(verts.size(), 18U);
}

// ---------------------------------------------------------------------------
// AppendMeshData — default dash pattern fallback for dashed lines with no
// per-point dash information (3 m paint / 6 m gap).
// ---------------------------------------------------------------------------

osi3::LaneBoundary MakeDashedBoundaryAlongX(double length) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    boundary.mutable_classification()->set_type(osi3::LaneBoundary_Classification_Type_TYPE_DASHED_LINE);
    auto* pt1 = boundary.add_boundary_line();
    pt1->mutable_position()->set_x(0.0);
    pt1->mutable_position()->set_y(0.0);
    pt1->mutable_position()->set_z(0.0);
    auto* pt2 = boundary.add_boundary_line();
    pt2->mutable_position()->set_x(length);
    pt2->mutable_position()->set_y(0.0);
    pt2->mutable_position()->set_z(0.0);
    return boundary;
}

TEST(LaneBoundaryDefaultDashTest, OnePatternLengthProducesSingleDash) {
    // Segment exactly matches one dash+gap pattern (3 m + 6 m): only the 3 m paint is drawn.
    const auto boundary = MakeDashedBoundaryAlongX(9.0);
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 18U);
}

TEST(LaneBoundaryDefaultDashTest, TwoPatternLengthsProduceTwoDashes) {
    // Two full dash+gap patterns (18 m): two 3 m dashes are drawn.
    const auto boundary = MakeDashedBoundaryAlongX(18.0);
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 36U);
}

TEST(LaneBoundaryDefaultDashTest, ShorterThanDashLengthIsFullyDrawn) {
    // A segment shorter than the 3 m dash length lies entirely within the first dash.
    const auto boundary = MakeDashedBoundaryAlongX(2.0);
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 18U);
}

TEST(LaneBoundaryDefaultDashTest, HugeDashedBoundaryIsDrawnSolid) {
    // 1e9 m would be about 1e8 dashes; beyond the dash limit the boundary is drawn as one solid quad.
    const auto boundary = MakeDashedBoundaryAlongX(1e9);
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 18U);
}

TEST(LaneBoundaryDefaultDashTest, LongestDashedBoundaryWithinTheLimitIsDashed) {
    const auto boundary = MakeDashedBoundaryAlongX(4096.0 * 9.0);
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 4096U * 18U);
}

TEST(LaneBoundaryDefaultDashTest, NonFinitePointsAreSkipped) {
    for (const double bad : {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        auto boundary = MakeDashedBoundaryAlongX(9.0);
        auto* corrupt = boundary.add_boundary_line();
        corrupt->mutable_position()->set_x(bad);
        auto* after = boundary.add_boundary_line();
        after->mutable_position()->set_x(20.0);
        auto* last = boundary.add_boundary_line();
        last->mutable_position()->set_x(22.0);
        const LaneBoundary lb(boundary);
        std::vector<float> verts;
        lb.AppendMeshData(verts);
        // The first segment (one dash) and the last one; the two segments at the corrupt point are left out.
        EXPECT_EQ(verts.size(), 36U);
        EXPECT_TRUE(std::all_of(verts.begin(), verts.end(), [](const float value) { return std::isfinite(value); }));
    }
}

TEST(LaneBoundaryMeshTest, NonFiniteWidthAndHeightFallBackToTheDefaults) {
    auto boundary = MakeDashedBoundaryAlongX(2.0);
    boundary.mutable_boundary_line(0)->set_width(std::numeric_limits<double>::infinity());
    boundary.mutable_boundary_line(1)->set_height(std::numeric_limits<double>::infinity());
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 18U);  // no side faces: the height is 0
    EXPECT_TRUE(std::all_of(verts.begin(), verts.end(), [](const float value) { return std::isfinite(value); }));
}

TEST(LaneBoundaryDefaultDashTest, SolidLineClassificationIsUnaffected) {
    // Same missing per-point dash data, but classified as a solid line: no dash pattern applied.
    auto boundary = MakeDashedBoundaryAlongX(18.0);
    boundary.mutable_classification()->set_type(osi3::LaneBoundary_Classification_Type_TYPE_SOLID_LINE);
    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 18U);
}

TEST(LaneBoundaryDefaultDashTest, ExplicitDashInformationIsRespectedOverDefault) {
    // Dashed classification with explicit per-point dash info: default pattern must not apply,
    // the DASH_GAP segment must be skipped as before.
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_WHITE);
    boundary.mutable_classification()->set_type(osi3::LaneBoundary_Classification_Type_TYPE_DASHED_LINE);
    auto add_pt = [&](double x, osi3::LaneBoundary_BoundaryPoint_Dash dash) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(x);
        pt->mutable_position()->set_y(0.0);
        pt->mutable_position()->set_z(0.0);
        pt->set_dash(dash);
    };
    add_pt(0.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_START);
    add_pt(1.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_END);
    add_pt(2.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);
    add_pt(20.0, osi3::LaneBoundary_BoundaryPoint_Dash_DASH_GAP);

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    EXPECT_EQ(verts.size(), 18U);
}

TEST(LaneBoundaryMeshTest, GetColorReturnsCorrectColor) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW);
    boundary.mutable_id()->set_value(1);
    auto* pt = boundary.add_boundary_line();
    pt->mutable_position()->set_x(0.0);

    const LaneBoundary lb(boundary);
    const glm::vec3 color = lb.GetColor();
    EXPECT_FLOAT_EQ(color.r, 1.0F);
    EXPECT_FLOAT_EQ(color.g, 1.0F);
    EXPECT_FLOAT_EQ(color.b, 0.0F);
}

TEST(LaneBoundaryMeshTest, GetColorKeyMatchesOsiColorEnum) {
    osi3::LaneBoundary boundary;
    boundary.mutable_classification()->set_color(osi3::LaneBoundary_Classification_Color_COLOR_RED);

    const LaneBoundary lb(boundary);
    EXPECT_EQ(lb.GetColorKey(), static_cast<int>(osi3::LaneBoundary_Classification_Color_COLOR_RED));
}

// ---------------------------------------------------------------------------
// Geometry in the OSI world frame (z up) and the mesh of a whole ground truth
// ---------------------------------------------------------------------------

TEST(LaneBoundaryMeshTest, RibbonLiesFlatOnTheGroundAcrossTheLine) {
    osi3::LaneBoundary boundary;
    for (int i = 0; i < 2; ++i) {
        auto* pt = boundary.add_boundary_line();
        pt->mutable_position()->set_x(static_cast<double>(i));
        pt->mutable_position()->set_y(2.0);
        pt->mutable_position()->set_z(0.3);
        pt->set_width(0.2);
    }

    const LaneBoundary lb(boundary);
    std::vector<float> verts;
    lb.AppendMeshData(verts);
    ASSERT_EQ(verts.size(), 18U);
    for (std::size_t i = 0; i < verts.size(); i += 3) {
        EXPECT_NEAR(std::abs(verts[i + 1] - 2.0F), 0.1F, 1e-6F) << "half the width to the left or right of the line (OSI y)";
        EXPECT_FLOAT_EQ(verts[i + 2], 0.3F) << "on the line's height (OSI z up)";
    }
}

TEST(LaneBoundaryTrianglesTest, CombinesAllBoundariesWithTheirColors) {
    osi3::GroundTruth ground_truth;
    auto yellow = MakeBoundary(osi3::LaneBoundary_Classification_Color_COLOR_YELLOW, 2);
    auto white = MakeBoundary(osi3::LaneBoundary_Classification_Color_COLOR_WHITE, 3);
    *ground_truth.add_lane_boundary() = yellow;
    *ground_truth.add_lane_boundary() = white;

    const auto triangles = LaneBoundaryTriangles(ground_truth);

    ASSERT_EQ(triangles.size(), 18U);  // 1 + 2 segments, 6 vertices each
    EXPECT_TRUE(std::all_of(triangles.begin(), triangles.begin() + 6, [](const render::FlatVertex& vertex) { return vertex.color == glm::vec3(1.0F, 1.0F, 0.0F); }));
    EXPECT_TRUE(std::all_of(triangles.begin() + 6, triangles.end(), [](const render::FlatVertex& vertex) { return vertex.color == glm::vec3(1.0F); }));
}

TEST(LaneBoundaryTrianglesTest, IsEmptyWithoutBoundaries) { EXPECT_TRUE(LaneBoundaryTriangles(osi3::GroundTruth()).empty()); }

}  // namespace
}  // namespace vecosim::visualization
