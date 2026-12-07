// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/culling/instance_clusters.h"

#include <cmath>
#include <limits>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

const glm::vec3 kUnitMin {-0.5F};
const glm::vec3 kUnitMax {0.5F};

glm::mat4 At(const float x, const float z) { return glm::translate(glm::mat4(1.0F), glm::vec3 {x, 0.0F, z}); }

/// A camera at the origin looking down the negative z axis.
Frustum LookingForward() {
    const auto projection = glm::perspective(glm::radians(45.0F), 1.0F, 0.1F, 100.0F);
    const auto view = glm::lookAt(glm::vec3 {0.0F}, glm::vec3 {0.0F, 0.0F, -1.0F}, glm::vec3 {0.0F, 1.0F, 0.0F});
    return Frustum {projection * view};
}

// ---------------------------------------------------------------------------
// TransformAabbTest
// ---------------------------------------------------------------------------

TEST(TransformAabbTest, TranslatesTheBox) {
    const auto [min, max] = TransformAabb(kUnitMin, kUnitMax, At(10.0F, -3.0F));
    EXPECT_EQ(min, glm::vec3(9.5F, -0.5F, -3.5F));
    EXPECT_EQ(max, glm::vec3(10.5F, 0.5F, -2.5F));
}

TEST(TransformAabbTest, EnclosesARotatedBox) {
    const auto rotation = glm::rotate(glm::mat4(1.0F), glm::radians(45.0F), glm::vec3 {0.0F, 1.0F, 0.0F});
    const auto [min, max] = TransformAabb(kUnitMin, kUnitMax, rotation);
    const float half_diagonal = std::sqrt(0.5F);
    EXPECT_NEAR(max.x, half_diagonal, 1e-5F);
    EXPECT_NEAR(min.z, -half_diagonal, 1e-5F);
    EXPECT_NEAR(max.y, 0.5F, 1e-5F);
}

// ---------------------------------------------------------------------------
// ClusterInstancesTest
// ---------------------------------------------------------------------------

TEST(ClusterInstancesTest, ReturnsNothingForNoInstances) {
    const auto result = ClusterInstances({}, kUnitMin, kUnitMax, 10.0F);
    EXPECT_TRUE(result.transforms.empty());
    EXPECT_TRUE(result.clusters.empty());
}

TEST(ClusterInstancesTest, PutsInstancesOfOneCellIntoOneCluster) {
    const auto result = ClusterInstances({At(1.0F, 1.0F), At(2.0F, 3.0F), At(8.0F, 8.0F)}, kUnitMin, kUnitMax, 10.0F);
    ASSERT_EQ(result.clusters.size(), 1U);
    EXPECT_EQ(result.clusters[0].first_instance, 0U);
    EXPECT_EQ(result.clusters[0].instance_count, 3U);
    EXPECT_EQ(result.clusters[0].aabb_min, glm::vec3(0.5F, -0.5F, 0.5F));
    EXPECT_EQ(result.clusters[0].aabb_max, glm::vec3(8.5F, 0.5F, 8.5F));
}

TEST(ClusterInstancesTest, GroupsInterleavedInstancesByCell) {
    const auto result = ClusterInstances({At(5.0F, 5.0F), At(105.0F, 5.0F), At(6.0F, 6.0F), At(106.0F, 6.0F)}, kUnitMin, kUnitMax, 10.0F);
    ASSERT_EQ(result.clusters.size(), 2U);
    EXPECT_EQ(result.clusters[0].first_instance, 0U);
    EXPECT_EQ(result.clusters[0].instance_count, 2U);
    EXPECT_EQ(result.clusters[1].first_instance, 2U);
    EXPECT_EQ(result.clusters[1].instance_count, 2U);

    // The transforms are reordered to match, keeping their order within a cell.
    ASSERT_EQ(result.transforms.size(), 4U);
    EXPECT_EQ(result.transforms[0], At(5.0F, 5.0F));
    EXPECT_EQ(result.transforms[1], At(6.0F, 6.0F));
    EXPECT_EQ(result.transforms[2], At(105.0F, 5.0F));
    EXPECT_EQ(result.transforms[3], At(106.0F, 6.0F));
}

TEST(ClusterInstancesTest, PartitionsTheGroundPlaneOnly) {
    const auto stacked = glm::translate(glm::mat4(1.0F), glm::vec3 {1.0F, 500.0F, 1.0F});
    const auto result = ClusterInstances({At(1.0F, 1.0F), stacked}, kUnitMin, kUnitMax, 10.0F);
    EXPECT_EQ(result.clusters.size(), 1U);
}

TEST(ClusterInstancesTest, SeparatesNegativeFromPositiveCoordinates) {
    const auto result = ClusterInstances({At(-1.0F, 1.0F), At(1.0F, 1.0F)}, kUnitMin, kUnitMax, 10.0F);
    EXPECT_EQ(result.clusters.size(), 2U);
}

