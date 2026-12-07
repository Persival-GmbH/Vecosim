// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "scene/scene_builder.h"

#include <gtest/gtest.h>

namespace vecosim::scene {
namespace {

void AddVehicle(osi3::GroundTruth& ground_truth, const double x) {
    auto* base = ground_truth.add_moving_object()->mutable_base();
    base->mutable_position()->set_x(x);
    base->mutable_dimension()->set_length(4.0);
    base->mutable_dimension()->set_width(2.0);
    base->mutable_dimension()->set_height(1.5);
}

TEST(SceneBuilderTest, BoundsContainAllObjects) {
    osi3::GroundTruth ground_truth;
    AddVehicle(ground_truth, 0.0);
    AddVehicle(ground_truth, 100.0);

    const auto bounds = ObjectBounds(ground_truth);

    ASSERT_TRUE(bounds);
    EXPECT_LT(bounds->min.x, -2.0F);
    EXPECT_GT(bounds->max.x, 102.0F);
}

TEST(SceneBuilderTest, BoundsIncludeStationaryObjectsWithoutDimension) {
    osi3::GroundTruth ground_truth;
    ground_truth.add_stationary_object()->mutable_base()->mutable_position()->set_y(-50.0);

    const auto bounds = ObjectBounds(ground_truth);

    ASSERT_TRUE(bounds);
    EXPECT_LT(bounds->min.y, -50.0F);
    EXPECT_GT(bounds->max.y, -50.0F);
}

TEST(SceneBuilderTest, HasNoBoundsWithoutObjects) { EXPECT_FALSE(ObjectBounds(osi3::GroundTruth())); }

}  // namespace
}  // namespace vecosim::scene
