// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/joint_packing.h"

#include <vector>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

TEST(JointPackingTest, EmptyFrameKeepsOneIdentityMatrix) {
    const PackedJointMatrices packed = PackJointMatrices({});

    ASSERT_EQ(packed.matrices.size(), 1U);
    EXPECT_EQ(packed.matrices[0], glm::mat4(1.0F));
    EXPECT_TRUE(packed.offsets.empty());
}

TEST(JointPackingTest, PacksTheRequestsOneAfterAnother) {
    const std::vector<glm::mat4> first {glm::mat4(2.0F), glm::mat4(3.0F)};
    const std::vector<glm::mat4> second {glm::mat4(4.0F), glm::mat4(5.0F), glm::mat4(6.0F)};

    const PackedJointMatrices packed = PackJointMatrices({{&first, 2}, {nullptr, 0}, {&second, 2}});

    EXPECT_EQ(packed.offsets, (std::vector<int> {1, -1, 3}));
    ASSERT_EQ(packed.matrices.size(), 5U);
    EXPECT_EQ(packed.matrices[1], glm::mat4(2.0F));
    EXPECT_EQ(packed.matrices[3], glm::mat4(4.0F));
    EXPECT_EQ(packed.matrices[4], glm::mat4(5.0F));  // only the joints of the model are packed
}

TEST(JointPackingTest, TooFewMatricesOrNoJointsAreNotPacked) {
    const std::vector<glm::mat4> matrices {glm::mat4(2.0F)};

    const PackedJointMatrices packed = PackJointMatrices({{&matrices, 2}, {&matrices, 0}});

    EXPECT_EQ(packed.offsets, (std::vector<int> {-1, -1}));
    EXPECT_EQ(packed.matrices.size(), 1U);
}

TEST(JointPackingTest, RequestsBeyondTheLimitAreNotPacked) {
    const std::vector<glm::mat4> matrices(3, glm::mat4(2.0F));

    const PackedJointMatrices packed = PackJointMatrices({{&matrices, 3}, {&matrices, 3}, {&matrices, 1}}, 5);

    EXPECT_EQ(packed.offsets, (std::vector<int> {1, -1, 4}));
    EXPECT_EQ(packed.matrices.size(), 5U);
}

}  // namespace
}  // namespace vecosim::render