TEST(ClusterInstancesTest, KeepsAllInstancesTogetherWithoutAValidCellSize) {
    const std::vector<glm::mat4> transforms {At(0.0F, 0.0F), At(1000.0F, 1000.0F)};
    EXPECT_EQ(ClusterInstances(transforms, kUnitMin, kUnitMax, 0.0F).clusters.size(), 1U);
    EXPECT_EQ(ClusterInstances(transforms, kUnitMin, kUnitMax, -5.0F).clusters.size(), 1U);
    EXPECT_EQ(ClusterInstances(transforms, kUnitMin, kUnitMax, std::numeric_limits<float>::quiet_NaN()).clusters.size(), 1U);
}

TEST(ClusterInstancesTest, KeepsANonFiniteInstanceInAnUnboundedClusterOfItsOwn) {
    auto broken = At(1.0F, 1.0F);
    broken[3][0] = std::numeric_limits<float>::quiet_NaN();
    const auto result = ClusterInstances({broken, At(2.0F, 2.0F)}, kUnitMin, kUnitMax, 10.0F);
    ASSERT_EQ(result.clusters.size(), 2U);
    EXPECT_EQ(result.clusters[0].aabb_min, glm::vec3(1.5F, -0.5F, 1.5F));
    EXPECT_TRUE(std::isnan(result.clusters[1].aabb_min.x));
    EXPECT_TRUE(std::isnan(result.clusters[1].aabb_max.x));
}

TEST(ClusterInstancesTest, ClampsHugeCoordinatesWithoutOverflow) {
    const auto result = ClusterInstances({At(3.0e38F, 0.0F), At(-3.0e38F, 0.0F)}, kUnitMin, kUnitMax, 1.0e-6F);
    EXPECT_EQ(result.clusters.size(), 2U);
}

// ---------------------------------------------------------------------------
// VisibleInstanceRangesTest
// ---------------------------------------------------------------------------

InstanceCluster ClusterAt(const std::uint32_t first, const std::uint32_t count, const glm::vec3& center) {
    return {first, count, center - glm::vec3 {1.0F}, center + glm::vec3 {1.0F}};
}

TEST(VisibleInstanceRangesTest, SelectsNothingWithoutClusters) { EXPECT_TRUE(VisibleInstanceRanges({}, LookingForward()).empty()); }

TEST(VisibleInstanceRangesTest, SkipsClustersBehindTheCamera) {
    const std::vector<InstanceCluster> clusters {ClusterAt(0, 3, {0.0F, 0.0F, 10.0F}), ClusterAt(3, 2, {0.0F, 0.0F, -10.0F}), ClusterAt(5, 4, {0.0F, 0.0F, 20.0F})};
    const auto ranges = VisibleInstanceRanges(clusters, LookingForward());
    ASSERT_EQ(ranges.size(), 1U);
    EXPECT_EQ(ranges[0], (InstanceRange {3, 2}));
}

TEST(VisibleInstanceRangesTest, MergesAdjacentVisibleClusters) {
    const std::vector<InstanceCluster> clusters {ClusterAt(0, 3, {0.0F, 0.0F, -10.0F}), ClusterAt(3, 2, {0.0F, 0.0F, -20.0F}), ClusterAt(5, 1, {0.0F, 0.0F, 10.0F}),
                                                 ClusterAt(6, 4, {0.0F, 0.0F, -30.0F})};
    const auto ranges = VisibleInstanceRanges(clusters, LookingForward());
    ASSERT_EQ(ranges.size(), 2U);
    EXPECT_EQ(ranges[0], (InstanceRange {0, 5}));
    EXPECT_EQ(ranges[1], (InstanceRange {6, 4}));
}

TEST(VisibleInstanceRangesTest, AlwaysSelectsAnUnboundedCluster) {
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<InstanceCluster> clusters {{0, 1, glm::vec3(nan), glm::vec3(nan)}};
    const auto ranges = VisibleInstanceRanges(clusters, LookingForward());
    ASSERT_EQ(ranges.size(), 1U);
    EXPECT_EQ(ranges[0], (InstanceRange {0, 1}));
}

// The end to end case the clustering exists for: grass scattered all around the camera used to be one
// batch whose bounding box always intersected the frustum, so all of it was drawn.
TEST(VisibleInstanceRangesTest, DrawsOnlyTheScatteredInstancesInView) {
    std::vector<glm::mat4> transforms;
    for (int x = -200; x < 200; x += 4) {
        for (int z = -200; z < 200; z += 4) {
            transforms.push_back(At(static_cast<float>(x), static_cast<float>(z)));
        }
    }
    const auto total = transforms.size();
    const auto clustered = ClusterInstances(std::move(transforms), kUnitMin, kUnitMax, kDefaultInstanceClusterCellSize);
    const auto ranges = VisibleInstanceRanges(clustered.clusters, LookingForward());

    std::size_t drawn = 0;
    for (const auto& range : ranges) {
        drawn += range.instance_count;
    }
    EXPECT_GT(drawn, 0U);
    EXPECT_LT(drawn, total / 4);
}

}  // namespace
}  // namespace vecosim::render
