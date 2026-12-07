// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/scene_visibility.h"

#include <gtest/gtest.h>

namespace vecosim::visualization {
namespace {

SceneVisibility AllShown() {
    SceneVisibility all;
    all.stationary_environment = true;
    all.lanes = true;
    all.lane_boundaries = true;
    all.stationary_objects = true;
    all.moving_objects = true;
    all.coordinate_systems = true;
    all.short_information = true;
    all.bounding_boxes = true;
    all.environmental_effects = true;
    return all;
}

TEST(DrawnVisibilityTest, KeepsTheChosenElementsWhileTheGroundTruthStreamIsShown) {
    EXPECT_EQ(DrawnVisibility(AllShown(), true), AllShown());
    EXPECT_EQ(DrawnVisibility(SceneVisibility {}, true), SceneVisibility {});
}

TEST(DrawnVisibilityTest, DrawsNothingOfTheGroundTruthWhileItsStreamIsHidden) {
    const SceneVisibility drawn = DrawnVisibility(AllShown(), false);
    EXPECT_FALSE(drawn.stationary_environment);
    EXPECT_FALSE(drawn.lanes);
    EXPECT_FALSE(drawn.lane_boundaries);
    EXPECT_FALSE(drawn.stationary_objects);
    EXPECT_FALSE(drawn.moving_objects);
    EXPECT_FALSE(drawn.coordinate_systems);
    EXPECT_FALSE(drawn.short_information);
    EXPECT_FALSE(drawn.bounding_boxes);
    EXPECT_FALSE(drawn.environmental_effects);
}

}  // namespace
}  // namespace vecosim::visualization
