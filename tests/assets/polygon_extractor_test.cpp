// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/polygon_extractor.h"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

namespace vecosim::assets {
namespace {

template <typename Base>
Base MakeBase(const std::vector<std::pair<double, double>>& points) {
    Base base;
    for (const auto& [x, y] : points) {
        auto* point = base.add_base_polygon();
        point->set_x(x);
        point->set_y(y);
    }
    return base;
}

std::vector<std::pair<double, double>> Circle(const int count) {
    std::vector<std::pair<double, double>> points;
    for (int i = 0; i < count; ++i) {
        const double angle = glm::two_pi<double>() * i / count;
        points.emplace_back(std::cos(angle), std::sin(angle));
    }
    return points;
}

const std::vector<std::pair<double, double>> kTriangle {{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}};

TEST(PolygonExtractorTest, ExtractsTriangleFromBaseMoving) {
    const auto polygon = PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>(kTriangle), true);

    ASSERT_EQ(polygon.size(), 3U);
    EXPECT_EQ(polygon[0], glm::vec2(0.0F, 0.0F));
    EXPECT_EQ(polygon[1], glm::vec2(1.0F, 0.0F));
    EXPECT_EQ(polygon[2], glm::vec2(0.0F, 1.0F));
}

TEST(PolygonExtractorTest, ExtractsTriangleFromBaseStationary) {
    const auto polygon = PolygonExtractor::ExtractFromBaseStationary(MakeBase<osi3::BaseStationary>(kTriangle), true);

    ASSERT_EQ(polygon.size(), 3U);
    EXPECT_EQ(polygon[2], glm::vec2(0.0F, 1.0F));
}

TEST(PolygonExtractorTest, ExtractsQuadrilateral) {
    const auto polygon = PolygonExtractor::ExtractFromBaseStationary(MakeBase<osi3::BaseStationary>({{0.0, 0.0}, {2.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}}), true);

    ASSERT_EQ(polygon.size(), 4U);
    EXPECT_EQ(polygon[3], glm::vec2(0.0F, 2.0F));
}

TEST(PolygonExtractorTest, EmptyPolygonGivesNothing) {
    EXPECT_TRUE(PolygonExtractor::ExtractFromBaseMoving(osi3::BaseMoving {}, true).empty());
    EXPECT_TRUE(PolygonExtractor::ExtractFromBaseStationary(osi3::BaseStationary {}, true).empty());
}

TEST(PolygonExtractorTest, FewerThanThreePointsGiveNothing) {
    EXPECT_TRUE(PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>({{0.0, 0.0}}), true).empty());
    EXPECT_TRUE(PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>({{0.0, 0.0}, {1.0, 0.0}}), true).empty());
    EXPECT_TRUE(PolygonExtractor::ExtractFromBaseStationary(MakeBase<osi3::BaseStationary>({{0.0, 0.0}, {1.0, 0.0}}), true).empty());
}

TEST(PolygonExtractorTest, ExplicitlyClosedPolygonIsTolerated) {
    const auto polygon = PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>({{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}, {0.0, 0.0}}), true);

    EXPECT_EQ(polygon.size(), 4U);
}

TEST(PolygonExtractorTest, OpenPolygonWithoutClosingRequirement) {
    EXPECT_EQ(PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>(kTriangle), false).size(), 3U);
    EXPECT_EQ(PolygonExtractor::ExtractFromBaseStationary(MakeBase<osi3::BaseStationary>(kTriangle), false).size(), 3U);
}

TEST(PolygonExtractorTest, NegativeCoordinates) {
    const auto polygon = PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>({{-1.0, -1.0}, {1.0, -1.0}, {0.0, 1.0}}), true);

    ASSERT_EQ(polygon.size(), 3U);
    EXPECT_EQ(polygon[0], glm::vec2(-1.0F, -1.0F));
}

TEST(PolygonExtractorTest, LargePolygon) { EXPECT_EQ(PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>(Circle(100)), true).size(), 100U); }

TEST(PolygonExtractorTest, KeepsFloatPrecision) {
    const auto polygon =
        PolygonExtractor::ExtractFromBaseStationary(MakeBase<osi3::BaseStationary>({{0.123456789, 0.987654321}, {1.111111111, 2.222222222}, {3.333333333, 4.444444444}}), true);

    ASSERT_EQ(polygon.size(), 3U);
    EXPECT_NEAR(polygon[0].x, 0.123456789F, 1e-6F);
    EXPECT_NEAR(polygon[0].y, 0.987654321F, 1e-6F);
}

TEST(PolygonExtractorTest, CollinearPointsAreExtracted) {
    // The validity check is basic; degenerate shapes are handled by the extrusion.
    EXPECT_EQ(PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>({{0.0, 0.0}, {1.0, 0.0}, {2.0, 0.0}}), true).size(), 3U);
}

TEST(PolygonExtractorTest, NonFinitePointsGiveNothing) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(PolygonExtractor::ExtractFromBaseMoving(MakeBase<osi3::BaseMoving>({{0.0, 0.0}, {1.0, nan}, {0.0, 1.0}}), true).empty());
}

TEST(PolygonExtractorTest, ValidPolygonsNeedThreePoints) {
    for (const bool close : {true, false}) {
        EXPECT_FALSE(PolygonExtractor::IsValidPolygon({}, close));
        EXPECT_FALSE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}}, close));
        EXPECT_FALSE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1.0F, 1.0F}}, close));
        EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1.0F, 0.0F}, {0.5F, 1.0F}}, close));
        EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}, close));
        EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{-1.0F, -1.0F}, {1.0F, -1.0F}, {0.0F, 1.0F}}, close));
    }
}

TEST(PolygonExtractorTest, ValidityIsLenient) {
    EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {0.0F, 0.0F}}, true));    // explicitly closed
    EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {1e-7F, 1e-7F}}, true));  // nearly closed
    EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {0.001F, 0.0F}, {0.0F, 0.001F}}, true));              // very small
    EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1000000.0F, 0.0F}, {0.0F, 1000000.0F}}, true));      // very large
    EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {0.0F, 0.0F}, {0.0F, 0.0F}}, true));                  // all identical
    EXPECT_TRUE(PolygonExtractor::IsValidPolygon({{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 0.0F}}, true));                  // two identical
}

}  // namespace
}  // namespace vecosim::assets
