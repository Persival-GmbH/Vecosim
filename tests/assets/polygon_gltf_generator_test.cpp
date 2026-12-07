// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/polygon_gltf_generator.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

#include "assets/accessor_reader.h"
#include "assets/gltf_bounds.h"

namespace vecosim::assets {
namespace {

std::vector<glm::vec2> Triangle() { return {{0.0F, 0.0F}, {1.0F, 0.0F}, {0.5F, 1.0F}}; }

std::vector<glm::vec2> Square() { return {{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}; }

std::vector<glm::vec2> RegularPolygon(const int sides) {
    std::vector<glm::vec2> polygon;
    for (int i = 0; i < sides; ++i) {
        const auto angle = static_cast<float>(glm::two_pi<double>() * i / sides);
        polygon.emplace_back(std::cos(angle), std::sin(angle));
    }
    return polygon;
}

/// Vertices: top and bottom face (one per point) plus four per side wall.
std::size_t ExpectedVertices(const std::size_t points) { return points + points + 4 * points; }

/// Indices: two faces of (points - 2) triangles plus two triangles per side wall.
std::size_t ExpectedIndices(const std::size_t points) { return std::size_t {6} * (points - 2) + std::size_t {6} * points; }

void VerifyBasicStructure(const std::optional<tinygltf::Model>& model) {
    ASSERT_TRUE(model.has_value());
    EXPECT_EQ(model->buffers.size(), 1U);
    EXPECT_EQ(model->bufferViews.size(), 3U);
    EXPECT_EQ(model->accessors.size(), 3U);
    EXPECT_EQ(model->materials.size(), 1U);
    EXPECT_EQ(model->meshes.size(), 1U);
    EXPECT_EQ(model->nodes.size(), 1U);
    EXPECT_EQ(model->scenes.size(), 1U);
    EXPECT_EQ(model->defaultScene, 0);
}

std::vector<glm::vec3> Vec3Values(const tinygltf::Model& model, const int accessor_index) {
    const auto& accessor = model.accessors[static_cast<std::size_t>(accessor_index)];
    std::vector<glm::vec3> values;
    for (std::size_t i = 0; i < accessor.count; ++i) {
        values.push_back(accessor_reader::ReadVec3(model, accessor, i).value());
    }
    return values;
}

TEST(PolygonGltfGeneratorTest, BasicStructureForVariousPolygons) {
    VerifyBasicStructure(PolygonGltfGenerator::Generate(Triangle(), 2.0F));
    VerifyBasicStructure(PolygonGltfGenerator::Generate(Square(), 2.0F));
    VerifyBasicStructure(PolygonGltfGenerator::Generate(RegularPolygon(5), 3.0F));
    VerifyBasicStructure(PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {2.0F, 0.5F}, {3.0F, 2.0F}, {1.5F, 3.0F}, {-0.5F, 2.0F}}, 2.5F));
    VerifyBasicStructure(PolygonGltfGenerator::Generate({{-1.0F, -1.0F}, {1.0F, -1.0F}, {1.0F, 1.0F}, {-1.0F, 1.0F}}, 2.0F));
    VerifyBasicStructure(PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {0.001F, 0.0F}, {0.0005F, 0.001F}}, 0.002F));
    VerifyBasicStructure(PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {1000.0F, 0.0F}, {1000.0F, 1000.0F}, {0.0F, 1000.0F}}, 500.0F));
}

TEST(PolygonGltfGeneratorTest, ExtremeHeightsStillGenerate) {
    for (const float height : {0.0F, -2.0F, 0.5F, 100.0F}) {
        VerifyBasicStructure(PolygonGltfGenerator::Generate(Triangle(), height));
    }
}

TEST(PolygonGltfGeneratorTest, VertexAndIndexCounts) {
    for (const int sides : {3, 4, 5, 6, 8, 50}) {
        SCOPED_TRACE(sides);
        const auto model = PolygonGltfGenerator::Generate(RegularPolygon(sides), 2.0F);
        ASSERT_TRUE(model.has_value());
        EXPECT_EQ(model->accessors[0].count, ExpectedVertices(static_cast<std::size_t>(sides)));
        EXPECT_EQ(model->accessors[1].count, model->accessors[0].count);
        EXPECT_EQ(model->accessors[2].count, ExpectedIndices(static_cast<std::size_t>(sides)));
    }
}

