// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/gltf_bounds.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "assets/accessor_reader.h"

namespace vecosim::assets {

namespace {

constexpr std::size_t kMatrixElements = 16;
constexpr std::size_t kVec3Elements = 3;
constexpr std::size_t kQuaternionElements = 4;

/// Size in bytes of an index component type; 0 if glTF does not allow it for indices.
std::size_t IndexSize(const int component_type) {
    switch (component_type) {
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
            return sizeof(std::uint8_t);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
            return sizeof(std::uint16_t);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
            return sizeof(std::uint32_t);
        default:
            return 0;
    }
}

std::uint32_t ReadIndex(const unsigned char* data, const std::size_t size) {
    switch (size) {
        case sizeof(std::uint8_t):
            return *data;
        case sizeof(std::uint16_t): {
            std::uint16_t value = 0;
            std::memcpy(&value, data, sizeof(value));
            return value;
        }
        default: {
            std::uint32_t value = 0;
            std::memcpy(&value, data, sizeof(value));
            return value;
        }
    }
}

template <typename T>
const T* Element(const std::vector<T>& elements, const int index) {
    return index >= 0 && static_cast<std::size_t>(index) < elements.size() ? &elements[static_cast<std::size_t>(index)] : nullptr;
}

class BoundsAccumulator {
   public:
    explicit BoundsAccumulator(const tinygltf::Model& model) : model_(&model), visited_(model.nodes.size(), false) {}

    /// Adds a node and its descendants. Iterative, and every node is visited at most once: glTF nodes have at most one
    /// parent, and the visited flags stop cyclic or shared node graphs of malformed files.
    void AddRootNode(const int root_index) {
        std::vector<std::pair<int, glm::mat4>> pending {{root_index, glm::mat4(1.0F)}};
        while (!pending.empty()) {
            const auto [node_index, parent_transform] = pending.back();
            pending.pop_back();
            const auto* node = Element(model_->nodes, node_index);
            if (node == nullptr || visited_[static_cast<std::size_t>(node_index)]) {
                continue;
            }
            visited_[static_cast<std::size_t>(node_index)] = true;
            const glm::mat4 transform = NodeTransform(*node, parent_transform);
            if (const auto* mesh = Element(model_->meshes, node->mesh)) {
                for (const auto& primitive : mesh->primitives) {
                    AddPrimitive(primitive, transform);
                }
            }
            for (const int child : node->children) {
                pending.emplace_back(child, transform);
            }
        }
    }

    [[nodiscard]] const std::optional<scene::Bounds>& Bounds() const { return bounds_; }

   private:
    void AddPrimitive(const tinygltf::Primitive& primitive, const glm::mat4& transform) {
        const auto position = primitive.attributes.find("POSITION");
        if (position == primitive.attributes.end()) {
            return;
        }
        const auto* accessor = Element(model_->accessors, position->second);
        if (accessor == nullptr || accessor->type != TINYGLTF_TYPE_VEC3) {
            return;
        }
        if (primitive.indices >= 0) {
            AddIndexed(primitive, *accessor, transform);
            return;
        }
        for (std::size_t vertex = 0; vertex < accessor->count; ++vertex) {
            if (!AddVertex(*accessor, vertex, transform)) {
                return;  // outside the buffer; the remaining vertices are too (the count is file-controlled)
            }
        }
    }

    void AddIndexed(const tinygltf::Primitive& primitive, const tinygltf::Accessor& positions, const glm::mat4& transform) {
        const auto* indices = Element(model_->accessors, primitive.indices);
        const auto* view = indices != nullptr ? Element(model_->bufferViews, indices->bufferView) : nullptr;
        const auto* buffer = view != nullptr ? Element(model_->buffers, view->buffer) : nullptr;
        const std::size_t index_size = indices != nullptr ? IndexSize(indices->componentType) : 0;
        if (buffer == nullptr || index_size == 0 || indices->type != TINYGLTF_TYPE_SCALAR) {
            return;
        }
        const std::size_t stride = view->byteStride != 0 ? view->byteStride : index_size;
        const std::size_t size = buffer->data.size();
        if (view->byteOffset > size || indices->byteOffset > size - view->byteOffset) {
            return;
        }
        const std::size_t offset = view->byteOffset + indices->byteOffset;
        for (std::size_t i = 0; i < indices->count; ++i) {
            // Overflow-safe form of offset + stride * i + index_size <= size.
            if (i > (size - offset) / stride || index_size > size - offset - stride * i) {
                return;
            }
            const std::uint32_t vertex = ReadIndex(buffer->data.data() + offset + stride * i, index_size);
            if (vertex < positions.count) {
                AddVertex(positions, vertex, transform);
            }
        }
    }

