// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/gltf_bounds.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::assets {
namespace {

::testing::AssertionResult Near(const glm::vec3& actual, const glm::vec3& expected, const float delta = 1e-4F) {
    if (glm::all(glm::lessThanEqual(glm::abs(actual - expected), glm::vec3(delta)))) {
        return ::testing::AssertionSuccess();
    }
    return ::testing::AssertionFailure() << "(" << actual.x << ", " << actual.y << ", " << actual.z << ") != (" << expected.x << ", " << expected.y << ", " << expected.z << ")";
}

template <typename T>
std::vector<unsigned char> Bytes(const std::vector<T>& values) {
    std::vector<unsigned char> bytes(values.size() * sizeof(T));
    std::memcpy(bytes.data(), values.data(), bytes.size());
    return bytes;
}

class GltfBoundsTest : public ::testing::Test {
   protected:
    void SetUp() override {
        model_.scenes.emplace_back();
        model_.defaultScene = 0;
    }

    int AddAccessor(const std::vector<unsigned char>& bytes, const int component_type, const int type, const std::size_t count, const bool normalized = false) {
        tinygltf::Buffer buffer;
        buffer.data = bytes;
        model_.buffers.push_back(buffer);
        tinygltf::BufferView view;
        view.buffer = static_cast<int>(model_.buffers.size()) - 1;
        view.byteLength = bytes.size();
        model_.bufferViews.push_back(view);
        tinygltf::Accessor accessor;
        accessor.bufferView = static_cast<int>(model_.bufferViews.size()) - 1;
        accessor.componentType = component_type;
        accessor.type = type;
        accessor.count = count;
        accessor.normalized = normalized;
        model_.accessors.push_back(accessor);
        return static_cast<int>(model_.accessors.size()) - 1;
    }

    /// Adds a mesh with one primitive; with an index component type, the primitive draws vertices 0, 1 and 2 indexed.
    int AddMesh(const std::vector<float>& positions, const int index_component_type = -1) {
        tinygltf::Primitive primitive;
        primitive.attributes["POSITION"] = AddAccessor(Bytes(positions), TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TYPE_VEC3, positions.size() / 3);
        switch (index_component_type) {
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                primitive.indices = AddAccessor(Bytes<std::uint8_t>({0, 1, 2}), index_component_type, TINYGLTF_TYPE_SCALAR, 3);
                break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
                primitive.indices = AddAccessor(Bytes<std::uint16_t>({0, 1, 2}), index_component_type, TINYGLTF_TYPE_SCALAR, 3);
                break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
                primitive.indices = AddAccessor(Bytes<std::uint32_t>({0, 1, 2}), index_component_type, TINYGLTF_TYPE_SCALAR, 3);
                break;
            case TINYGLTF_COMPONENT_TYPE_FLOAT:  // not allowed for indices
                primitive.indices = AddAccessor(Bytes<float>({0, 1, 2}), index_component_type, TINYGLTF_TYPE_SCALAR, 3);
                break;
            default:
                break;
        }
        tinygltf::Mesh mesh;
        mesh.primitives.push_back(primitive);
        model_.meshes.push_back(mesh);
        return static_cast<int>(model_.meshes.size()) - 1;
    }

    int AddNode(const int mesh, const bool in_scene = true) {
        tinygltf::Node node;
        node.mesh = mesh;
        model_.nodes.push_back(node);
        const int index = static_cast<int>(model_.nodes.size()) - 1;
        if (in_scene) {
            model_.scenes[0].nodes.push_back(index);
        }
        return index;
    }

    tinygltf::Model model_;
};

TEST_F(GltfBoundsTest, MultipleNonIndexedMeshes) {
    AddNode(AddMesh({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F}));
    AddNode(AddMesh({-1.0F, -1.0F, -1.0F, -2.0F, -1.0F, -1.0F, -1.0F, -2.0F, -1.0F}));

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(-2.0F, -2.0F, -1.0F));
    EXPECT_EQ(bounds->max, glm::vec3(1.0F, 1.0F, 0.0F));
}

TEST_F(GltfBoundsTest, IndexedBoundsForAllIndexTypes) {
    for (const int type : {TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT, TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT}) {
        SCOPED_TRACE(type);
        model_ = {};
        SetUp();
        // The fourth vertex is not referenced by the indices and must not count.
        AddNode(AddMesh({-1.0F, -1.0F, -1.0F, -2.0F, -1.0F, -1.0F, -1.0F, -2.0F, -1.0F, 5.0F, 5.0F, 5.0F}, type));

        const auto bounds = ComputeSceneBounds(model_);

        ASSERT_TRUE(bounds.has_value());
        EXPECT_EQ(bounds->min, glm::vec3(-2.0F, -2.0F, -1.0F));
        EXPECT_EQ(bounds->max, glm::vec3(-1.0F, -1.0F, -1.0F));
    }
}

