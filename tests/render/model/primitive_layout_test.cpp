// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/primitive_layout.h"

#include <array>
#include <cstring>
#include <limits>
#include <optional>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr int kVertexCount = 3;
constexpr std::size_t kPositionBytes = static_cast<std::size_t>(kVertexCount) * 3 * sizeof(float);
constexpr std::size_t kIndexOffset = 2 * kPositionBytes;

/// One buffer: positions (3 x vec3) at 0, normals at 36, three unsigned short indices at kIndexOffset.
tinygltf::Model MakeTriangleModel() {
    tinygltf::Model model;
    tinygltf::Buffer buffer;
    buffer.data.resize(kIndexOffset + 3 * sizeof(std::uint16_t), 0);
    model.buffers.push_back(buffer);

    tinygltf::BufferView vertex_view;
    vertex_view.buffer = 0;
    vertex_view.byteOffset = 0;
    vertex_view.byteLength = 2 * kPositionBytes;
    model.bufferViews.push_back(vertex_view);
    tinygltf::BufferView index_view;
    index_view.buffer = 0;
    index_view.byteOffset = kIndexOffset;
    index_view.byteLength = 3 * sizeof(std::uint16_t);
    model.bufferViews.push_back(index_view);

    tinygltf::Accessor positions;
    positions.bufferView = 0;
    positions.componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    positions.type = TINYGLTF_TYPE_VEC3;
    positions.count = kVertexCount;
    tinygltf::Accessor normals = positions;
    normals.byteOffset = kPositionBytes;
    tinygltf::Accessor indices;
    indices.bufferView = 1;
    indices.componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT;
    indices.type = TINYGLTF_TYPE_SCALAR;
    indices.count = 3;
    model.accessors = {positions, normals, indices};

    tinygltf::Primitive primitive;
    primitive.attributes = {{"POSITION", 0}, {"NORMAL", 1}};
    primitive.indices = 2;
    primitive.mode = TINYGLTF_MODE_TRIANGLES;
    tinygltf::Mesh mesh;
    mesh.primitives.push_back(primitive);
    model.meshes.push_back(mesh);
    return model;
}

const tinygltf::Primitive& FirstPrimitive(const tinygltf::Model& model) { return model.meshes[0].primitives[0]; }

TEST(RenderPrimitiveLayoutTest, AttributeLocationsMatchTheForwardVertexShader) {
    EXPECT_EQ(VertexAttributeLocation("POSITION"), 0U);
    EXPECT_EQ(VertexAttributeLocation("NORMAL"), 1U);
    EXPECT_EQ(VertexAttributeLocation("TEXCOORD_0"), 2U);
    EXPECT_EQ(VertexAttributeLocation("TEXCOORD_1"), 3U);
    EXPECT_EQ(VertexAttributeLocation("COLOR_0"), 4U);
    EXPECT_EQ(VertexAttributeLocation("JOINTS_0"), 5U);
    EXPECT_EQ(VertexAttributeLocation("WEIGHTS_0"), 6U);
    EXPECT_FALSE(VertexAttributeLocation("TANGENT").has_value());
}