TEST(PolygonGltfGeneratorTest, BufferViewsAreConsecutive) {
    const auto model = PolygonGltfGenerator::Generate(Triangle(), 2.0F);
    ASSERT_TRUE(model.has_value());

    EXPECT_EQ(model->bufferViews[0].target, TINYGLTF_TARGET_ARRAY_BUFFER);
    EXPECT_EQ(model->bufferViews[1].target, TINYGLTF_TARGET_ARRAY_BUFFER);
    EXPECT_EQ(model->bufferViews[2].target, TINYGLTF_TARGET_ELEMENT_ARRAY_BUFFER);
    EXPECT_EQ(model->bufferViews[0].byteOffset, 0U);
    EXPECT_EQ(model->bufferViews[1].byteOffset, model->bufferViews[0].byteLength);
    EXPECT_EQ(model->bufferViews[2].byteOffset, model->bufferViews[1].byteOffset + model->bufferViews[1].byteLength);
    EXPECT_EQ(model->buffers[0].data.size(), model->bufferViews[2].byteOffset + model->bufferViews[2].byteLength);
    for (const auto& view : model->bufferViews) {
        EXPECT_EQ(view.buffer, 0);
        EXPECT_GT(view.byteLength, 0U);
    }
}

TEST(PolygonGltfGeneratorTest, AccessorsAreConfigured) {
    const auto model = PolygonGltfGenerator::Generate(Triangle(), 2.0F);
    ASSERT_TRUE(model.has_value());

    EXPECT_EQ(model->accessors[0].type, TINYGLTF_TYPE_VEC3);
    EXPECT_EQ(model->accessors[0].componentType, TINYGLTF_COMPONENT_TYPE_FLOAT);
    EXPECT_EQ(model->accessors[0].bufferView, 0);
    EXPECT_EQ(model->accessors[1].type, TINYGLTF_TYPE_VEC3);
    EXPECT_EQ(model->accessors[1].bufferView, 1);
    EXPECT_EQ(model->accessors[2].type, TINYGLTF_TYPE_SCALAR);
    EXPECT_EQ(model->accessors[2].componentType, TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT);
    EXPECT_EQ(model->accessors[2].bufferView, 2);
}

TEST(PolygonGltfGeneratorTest, PositionBoundsAreExact) {
    // glTF requires the exact bounds of POSITION accessors.
    const auto model = PolygonGltfGenerator::Generate(Triangle(), 2.0F);
    ASSERT_TRUE(model.has_value());

    const auto& positions = model->accessors[0];
    EXPECT_EQ(positions.minValues, (std::vector<double> {0.0, -1.0, -1.0}));
    EXPECT_EQ(positions.maxValues, (std::vector<double> {1.0, 1.0, 0.0}));
}

TEST(PolygonGltfGeneratorTest, MaterialIsDoubleSidedRoughWhite) {
    const auto model = PolygonGltfGenerator::Generate(Square(), 2.0F);
    ASSERT_TRUE(model.has_value());

    const auto& material = model->materials[0];
    EXPECT_TRUE(material.doubleSided);
    EXPECT_EQ(material.pbrMetallicRoughness.baseColorFactor, (std::vector<double> {1.0, 1.0, 1.0, 1.0}));
    EXPECT_DOUBLE_EQ(material.pbrMetallicRoughness.metallicFactor, 0.0);
    EXPECT_DOUBLE_EQ(material.pbrMetallicRoughness.roughnessFactor, 1.0);
}

TEST(PolygonGltfGeneratorTest, MeshNodeAndSceneAreLinked) {
    const auto model = PolygonGltfGenerator::Generate(Square(), 2.0F);
    ASSERT_TRUE(model.has_value());

    const auto& primitive = model->meshes[0].primitives[0];
    EXPECT_EQ(primitive.mode, TINYGLTF_MODE_TRIANGLES);
    EXPECT_EQ(primitive.attributes.at("POSITION"), 0);
    EXPECT_EQ(primitive.attributes.at("NORMAL"), 1);
    EXPECT_EQ(primitive.indices, 2);
    EXPECT_EQ(primitive.material, 0);
    EXPECT_EQ(model->nodes[0].mesh, 0);
    EXPECT_EQ(model->scenes[0].nodes, (std::vector<int> {0}));
}

