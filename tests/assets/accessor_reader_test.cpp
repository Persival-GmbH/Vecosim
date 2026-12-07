// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/accessor_reader.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::assets::accessor_reader {
namespace {

/// Builds a model with one VEC3 accessor over the given raw element data.
template <typename T>
tinygltf::Model MakeModelWithVec3Accessor(const std::vector<T>& data, const int component_type, const bool normalized, const std::size_t byte_stride = 0) {
    tinygltf::Model model;
    tinygltf::Buffer buffer;
    buffer.data.resize(data.size() * sizeof(T));
    std::memcpy(buffer.data.data(), data.data(), buffer.data.size());
    model.buffers.push_back(buffer);

    tinygltf::BufferView buffer_view;
    buffer_view.buffer = 0;
    buffer_view.byteLength = buffer.data.size();
    buffer_view.byteStride = byte_stride;
    model.bufferViews.push_back(buffer_view);

    tinygltf::Accessor accessor;
    accessor.bufferView = 0;
    accessor.type = TINYGLTF_TYPE_VEC3;
    accessor.componentType = component_type;
    accessor.normalized = normalized;
    accessor.count = byte_stride == 0 ? data.size() / 3 : buffer.data.size() / byte_stride;
    model.accessors.push_back(accessor);
    return model;
}

TEST(GltfAccessorReaderTest, NormalizedIntegersAreMappedToUnitRange) {
    EXPECT_FLOAT_EQ(DequantizeComponent(255, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, true), 1.0F);
    EXPECT_FLOAT_EQ(DequantizeComponent(65535, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT, true), 1.0F);
    EXPECT_FLOAT_EQ(DequantizeComponent(127, TINYGLTF_COMPONENT_TYPE_BYTE, true), 1.0F);
    EXPECT_FLOAT_EQ(DequantizeComponent(-32767, TINYGLTF_COMPONENT_TYPE_SHORT, true), -1.0F);
}

TEST(GltfAccessorReaderTest, MostNegativeSignedValueIsClampedToMinusOne) {
    EXPECT_FLOAT_EQ(DequantizeComponent(-128, TINYGLTF_COMPONENT_TYPE_BYTE, true), -1.0F);
    EXPECT_FLOAT_EQ(DequantizeComponent(-32768, TINYGLTF_COMPONENT_TYPE_SHORT, true), -1.0F);
}

TEST(GltfAccessorReaderTest, NonNormalizedIntegersAreNotScaled) {
    EXPECT_FLOAT_EQ(DequantizeComponent(1000, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT, false), 1000.0F);
    EXPECT_FLOAT_EQ(DequantizeComponent(-5, TINYGLTF_COMPONENT_TYPE_BYTE, false), -5.0F);
}

TEST(GltfAccessorReaderTest, ReadVec3FromFloatAccessor) {
    const auto model = MakeModelWithVec3Accessor<float>({1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F}, TINYGLTF_COMPONENT_TYPE_FLOAT, false);

    EXPECT_EQ(ReadVec3(model, model.accessors[0], 1), glm::vec3(4.0F, 5.0F, 6.0F));
}

TEST(GltfAccessorReaderTest, ReadVec3FromNormalizedShortAccessor) {
    const auto model = MakeModelWithVec3Accessor<std::int16_t>({32767, -32767, 0}, TINYGLTF_COMPONENT_TYPE_SHORT, true);

    EXPECT_EQ(ReadVec3(model, model.accessors[0], 0), glm::vec3(1.0F, -1.0F, 0.0F));
}

TEST(GltfAccessorReaderTest, ReadVec3HonorsByteStride) {
    // KHR_mesh_quantization requires every element to start at a 4 byte boundary, so byte VEC3 elements are padded.
    const auto model = MakeModelWithVec3Accessor<std::uint8_t>({1, 2, 3, 0, 4, 5, 6, 0}, TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE, false, 4);

    EXPECT_EQ(ReadVec3(model, model.accessors[0], 1), glm::vec3(4.0F, 5.0F, 6.0F));
}

TEST(GltfAccessorReaderTest, ReadVec3OutsideTheBufferHasNoValue) {
    const auto model = MakeModelWithVec3Accessor<float>({1.0F, 2.0F, 3.0F}, TINYGLTF_COMPONENT_TYPE_FLOAT, false);

    EXPECT_FALSE(ReadVec3(model, model.accessors[0], 1).has_value());
}

TEST(GltfAccessorReaderTest, ReadVec3WithoutBufferViewHasNoValue) {
    auto model = MakeModelWithVec3Accessor<float>({1.0F, 2.0F, 3.0F}, TINYGLTF_COMPONENT_TYPE_FLOAT, false);
    model.accessors[0].bufferView = 5;

    EXPECT_FALSE(ReadVec3(model, model.accessors[0], 0).has_value());
}

TEST(GltfAccessorReaderTest, BoundsOfNormalizedAccessorAreNormalized) {
    tinygltf::Accessor accessor;
    accessor.componentType = TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT;
    accessor.normalized = true;

    EXPECT_EQ(BoundsAsVec3(accessor, {0.0, 65535.0, 0.0}), glm::vec3(0.0F, 1.0F, 0.0F));

    accessor.normalized = false;
    EXPECT_EQ(BoundsAsVec3(accessor, {0.0, 65535.0, 0.0}), glm::vec3(0.0F, 65535.0F, 0.0F));
}

}  // namespace
}  // namespace vecosim::assets::accessor_reader
