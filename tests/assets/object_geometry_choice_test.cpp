// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/object_geometry_choice.h"

#include <gtest/gtest.h>

namespace vecosim::assets {
namespace {

constexpr float kTolerance = 1e-5F;

TEST(ObjectGeometryChoiceTest, PrefersTheAsset) {
    EXPECT_EQ(ChooseObjectGeometry(true, true), ObjectGeometry::kAsset);
    EXPECT_EQ(ChooseObjectGeometry(true, false), ObjectGeometry::kAsset);
}

TEST(ObjectGeometryChoiceTest, FallsBackToTheBasePolygon) { EXPECT_EQ(ChooseObjectGeometry(false, true), ObjectGeometry::kBasePolygon); }

TEST(ObjectGeometryChoiceTest, FallsBackToTheDefaultBox) { EXPECT_EQ(ChooseObjectGeometry(false, false), ObjectGeometry::kDefaultBox); }

TEST(ObjectGeometryChoiceTest, ExtrusionHeightTakesThePositiveHeight) {
    osi3::Dimension3d dimension;
    dimension.set_height(2.5);
    EXPECT_FLOAT_EQ(ExtrusionHeight(dimension), 2.5F);
}

TEST(ObjectGeometryChoiceTest, ExtrusionHeightDefaultsToOneMeter) {
    osi3::Dimension3d dimension;
    EXPECT_FLOAT_EQ(ExtrusionHeight(dimension), kDefaultExtrusionHeight);
    dimension.set_height(-1.0);
    EXPECT_FLOAT_EQ(ExtrusionHeight(dimension), kDefaultExtrusionHeight);
    dimension.set_height(1.0e300);  // not representable as float
    EXPECT_FLOAT_EQ(ExtrusionHeight(dimension), kDefaultExtrusionHeight);
}

TEST(ObjectGeometryChoiceTest, DefaultBoxTakesTheStatedDimensionsInOsiAxes) {
    osi3::Dimension3d dimension;
    dimension.set_length(4.0);
    dimension.set_width(2.0);
    dimension.set_height(1.5);

    const auto size = DefaultBoxSize(dimension);

    EXPECT_NEAR(size.x, 4.0F, kTolerance);
    EXPECT_NEAR(size.y, 2.0F, kTolerance);
    EXPECT_NEAR(size.z, 1.5F, kTolerance);
}

// An object without a stated size still has to be visible, so a missing dimension becomes one meter rather than zero.
TEST(ObjectGeometryChoiceTest, DefaultBoxSubstitutesOneMeterPerMissingAxis) {
    osi3::Dimension3d dimension;
    EXPECT_EQ(DefaultBoxSize(dimension), glm::vec3(1.0F));

    dimension.set_length(4.0);
    const auto size = DefaultBoxSize(dimension);
    EXPECT_NEAR(size.x, 4.0F, kTolerance);
    EXPECT_NEAR(size.y, 1.0F, kTolerance) << "Only the stated axis is taken from the message";
    EXPECT_NEAR(size.z, 1.0F, kTolerance);
}

TEST(ObjectGeometryChoiceTest, AssetBoundsKeepTheOsiAxes) {
    AssetBoundingBox declared;
    declared.x = {-1.0, 2.0};
    declared.y = {-3.0, 4.0};
    declared.z = {0.0, 6.0};

    const auto bounds = AssetBounds(declared);

    EXPECT_EQ(bounds.min, glm::vec3(-1.0F, -3.0F, 0.0F));
    EXPECT_EQ(bounds.max, glm::vec3(2.0F, 4.0F, 6.0F));
}

TEST(ObjectGeometryChoiceTest, AssetBoundsOrderSwappedCorners) {
    AssetBoundingBox declared;
    declared.x = {2.0, -1.0};

    const auto bounds = AssetBounds(declared);

    EXPECT_EQ(bounds.min.x, -1.0F);
    EXPECT_EQ(bounds.max.x, 2.0F);
}

TEST(ObjectGeometryChoiceTest, EmptyAssetBoundsStayAtTheOrigin) {
    const auto bounds = AssetBounds(AssetBoundingBox {});

    EXPECT_EQ(bounds.min, glm::vec3(0.0F));
    EXPECT_EQ(bounds.max, glm::vec3(0.0F));
}

}  // namespace
}  // namespace vecosim::assets