TEST(RenderPrimitiveLayoutTest, ValidTriangleIsAccepted) {
    const auto model = MakeTriangleModel();
    EXPECT_EQ(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, BindingsDescribeTheAccessors) {
    const auto model = MakeTriangleModel();

    const auto bindings = VertexAttributeBindings(model, FirstPrimitive(model));

    ASSERT_EQ(bindings.size(), 2U);
    // std::map orders the attributes by name: NORMAL before POSITION.
    EXPECT_EQ(bindings[0].location, 1U);
    EXPECT_EQ(bindings[0].offset, kPositionBytes);
    EXPECT_EQ(bindings[1].location, 0U);
    EXPECT_EQ(bindings[1].offset, 0U);
    EXPECT_EQ(bindings[1].size, 3);
    EXPECT_EQ(bindings[1].type, static_cast<GLenum>(GL_FLOAT));
    EXPECT_EQ(bindings[1].stride, static_cast<GLsizei>(3 * sizeof(float)));
    EXPECT_EQ(bindings[1].buffer, 0);
    EXPECT_FALSE(bindings[1].normalized);
}

TEST(RenderPrimitiveLayoutTest, IndexedDrawCallUsesTheIndexAccessor) {
    const auto model = MakeTriangleModel();

    const PrimitiveDrawCall draw_call = DrawCallOf(model, FirstPrimitive(model));

    EXPECT_TRUE(draw_call.indexed);
    EXPECT_EQ(draw_call.mode, static_cast<GLenum>(GL_TRIANGLES));
    EXPECT_EQ(draw_call.count, 3);
    EXPECT_EQ(draw_call.index_type, static_cast<GLenum>(GL_UNSIGNED_SHORT));
    EXPECT_EQ(draw_call.index_offset, kIndexOffset);
    EXPECT_EQ(draw_call.index_buffer, 0);
}

TEST(RenderPrimitiveLayoutTest, NonIndexedDrawCallUsesTheVertexCount) {
    auto model = MakeTriangleModel();
    auto& primitive = model.meshes[0].primitives[0];
    primitive.indices = -1;
    primitive.mode = -1;  // undefined mode means triangles

    const PrimitiveDrawCall draw_call = DrawCallOf(model, primitive);

    EXPECT_FALSE(draw_call.indexed);
    EXPECT_EQ(draw_call.count, kVertexCount);
    EXPECT_EQ(draw_call.mode, static_cast<GLenum>(GL_TRIANGLES));
}

TEST(RenderPrimitiveLayoutTest, AccessorBeyondTheBufferIsRejected) {
    auto model = MakeTriangleModel();
    model.accessors[1].count = 100;

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, BufferViewBeyondTheBufferIsRejected) {
    auto model = MakeTriangleModel();
    model.buffers[0].data.resize(10);

    EXPECT_NE(ValidateAccessor(model, 0), "");
}

TEST(RenderPrimitiveLayoutTest, MissingPositionIsRejected) {
    auto model = MakeTriangleModel();
    model.meshes[0].primitives[0].attributes.erase("POSITION");

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, InvalidAccessorIndexIsRejected) {
    auto model = MakeTriangleModel();
    model.meshes[0].primitives[0].attributes["NORMAL"] = 17;

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, SparseAccessorWithoutBufferViewIsRejected) {
    auto model = MakeTriangleModel();
    model.accessors[0].bufferView = -1;

    EXPECT_NE(ValidateAccessor(model, 0), "");
}

TEST(RenderPrimitiveLayoutTest, FloatIndicesAreRejected) {
    auto model = MakeTriangleModel();
    model.accessors[2].componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    model.bufferViews[1].byteLength = 12;
    model.buffers[0].data.resize(kIndexOffset + 12);

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, UnusedAttributesAreNotValidated) {
    auto model = MakeTriangleModel();
    model.meshes[0].primitives[0].attributes["TANGENT"] = 99;

    EXPECT_EQ(ValidatePrimitive(model, FirstPrimitive(model)), "");
    EXPECT_EQ(VertexAttributeBindings(model, FirstPrimitive(model)).size(), 2U);
}

TEST(RenderPrimitiveLayoutTest, UnsupportedModeIsRejected) {
    auto model = MakeTriangleModel();
    model.meshes[0].primitives[0].mode = 9;

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, AttributeFlagsReflectTheAttributes) {
    auto model = MakeTriangleModel();
    tinygltf::Accessor colors = model.accessors[0];
    colors.type = TINYGLTF_TYPE_VEC3;
    model.accessors.push_back(colors);
    model.meshes[0].primitives[0].attributes["COLOR_0"] = 3;
    model.meshes[0].primitives[0].attributes["TEXCOORD_1"] = 0;

    const PrimitiveAttributeFlags flags = AttributeFlagsOf(model, FirstPrimitive(model));

    EXPECT_TRUE(flags.has_normal);
    EXPECT_FALSE(flags.has_tex_coords_0);
    EXPECT_TRUE(flags.has_tex_coords_1);
    EXPECT_TRUE(flags.has_color_0_vec3);
    EXPECT_FALSE(flags.has_color_0_vec4);

    model.accessors[3].type = TINYGLTF_TYPE_VEC4;
    const PrimitiveAttributeFlags vec4_flags = AttributeFlagsOf(model, FirstPrimitive(model));
    EXPECT_FALSE(vec4_flags.has_color_0_vec3);
    EXPECT_TRUE(vec4_flags.has_color_0_vec4);
}

TEST(RenderPrimitiveLayoutTest, SkinWeightsNeedJointsAndWeights) {
    auto model = MakeTriangleModel();
    EXPECT_FALSE(AttributeFlagsOf(model, FirstPrimitive(model)).has_skin_weights);

    model.meshes[0].primitives[0].attributes["JOINTS_0"] = 0;
    EXPECT_FALSE(AttributeFlagsOf(model, FirstPrimitive(model)).has_skin_weights);

    model.meshes[0].primitives[0].attributes["WEIGHTS_0"] = 0;
    EXPECT_TRUE(AttributeFlagsOf(model, FirstPrimitive(model)).has_skin_weights);
}

TEST(RenderPrimitiveLayoutTest, HugeCountDoesNotOverflowTheBoundsCheck) {
    auto model = MakeTriangleModel();
    model.accessors[0].count = std::numeric_limits<std::size_t>::max() / 2;

    EXPECT_NE(ValidateAccessor(model, 0), "");
}

TEST(RenderPrimitiveLayoutTest, HugeByteOffsetDoesNotOverflowTheBoundsCheck) {
    auto model = MakeTriangleModel();
    model.accessors[0].byteOffset = std::numeric_limits<std::size_t>::max() - 4;

    EXPECT_NE(ValidateAccessor(model, 0), "");
}

TEST(RenderPrimitiveLayoutTest, BufferViewRangeOverflowIsRejected) {
    auto model = MakeTriangleModel();
    model.bufferViews[0].byteOffset = 8;
    model.bufferViews[0].byteLength = std::numeric_limits<std::size_t>::max() - 4;

    EXPECT_NE(ValidateAccessor(model, 0), "");
}

TEST(RenderPrimitiveLayoutTest, AttributeWithFewerElementsThanPositionIsRejected) {
    auto model = MakeTriangleModel();
    model.accessors[1].count = kVertexCount - 1;

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, IndexBeyondTheVerticesIsRejected) {
    auto model = MakeTriangleModel();
    const std::uint16_t too_large = kVertexCount;
    std::memcpy(&model.buffers[0].data[kIndexOffset + sizeof(std::uint16_t)], &too_large, sizeof(too_large));

    EXPECT_EQ(MaximumIndex(model, 2), std::optional<std::uint32_t>(kVertexCount));
    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

TEST(RenderPrimitiveLayoutTest, MaximumIndexReadsEveryIndex) {
    auto model = MakeTriangleModel();
    const std::array<std::uint16_t, 3> indices {2, 0, 1};
    std::memcpy(&model.buffers[0].data[kIndexOffset], indices.data(), sizeof(indices));

    EXPECT_EQ(MaximumIndex(model, 2), std::optional<std::uint32_t>(2));
    EXPECT_EQ(ValidatePrimitive(model, FirstPrimitive(model)), "");
    EXPECT_FALSE(MaximumIndex(model, 0).has_value()) << "a vec3 float accessor holds no indices";
}

TEST(RenderPrimitiveLayoutTest, UnsupportedVertexComponentTypeIsRejected) {
    auto model = MakeTriangleModel();
    model.accessors[1].componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT;

    EXPECT_NE(ValidatePrimitive(model, FirstPrimitive(model)), "");
}

}  // namespace
}  // namespace vecosim::render