    /// @return False if the vertex lies outside the buffer.
    bool AddVertex(const tinygltf::Accessor& positions, const std::size_t vertex, const glm::mat4& transform) {
        const auto local = accessor_reader::ReadVec3(*model_, positions, vertex);
        if (!local) {
            return false;
        }
        const glm::vec3 point(transform * glm::vec4(*local, 1.0F));
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
            return true;
        }
        if (!bounds_) {
            bounds_ = scene::Bounds {point, point};
        } else {
            bounds_->min = glm::min(bounds_->min, point);
            bounds_->max = glm::max(bounds_->max, point);
        }
        return true;
    }

    const tinygltf::Model* model_;
    std::vector<bool> visited_;
    std::optional<scene::Bounds> bounds_;
};

}  // namespace

glm::mat4 NodeTransform(const tinygltf::Node& node, const glm::mat4& parent_transform) {
    if (node.matrix.size() == kMatrixElements) {
        glm::mat4 local(1.0F);
        for (std::size_t column = 0; column < 4; ++column) {
            for (std::size_t row = 0; row < 4; ++row) {
                // glTF stores matrices column-major, like glm.
                local[static_cast<glm::length_t>(column)][static_cast<glm::length_t>(row)] = static_cast<float>(node.matrix[column * 4 + row]);
            }
        }
        return parent_transform * local;
    }
    glm::mat4 transform = parent_transform;
    if (node.translation.size() == kVec3Elements) {
        transform = glm::translate(transform, glm::vec3(node.translation[0], node.translation[1], node.translation[2]));
    }
    if (node.rotation.size() == kQuaternionElements) {
        // glTF stores quaternions as (x, y, z, w); glm::quat takes (w, x, y, z).
        const glm::quat rotation(static_cast<float>(node.rotation[3]), static_cast<float>(node.rotation[0]), static_cast<float>(node.rotation[1]),
                                 static_cast<float>(node.rotation[2]));
        transform = transform * glm::mat4_cast(rotation);
    }
    if (node.scale.size() == kVec3Elements) {
        transform = glm::scale(transform, glm::vec3(node.scale[0], node.scale[1], node.scale[2]));
    }
    return transform;
}

std::optional<scene::Bounds> ComputeSceneBounds(const tinygltf::Model& model) {
    const int scene_index = model.defaultScene >= 0 ? model.defaultScene : 0;
    const auto* scene = Element(model.scenes, scene_index);
    if (scene == nullptr) {
        return std::nullopt;
    }
    BoundsAccumulator accumulator(model);
    for (const int node : scene->nodes) {
        accumulator.AddRootNode(node);
    }
    auto bounds = accumulator.Bounds();
    if (bounds) {
        const glm::vec3 limit(kMaxSceneBounds);
        bounds->min = glm::clamp(bounds->min, -limit, limit);
        bounds->max = glm::clamp(bounds->max, -limit, limit);
    }
    return bounds;
}

glm::mat4 GltfToOsiMatrix() {
    // Columns are the images of the glTF axes: x -> x, y -> z, z -> -y.
    return {glm::vec4(1.0F, 0.0F, 0.0F, 0.0F), glm::vec4(0.0F, 0.0F, 1.0F, 0.0F), glm::vec4(0.0F, -1.0F, 0.0F, 0.0F), glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)};
}

glm::vec3 GltfToOsi(const glm::vec3& point) { return {point.x, -point.z, point.y}; }

scene::Bounds GltfToOsi(const scene::Bounds& bounds) {
    const glm::vec3 first = GltfToOsi(bounds.min);
    const glm::vec3 second = GltfToOsi(bounds.max);
    return {glm::min(first, second), glm::max(first, second)};
}

}  // namespace vecosim::assets
