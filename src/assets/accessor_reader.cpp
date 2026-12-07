// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/accessor_reader.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace vecosim::assets::accessor_reader {

namespace {

constexpr std::size_t kVec3Components = 3;

template <typename T>
T LoadUnaligned(const unsigned char* data) {
    T value {};
    std::memcpy(&value, data, sizeof(T));
    return value;
}

}  // namespace

float DequantizeComponent(const double stored_value, const int component_type, const bool normalized) {
    const auto value = static_cast<float>(stored_value);
    if (!normalized) {
        return value;
    }
    // Normalized integers as defined by KHR_mesh_quantization; the most negative signed value is clamped to -1.
    switch (component_type) {
        case TINYGLTF_COMPONENT_TYPE_BYTE:
            return std::max(value / 127.0F, -1.0F);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
            return value / 255.0F;
        case TINYGLTF_COMPONENT_TYPE_SHORT:
            return std::max(value / 32767.0F, -1.0F);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
            return value / 65535.0F;
        default:
            return value;
    }
}

float ReadComponent(const unsigned char* data, const int component_type, const bool normalized) {
    switch (component_type) {
        case TINYGLTF_COMPONENT_TYPE_FLOAT:
            return LoadUnaligned<float>(data);
        case TINYGLTF_COMPONENT_TYPE_BYTE:
            return DequantizeComponent(LoadUnaligned<std::int8_t>(data), component_type, normalized);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
            return DequantizeComponent(LoadUnaligned<std::uint8_t>(data), component_type, normalized);
        case TINYGLTF_COMPONENT_TYPE_SHORT:
            return DequantizeComponent(LoadUnaligned<std::int16_t>(data), component_type, normalized);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
            return DequantizeComponent(LoadUnaligned<std::uint16_t>(data), component_type, normalized);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
            return DequantizeComponent(LoadUnaligned<std::uint32_t>(data), component_type, normalized);
        default:
            return 0.0F;
    }
}

std::optional<glm::vec3> ReadVec3(const tinygltf::Model& model, const tinygltf::Accessor& accessor, const std::size_t element_index) {
    if (accessor.bufferView < 0 || static_cast<std::size_t>(accessor.bufferView) >= model.bufferViews.size()) {
        return std::nullopt;
    }
    const auto& buffer_view = model.bufferViews[static_cast<std::size_t>(accessor.bufferView)];
    if (buffer_view.buffer < 0 || static_cast<std::size_t>(buffer_view.buffer) >= model.buffers.size()) {
        return std::nullopt;
    }
    const auto& buffer = model.buffers[static_cast<std::size_t>(buffer_view.buffer)];
    const int component_size = tinygltf::GetComponentSizeInBytes(static_cast<std::uint32_t>(accessor.componentType));
    const int stride = accessor.ByteStride(buffer_view);
    if (component_size <= 0 || stride <= 0) {
        return std::nullopt;
    }
    // Overflow-safe form of view offset + accessor offset + stride * index + element size <= buffer size.
    const std::size_t size = buffer.data.size();
    const std::size_t element_size = kVec3Components * static_cast<std::size_t>(component_size);
    const auto stride_size = static_cast<std::size_t>(stride);
    if (buffer_view.byteOffset > size || accessor.byteOffset > size - buffer_view.byteOffset) {
        return std::nullopt;
    }
    const std::size_t base = buffer_view.byteOffset + accessor.byteOffset;
    if (element_index > (size - base) / stride_size || element_size > size - base - stride_size * element_index) {
        return std::nullopt;
    }
    const std::size_t offset = base + stride_size * element_index;
    const unsigned char* element = buffer.data.data() + offset;
    const auto component_bytes = static_cast<std::size_t>(component_size);
    return glm::vec3 {ReadComponent(element, accessor.componentType, accessor.normalized), ReadComponent(element + component_bytes, accessor.componentType, accessor.normalized),
                      ReadComponent(element + 2 * component_bytes, accessor.componentType, accessor.normalized)};
}

glm::vec3 BoundsAsVec3(const tinygltf::Accessor& accessor, const std::vector<double>& bounds) {
    return {DequantizeComponent(bounds.at(0), accessor.componentType, accessor.normalized), DequantizeComponent(bounds.at(1), accessor.componentType, accessor.normalized),
            DequantizeComponent(bounds.at(2), accessor.componentType, accessor.normalized)};
}

}  // namespace vecosim::assets::accessor_reader
