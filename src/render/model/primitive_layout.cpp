// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/primitive_layout.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <utility>

namespace vecosim::render {

namespace {

constexpr int kMaxPrimitiveMode = TINYGLTF_MODE_TRIANGLE_FAN;
constexpr int kMaxVertexComponents = 4;

/// Attributes read by the forward vertex shader, with their locations.
const std::array<std::pair<const char*, GLuint>, 7> kVertexAttributes {{
    {"POSITION", 0},
    {"NORMAL", 1},
    {"TEXCOORD_0", 2},
    {"TEXCOORD_1", 3},
    {"COLOR_0", 4},
    {"JOINTS_0", 5},
    {"WEIGHTS_0", 6},
}};

const tinygltf::Accessor* FindAccessor(const tinygltf::Model& model, const tinygltf::Primitive& primitive, const char* attribute) {
    const auto entry = primitive.attributes.find(attribute);
    if (entry == primitive.attributes.end() || entry->second < 0 || static_cast<std::size_t>(entry->second) >= model.accessors.size()) {
        return nullptr;
    }
    return &model.accessors[static_cast<std::size_t>(entry->second)];
}

/// @return "<prefix>: <message>".
std::string Prefixed(const std::string& prefix, const std::string& message) {
    std::string prefixed = prefix;
    prefixed.append(": ").append(message);
    return prefixed;
}

/// Component types glTF allows for vertex attributes.
bool IsVertexComponentType(const int component_type) {
    return component_type == TINYGLTF_COMPONENT_TYPE_FLOAT || component_type == TINYGLTF_COMPONENT_TYPE_BYTE || component_type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE ||
           component_type == TINYGLTF_COMPONENT_TYPE_SHORT || component_type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT;
}

bool IsIndexComponentType(const int component_type) {
    return component_type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE || component_type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT ||
           component_type == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT;
}

}  // namespace

std::optional<GLuint> VertexAttributeLocation(const std::string& attribute_name) {
    for (const auto& [name, location] : kVertexAttributes) {
        if (attribute_name == name) {
            return location;
        }
    }
    return std::nullopt;
}

std::string ValidateAccessor(const tinygltf::Model& model, const int accessor_index) {
    if (accessor_index < 0 || static_cast<std::size_t>(accessor_index) >= model.accessors.size()) {
        return "accessor " + std::to_string(accessor_index) + " does not exist";
    }
    const auto& accessor = model.accessors[static_cast<std::size_t>(accessor_index)];
    const std::string name = "accessor " + std::to_string(accessor_index);
    if (accessor.bufferView < 0 || static_cast<std::size_t>(accessor.bufferView) >= model.bufferViews.size()) {
        return name + " has no valid buffer view (sparse accessors are not supported)";
    }
    const auto& view = model.bufferViews[static_cast<std::size_t>(accessor.bufferView)];
    if (view.buffer < 0 || static_cast<std::size_t>(view.buffer) >= model.buffers.size()) {
        return name + " references a buffer that does not exist";
    }
    const int component_size = tinygltf::GetComponentSizeInBytes(static_cast<std::uint32_t>(accessor.componentType));
    const int components = tinygltf::GetNumComponentsInType(static_cast<std::uint32_t>(accessor.type));
    const int stride = accessor.ByteStride(view);
    if (component_size <= 0 || components <= 0 || stride <= 0) {
        return name + " has an invalid component type, type or byte stride";
    }
    if (accessor.count == 0) {
        return name + " is empty";
    }
    if (accessor.count > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())) {
        return name + " has too many elements";
    }
    // All values come from the file, so every sum is checked for overflow before it is compared.
    const auto& buffer = model.buffers[static_cast<std::size_t>(view.buffer)];
    if (view.byteOffset > buffer.data.size() || view.byteLength > buffer.data.size() - view.byteOffset) {
        return name + " reads beyond the end of its buffer";
    }
    const std::size_t element_size = static_cast<std::size_t>(component_size) * static_cast<std::size_t>(components);
    if (accessor.byteOffset > view.byteLength || element_size > view.byteLength - accessor.byteOffset) {
        return name + " reads beyond the end of its buffer";
    }
    const std::size_t available = view.byteLength - accessor.byteOffset - element_size;  // bytes left after the first element
    if ((accessor.count - 1) > available / static_cast<std::size_t>(stride)) {
        return name + " reads beyond the end of its buffer";
    }
    return {};
}

std::optional<std::uint32_t> MaximumIndex(const tinygltf::Model& model, const int accessor_index) {
    if (!ValidateAccessor(model, accessor_index).empty()) {
        return std::nullopt;
    }
    const auto& accessor = model.accessors[static_cast<std::size_t>(accessor_index)];
    if (accessor.type != TINYGLTF_TYPE_SCALAR || !IsIndexComponentType(accessor.componentType)) {
        return std::nullopt;
    }
    const auto& view = model.bufferViews[static_cast<std::size_t>(accessor.bufferView)];
    const auto& data = model.buffers[static_cast<std::size_t>(view.buffer)].data;
    const auto stride = static_cast<std::size_t>(accessor.ByteStride(view));
    const std::size_t begin = view.byteOffset + accessor.byteOffset;
    std::uint32_t maximum = 0;
    for (std::size_t i = 0; i < accessor.count; ++i) {
        const unsigned char* element = &data[begin + (i * stride)];
        std::uint32_t value = 0;
        switch (accessor.componentType) {
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                value = *element;
                break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
                std::uint16_t short_value = 0;
                std::memcpy(&short_value, element, sizeof(short_value));
                value = short_value;
                break;
            }
            default:
                std::memcpy(&value, element, sizeof(value));
                break;
        }
        maximum = std::max(maximum, value);
    }
    return maximum;
}