TEST_F(GltfBoundsTest, IndexZeroCounts) {
    // Regression: the vertex with index 0 used to be skipped.
    AddNode(AddMesh({3.0F, 3.0F, 3.0F, 0.0F, 0.0F, 0.0F, 1.0F, 1.0F, 1.0F}, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT));

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->max, glm::vec3(3.0F, 3.0F, 3.0F));
}

TEST_F(GltfBoundsTest, UnsupportedIndexComponentTypeIsSkipped) {
    AddNode(AddMesh({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F}, TINYGLTF_COMPONENT_TYPE_FLOAT));

    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, PrimitiveWithoutPositionHasNoBounds) {
    tinygltf::Mesh mesh;
    mesh.primitives.emplace_back();
    model_.meshes.push_back(mesh);
    AddNode(0);

    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, PositionAccessorWithWrongTypeIsSkipped) {
    AddNode(AddMesh({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F}));
    model_.accessors[0].type = TINYGLTF_TYPE_VEC2;

    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, EmptyMeshAndNodeWithoutMeshHaveNoBounds) {
    model_.meshes.emplace_back();
    AddNode(0);
    AddNode(-1);

    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, ModelWithoutSceneHasNoBounds) {
    model_.scenes.clear();
    model_.defaultScene = -1;

    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, NodeTranslationIsApplied) {
    const int node = AddNode(AddMesh({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F}));
    model_.nodes[static_cast<std::size_t>(node)].translation = {1.0, 2.0, 3.0};

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(1.0F, 2.0F, 3.0F));
    EXPECT_EQ(bounds->max, glm::vec3(2.0F, 3.0F, 3.0F));
}

TEST_F(GltfBoundsTest, NodeMatrixIsColumnMajor) {
    const int node = AddNode(AddMesh({0.0F, 0.0F, 0.0F}));
    model_.nodes[static_cast<std::size_t>(node)].matrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 4, 5, 6, 1};

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(4.0F, 5.0F, 6.0F));
}

TEST_F(GltfBoundsTest, NodeRotationIsApplied) {
    const int node = AddNode(AddMesh({1.0F, 0.0F, 0.0F}));
    // 90 degrees around z, as quaternion (x, y, z, w)
    model_.nodes[static_cast<std::size_t>(node)].rotation = {0.0, 0.0, std::sqrt(0.5), std::sqrt(0.5)};

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_TRUE(Near(bounds->min, glm::vec3(0.0F, 1.0F, 0.0F)));
}

TEST_F(GltfBoundsTest, ParentTransformsApplyToChildren) {
    const int child = AddNode(AddMesh({0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F}), false);
    model_.nodes[static_cast<std::size_t>(child)].translation = {1.0, 1.0, 1.0};
    const int parent = AddNode(AddMesh({2.0F, 2.0F, 2.0F, 3.0F, 2.0F, 2.0F, 2.0F, 3.0F, 2.0F}));
    model_.nodes[static_cast<std::size_t>(parent)].translation = {1.0, 1.0, 1.0};
    model_.nodes[static_cast<std::size_t>(parent)].children.push_back(child);

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(2.0F, 2.0F, 2.0F));
    EXPECT_EQ(bounds->max, glm::vec3(4.0F, 4.0F, 3.0F));
}

TEST_F(GltfBoundsTest, CyclicNodeGraphTerminates) {
    const int node = AddNode(AddMesh({1.0F, 1.0F, 1.0F}));
    model_.nodes[static_cast<std::size_t>(node)].children.push_back(node);

    EXPECT_TRUE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, CyclicNodeGraphWithFanOutTerminatesQuickly) {
    // Without visited flags, 40 nodes that each list the next one twice would take 2^40 visits.
    AddMesh({1.0F, 1.0F, 1.0F});
    for (int i = 0; i < 40; ++i) {
        AddNode(0, i == 0);
    }
    for (int i = 0; i < 40; ++i) {
        const int next = (i + 1) % 40;
        model_.nodes[static_cast<std::size_t>(i)].children = {next, next};
    }

    EXPECT_TRUE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, HugeOffsetsDoNotReadOutOfBounds) {
    AddNode(AddMesh({0.0F, 0.0F, 0.0F, 1.0F, 1.0F, 1.0F, 2.0F, 2.0F, 2.0F}, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT));
    model_.bufferViews[1].byteOffset = std::numeric_limits<std::size_t>::max() - 1;  // index view
    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());

    model_.bufferViews[1].byteOffset = 0;
    model_.accessors[0].byteOffset = std::numeric_limits<std::size_t>::max() - 4;  // position accessor
    EXPECT_FALSE(ComputeSceneBounds(model_).has_value());
}

TEST_F(GltfBoundsTest, HugeVertexCountStopsAtTheBufferEnd) {
    AddNode(AddMesh({1.0F, 2.0F, 3.0F}));
    model_.accessors[0].count = std::numeric_limits<std::size_t>::max();

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(1.0F, 2.0F, 3.0F));
}