TEST(PolygonGltfGeneratorTest, OsiPointsMapToTheGltfFrameCenteredVertically) {
    // OSI (x, y) -> glTF (x, +-height / 2, -y)
    const auto model = PolygonGltfGenerator::Generate({{1.0F, 2.0F}, {3.0F, 2.0F}, {3.0F, 4.0F}}, 10.0F);
    ASSERT_TRUE(model.has_value());

    const auto positions = Vec3Values(*model, 0);
    EXPECT_EQ(positions[0], glm::vec3(1.0F, 5.0F, -2.0F));   // top face
    EXPECT_EQ(positions[3], glm::vec3(1.0F, -5.0F, -2.0F));  // bottom face
    const auto bounds = ComputeSceneBounds(*model);
    ASSERT_TRUE(bounds.has_value());
    const auto osi_bounds = GltfToOsi(*bounds);
    EXPECT_EQ(osi_bounds.min, glm::vec3(1.0F, 2.0F, -5.0F));
    EXPECT_EQ(osi_bounds.max, glm::vec3(3.0F, 4.0F, 5.0F));
}

TEST(PolygonGltfGeneratorTest, WallNormalsPointOutwardsForCounterClockwisePolygons) {
    const auto model = PolygonGltfGenerator::Generate(Square(), 2.0F);
    ASSERT_TRUE(model.has_value());

    const auto normals = Vec3Values(*model, 1);
    // First wall: edge (0,0) -> (1,0), outward OSI normal (0,-1) -> glTF (0, 0, 1).
    const std::size_t first_wall = 8;
    EXPECT_EQ(normals[first_wall], glm::vec3(0.0F, 0.0F, 1.0F));
    EXPECT_EQ(normals[0], glm::vec3(0.0F, 1.0F, 0.0F));   // top face
    EXPECT_EQ(normals[4], glm::vec3(0.0F, -1.0F, 0.0F));  // bottom face
}

TEST(PolygonGltfGeneratorTest, ClockwisePolygonsAreReversed) {
    const auto clockwise = PolygonGltfGenerator::Generate({{0.0F, 1.0F}, {1.0F, 1.0F}, {1.0F, 0.0F}, {0.0F, 0.0F}}, 2.0F);
    ASSERT_TRUE(clockwise.has_value());

    // Same outward normals as the counter-clockwise square: every wall normal points away from the center.
    const auto positions = Vec3Values(*clockwise, 0);
    const auto normals = Vec3Values(*clockwise, 1);
    const glm::vec3 center(0.5F, 0.0F, -0.5F);
    for (std::size_t vertex = 8; vertex < normals.size(); ++vertex) {
        EXPECT_GT(glm::dot(normals[vertex], positions[vertex] - center), 0.0F) << vertex;
    }
}

TEST(PolygonGltfGeneratorTest, CollinearOrNonFinitePolygonGivesNoModel) {
    EXPECT_FALSE(PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {1.0F, 0.0F}, {2.0F, 0.0F}}, 1.0F).has_value());
    EXPECT_FALSE(PolygonGltfGenerator::Generate(Triangle(), std::numeric_limits<float>::infinity()).has_value());
}

TEST(PolygonGltfGeneratorTest, RepeatedClosingPointIsSkipped) {
    // A repeated first point would create a zero-length wall with a NaN normal.
    const auto model = PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 0.0F}}, 1.0F);
    ASSERT_TRUE(model.has_value());

    EXPECT_EQ(model->accessors[0].count, ExpectedVertices(3));
    for (const auto& normal : Vec3Values(*model, 1)) {
        EXPECT_FALSE(glm::any(glm::isnan(normal)));
    }
}

TEST(PolygonGltfGeneratorTest, DegeneratePolygonGivesNoModel) {
    EXPECT_FALSE(PolygonGltfGenerator::Generate({}, 1.0F).has_value());
    EXPECT_FALSE(PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {1.0F, 0.0F}}, 1.0F).has_value());
    EXPECT_FALSE(PolygonGltfGenerator::Generate({{0.0F, 0.0F}, {0.0F, 0.0F}, {0.0F, 0.0F}}, 1.0F).has_value());
}

TEST(PolygonGltfGeneratorTest, ModelsAreIndependent) {
    const auto first = PolygonGltfGenerator::Generate(Triangle(), 1.0F);
    const auto second = PolygonGltfGenerator::Generate(Triangle(), 5.0F);
    const auto third = PolygonGltfGenerator::Generate(Square(), 3.0F);
    ASSERT_TRUE(first.has_value() && second.has_value() && third.has_value());

    EXPECT_EQ(first->accessors[0].count, second->accessors[0].count);
    EXPECT_NE(first->accessors[0].count, third->accessors[0].count);
    EXPECT_NE(first->buffers[0].data, second->buffers[0].data);
}

}  // namespace
}  // namespace vecosim::assets