std::string ValidatePrimitive(const tinygltf::Model& model, const tinygltf::Primitive& primitive) {
    if (primitive.mode > kMaxPrimitiveMode) {
        return "unsupported primitive mode " + std::to_string(primitive.mode);
    }
    const auto position = primitive.attributes.find("POSITION");
    if (position == primitive.attributes.end()) {
        return "the primitive has no POSITION attribute";
    }
    if (const std::string error = ValidateAccessor(model, position->second); !error.empty()) {
        return Prefixed("POSITION", error);
    }
    const std::size_t vertex_count = model.accessors[static_cast<std::size_t>(position->second)].count;
    for (const auto& [attribute, accessor_index] : primitive.attributes) {
        if (!VertexAttributeLocation(attribute)) {
            continue;
        }
        if (const std::string error = ValidateAccessor(model, accessor_index); !error.empty()) {
            return Prefixed(attribute, error);
        }
        const auto& accessor = model.accessors[static_cast<std::size_t>(accessor_index)];
        const int components = tinygltf::GetNumComponentsInType(static_cast<std::uint32_t>(accessor.type));
        if (components > kMaxVertexComponents) {
            return Prefixed(attribute, "matrix attributes are not supported");
        }
        if (!IsVertexComponentType(accessor.componentType)) {
            return Prefixed(attribute, "unsupported component type");
        }
        if (accessor.count < vertex_count) {
            return Prefixed(attribute, "has fewer elements than POSITION");
        }
    }
    if (primitive.indices >= 0) {
        if (const std::string error = ValidateAccessor(model, primitive.indices); !error.empty()) {
            return Prefixed("indices", error);
        }
        const auto maximum_index = MaximumIndex(model, primitive.indices);
        if (!maximum_index) {
            return "indices: unsupported index type";
        }
        if (*maximum_index >= vertex_count) {
            return "indices: index " + std::to_string(*maximum_index) + " exceeds the vertex count " + std::to_string(vertex_count);
        }
    }
    return {};
}

std::vector<VertexAttributeBinding> VertexAttributeBindings(const tinygltf::Model& model, const tinygltf::Primitive& primitive) {
    std::vector<VertexAttributeBinding> bindings;
    for (const auto& [attribute, accessor_index] : primitive.attributes) {
        const auto location = VertexAttributeLocation(attribute);
        if (!location || accessor_index < 0 || static_cast<std::size_t>(accessor_index) >= model.accessors.size()) {
            continue;
        }
        const auto& accessor = model.accessors[static_cast<std::size_t>(accessor_index)];
        const auto& view = model.bufferViews[static_cast<std::size_t>(accessor.bufferView)];
        VertexAttributeBinding binding;
        binding.location = *location;
        binding.size = tinygltf::GetNumComponentsInType(static_cast<std::uint32_t>(accessor.type));
        binding.type = static_cast<GLenum>(accessor.componentType);
        binding.normalized = accessor.normalized;
        binding.stride = accessor.ByteStride(view);
        binding.offset = accessor.byteOffset + view.byteOffset;
        binding.buffer = view.buffer;
        bindings.push_back(binding);
    }
    return bindings;
}

PrimitiveDrawCall DrawCallOf(const tinygltf::Model& model, const tinygltf::Primitive& primitive) {
    PrimitiveDrawCall draw_call;
    draw_call.mode = primitive.mode < 0 ? GL_TRIANGLES : static_cast<GLenum>(primitive.mode);
    if (primitive.indices >= 0) {
        const auto& accessor = model.accessors[static_cast<std::size_t>(primitive.indices)];
        const auto& view = model.bufferViews[static_cast<std::size_t>(accessor.bufferView)];
        draw_call.indexed = true;
        draw_call.count = static_cast<GLsizei>(accessor.count);
        draw_call.index_type = static_cast<GLenum>(accessor.componentType);
        draw_call.index_offset = accessor.byteOffset + view.byteOffset;
        draw_call.index_buffer = view.buffer;
    } else {
        const auto& accessor = model.accessors[static_cast<std::size_t>(primitive.attributes.at("POSITION"))];
        draw_call.count = static_cast<GLsizei>(accessor.count);
    }
    return draw_call;
}

PrimitiveAttributeFlags AttributeFlagsOf(const tinygltf::Model& model, const tinygltf::Primitive& primitive) {
    PrimitiveAttributeFlags flags;
    flags.has_normal = FindAccessor(model, primitive, "NORMAL") != nullptr;
    flags.has_tex_coords_0 = FindAccessor(model, primitive, "TEXCOORD_0") != nullptr;
    flags.has_tex_coords_1 = FindAccessor(model, primitive, "TEXCOORD_1") != nullptr;
    flags.has_skin_weights = FindAccessor(model, primitive, "JOINTS_0") != nullptr && FindAccessor(model, primitive, "WEIGHTS_0") != nullptr;
    if (const auto* color = FindAccessor(model, primitive, "COLOR_0"); color != nullptr) {
        flags.has_color_0_vec3 = color->type == TINYGLTF_TYPE_VEC3;
        flags.has_color_0_vec4 = color->type == TINYGLTF_TYPE_VEC4;
    }
    return flags;
}

}  // namespace vecosim::render
