// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/gpu_box.h"

#include <cmath>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-6F;
constexpr std::size_t kVerticesPerTriangle = 3;

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
};

std::vector<Vertex> Vertices() {
    const std::vector<float> data = UnitBoxVertexData();
    std::vector<Vertex> vertices;
    for (std::size_t i = 0; i + kUnitBoxFloatsPerVertex <= data.size(); i += kUnitBoxFloatsPerVertex) {
        vertices.push_back({{data[i], data[i + 1], data[i + 2]}, {data[i + 3], data[i + 4], data[i + 5]}});
    }
    return vertices;
}

TEST(GpuBoxGeometryTest, HasTwoTrianglesPerFace) {
    EXPECT_EQ(UnitBoxVertexData().size(), 36U * kUnitBoxFloatsPerVertex);
    EXPECT_EQ(Vertices().size(), 36U);
}

TEST(GpuBoxGeometryTest, IsAUnitCubeCenteredAtTheOrigin) {
    for (const auto& vertex : Vertices()) {
        for (int axis = 0; axis < 3; ++axis) {
            EXPECT_NEAR(std::abs(vertex.position[axis]), 0.5F, kTolerance);
        }
    }
}

TEST(GpuBoxGeometryTest, NormalsPointOutwardAndLieOnTheirFace) {
    for (const auto& vertex : Vertices()) {
        EXPECT_NEAR(glm::length(vertex.normal), 1.0F, kTolerance);
        EXPECT_NEAR(glm::dot(vertex.position, vertex.normal), 0.5F, kTolerance);
    }
}

// Front faces are counter-clockwise seen from outside, as for the glTF models, so back-face culling would keep them.
TEST(GpuBoxGeometryTest, TrianglesAreCounterClockwiseFromOutside) {
    const auto vertices = Vertices();
    for (std::size_t i = 0; i < vertices.size(); i += kVerticesPerTriangle) {
        const glm::vec3 winding_normal = glm::cross(vertices[i + 1].position - vertices[i].position, vertices[i + 2].position - vertices[i].position);
        EXPECT_GT(glm::dot(winding_normal, vertices[i].normal), 0.0F) << "triangle " << i / kVerticesPerTriangle;
    }
}

TEST(GpuBoxMaterialTest, IsADiffuseDoubleSidedMaterialOfTheGivenColor) {
    const glm::vec4 color {0.2F, 0.4F, 0.6F, 1.0F};

    const MaterialParameters material = DefaultBoxMaterial(color);

    EXPECT_EQ(material.base_color_factor, color);
    EXPECT_FLOAT_EQ(material.metallic_factor, 0.0F);
    EXPECT_FLOAT_EQ(material.roughness_factor, 1.0F);
    EXPECT_TRUE(material.double_sided);
    EXPECT_EQ(material.alpha_mode, AlphaMode::kOpaque);
    EXPECT_FALSE(material.base_color.HasImage());
}

TEST(GpuBoxMaterialTest, IsBlendedForATranslucentColor) {
    const glm::vec4 color {1.0F, 0.0F, 0.0F, 0.5F};

    EXPECT_EQ(DefaultBoxMaterial(color).alpha_mode, AlphaMode::kBlend);
    EXPECT_EQ(DefaultBoxMaterial(color).base_color_factor, color);
}

TEST(GpuBoxPassTest, TranslucentBoxesAreDrawnInTheTransparencyPass) {
    EXPECT_EQ(BoxAlphaPass({1.0F, 0.0F, 0.0F, 1.0F}), AlphaPass::kOpaque);
    EXPECT_EQ(BoxAlphaPass({1.0F, 0.0F, 0.0F, 0.5F}), AlphaPass::kBlend);
    EXPECT_EQ(BoxAlphaPass({1.0F, 0.0F, 0.0F, 0.0F}), AlphaPass::kBlend);
}

}  // namespace
}  // namespace vecosim::render