TEST_F(GltfBoundsTest, IndicesOutsideThePositionsAreSkipped) {
    AddNode(AddMesh({1.0F, 1.0F, 1.0F, 2.0F, 2.0F, 2.0F}, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE));  // index 2 does not exist

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->max, glm::vec3(2.0F, 2.0F, 2.0F));
}

TEST_F(GltfBoundsTest, NonFiniteVerticesAreSkipped) {
    AddNode(AddMesh({std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F, 1.0F, 1.0F, 1.0F}));

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(1.0F, 1.0F, 1.0F));
}

TEST_F(GltfBoundsTest, UsesTheDefaultScene) {
    model_.scenes.emplace_back();
    const int first = AddNode(AddMesh({0.0F, 0.0F, 0.0F, 2.0F, 2.0F, 2.0F}));
    const int second = AddNode(AddMesh({-1.0F, -1.0F, -1.0F, -3.0F, -3.0F, -3.0F}), false);
    model_.scenes[0].nodes = {first};
    model_.scenes[1].nodes = {second};

    auto bounds = ComputeSceneBounds(model_);
    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->max, glm::vec3(2.0F, 2.0F, 2.0F));

    model_.defaultScene = 1;
    bounds = ComputeSceneBounds(model_);
    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(-3.0F, -3.0F, -3.0F));
    EXPECT_EQ(bounds->max, glm::vec3(-1.0F, -1.0F, -1.0F));
}

TEST_F(GltfBoundsTest, LargeNumberOfVertices) {
    std::vector<float> positions;
    for (int x = 0; x < 100; ++x) {
        for (int y = 0; y < 100; ++y) {
            positions.insert(positions.end(), {static_cast<float>(x), static_cast<float>(y), 0.0F});
        }
    }
    AddNode(AddMesh(positions));

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min, glm::vec3(0.0F));
    EXPECT_EQ(bounds->max, glm::vec3(99.0F, 99.0F, 0.0F));
}

TEST_F(GltfBoundsTest, BoundsAreClamped) {
    AddNode(AddMesh({-1000.0F, 0.0F, 0.0F, 1000.0F, 1.0F, 0.0F}));

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_EQ(bounds->min.x, -kMaxSceneBounds);
    EXPECT_EQ(bounds->max.x, kMaxSceneBounds);
}

// KHR_mesh_quantization: positions stored as normalized signed shorts are dequantized to [-1, 1] before the node
// transform (which undoes the quantization scale) is applied.
TEST_F(GltfBoundsTest, QuantizedPositionsAreDequantized) {
    tinygltf::Primitive primitive;
    primitive.attributes["POSITION"] = AddAccessor(Bytes<std::int16_t>({-32767, 0, 0, 32767, 16384, 0, 0, 0, -32768}), TINYGLTF_COMPONENT_TYPE_SHORT, TINYGLTF_TYPE_VEC3, 3, true);
    tinygltf::Mesh mesh;
    mesh.primitives.push_back(primitive);
    model_.meshes.push_back(mesh);
    const int node = AddNode(0);
    model_.nodes[static_cast<std::size_t>(node)].scale = {10.0, 10.0, 10.0};

    const auto bounds = ComputeSceneBounds(model_);

    ASSERT_TRUE(bounds.has_value());
    EXPECT_TRUE(Near(bounds->min, glm::vec3(-10.0F, 0.0F, -10.0F), 1e-3F));
    EXPECT_TRUE(Near(bounds->max, glm::vec3(10.0F, 5.0F, 0.0F), 1e-3F));
}

TEST(GltfFrameTest, MapsGltfAxesOntoOsiAxes) {
    // glTF: x forward, y up, z right; OSI: x forward, y left, z up.
    EXPECT_EQ(GltfToOsi(glm::vec3(1.0F, 0.0F, 0.0F)), glm::vec3(1.0F, 0.0F, 0.0F));
    EXPECT_EQ(GltfToOsi(glm::vec3(0.0F, 1.0F, 0.0F)), glm::vec3(0.0F, 0.0F, 1.0F));
    EXPECT_EQ(GltfToOsi(glm::vec3(0.0F, 0.0F, 1.0F)), glm::vec3(0.0F, -1.0F, 0.0F));
}

TEST(GltfFrameTest, MatrixMatchesPointMapping) {
    const glm::vec3 point(1.0F, 2.0F, 3.0F);

    EXPECT_EQ(glm::vec3(GltfToOsiMatrix() * glm::vec4(point, 1.0F)), GltfToOsi(point));
}

TEST(GltfFrameTest, BoundsKeepOrderedCorners) {
    const scene::Bounds bounds = GltfToOsi(scene::Bounds {glm::vec3(-1.0F, 0.0F, -2.0F), glm::vec3(1.0F, 3.0F, 4.0F)});

    EXPECT_EQ(bounds.min, glm::vec3(-1.0F, -4.0F, 0.0F));
    EXPECT_EQ(bounds.max, glm::vec3(1.0F, 2.0F, 3.0F));
}

}  // namespace
}  // namespace vecosim::assets
