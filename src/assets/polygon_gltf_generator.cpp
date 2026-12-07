// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/polygon_gltf_generator.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <mapbox/earcut.hpp>

// Lets earcut read the coordinates of glm::vec2 points.
namespace mapbox::util {

/// Accessor for the x coordinate of glm::vec2.
template <>
struct nth<0, glm::vec2> {
    /// @return The x coordinate.
    static float get(const glm::vec2& point) { return point.x; }  // NOLINT(readability-identifier-naming): name required by earcut
};

/// Accessor for the y coordinate of glm::vec2.
template <>
struct nth<1, glm::vec2> {
    /// @return The y coordinate.
    static float get(const glm::vec2& point) { return point.y; }  // NOLINT(readability-identifier-naming): name required by earcut
};

}  // namespace mapbox::util

namespace vecosim::assets {

namespace {

constexpr float kDuplicateTolerance = 1e-6F;
constexpr std::size_t kMinimumPoints = 3;
constexpr float kMinimumDoubleArea = 1e-12F;

/// Removes consecutive duplicate points, including a last point that repeats the first one.
std::vector<glm::vec2> WithoutDuplicates(const std::vector<glm::vec2>& polygon) {
    std::vector<glm::vec2> distinct;
    distinct.reserve(polygon.size());
    const auto same = [](const glm::vec2& first, const glm::vec2& second) {
        return std::abs(first.x - second.x) < kDuplicateTolerance && std::abs(first.y - second.y) < kDuplicateTolerance;
    };
    for (const auto& point : polygon) {
        if (distinct.empty() || !same(distinct.back(), point)) {
            distinct.push_back(point);
        }
    }
    while (distinct.size() > 1 && same(distinct.front(), distinct.back())) {
        distinct.pop_back();
    }
    return distinct;
}

/// Twice the signed area (shoelace formula); positive for counter-clockwise polygons.
float DoubleSignedArea(const std::vector<glm::vec2>& polygon) {
    float area = 0.0F;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const glm::vec2& current = polygon[i];
        const glm::vec2& next = polygon[(i + 1) % polygon.size()];
        area += current.x * next.y - next.x * current.y;
    }
    return area;
}

/// Vertex data of the prism in the glTF frame.
class PrismMesh {
   public:
    void AddVertex(const glm::vec2& osi_point, const float y, const glm::vec3& normal) {
        // OSI (x, y) on the ground plane -> glTF (x, height, -y)
        const glm::vec3 position(osi_point.x, y, -osi_point.y);
        for (glm::length_t axis = 0; axis < 3; ++axis) {
            positions_.push_back(position[axis]);
            normals_.push_back(normal[axis]);
        }
        min_ = vertex_count_ == 0 ? position : glm::min(min_, position);
        max_ = vertex_count_ == 0 ? position : glm::max(max_, position);
        ++vertex_count_;
    }

    void AddTriangle(const std::uint32_t first, const std::uint32_t second, const std::uint32_t third) {
        indices_.push_back(first);
        indices_.push_back(second);
        indices_.push_back(third);
    }

    [[nodiscard]] std::uint32_t VertexCount() const { return vertex_count_; }

    [[nodiscard]] tinygltf::Model ToModel() const;

   private:
    std::vector<float> positions_;
    std::vector<float> normals_;
    std::vector<std::uint32_t> indices_;
    glm::vec3 min_ {0.0F};
    glm::vec3 max_ {0.0F};
    std::uint32_t vertex_count_ = 0;
};

template <typename T>
int AppendView(tinygltf::Model& model, const std::vector<T>& data, const int target) {
    auto& buffer = model.buffers.front().data;
    const std::size_t offset = buffer.size();
    const std::size_t length = data.size() * sizeof(T);
    buffer.resize(offset + length);
    std::memcpy(buffer.data() + offset, data.data(), length);

    tinygltf::BufferView view;
    view.buffer = 0;
    view.byteOffset = offset;
    view.byteLength = length;
    view.target = target;
    model.bufferViews.push_back(view);
    return static_cast<int>(model.bufferViews.size()) - 1;
}

int AppendAccessor(tinygltf::Model& model, const int view, const int component_type, const int type, const std::size_t count) {
    tinygltf::Accessor accessor;
    accessor.bufferView = view;
    accessor.componentType = component_type;
    accessor.type = type;
    accessor.count = count;
    model.accessors.push_back(accessor);
    return static_cast<int>(model.accessors.size()) - 1;
}

tinygltf::Model PrismMesh::ToModel() const {
    tinygltf::Model model;
    model.buffers.emplace_back();

    const int positions = AppendAccessor(model, AppendView(model, positions_, TINYGLTF_TARGET_ARRAY_BUFFER), TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TYPE_VEC3, vertex_count_);
    // glTF requires the bounds of POSITION accessors.
    model.accessors[static_cast<std::size_t>(positions)].minValues = {min_.x, min_.y, min_.z};
    model.accessors[static_cast<std::size_t>(positions)].maxValues = {max_.x, max_.y, max_.z};
    const int normals = AppendAccessor(model, AppendView(model, normals_, TINYGLTF_TARGET_ARRAY_BUFFER), TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TYPE_VEC3, vertex_count_);
    const int indices =
        AppendAccessor(model, AppendView(model, indices_, TINYGLTF_TARGET_ELEMENT_ARRAY_BUFFER), TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT, TINYGLTF_TYPE_SCALAR, indices_.size());

    tinygltf::Material material;
    material.doubleSided = true;
    material.pbrMetallicRoughness.baseColorFactor = {1.0, 1.0, 1.0, 1.0};
    material.pbrMetallicRoughness.metallicFactor = 0.0;
    material.pbrMetallicRoughness.roughnessFactor = 1.0;
    material.emissiveFactor = {0.0, 0.0, 0.0};
    model.materials.push_back(material);

    tinygltf::Primitive primitive;
    primitive.attributes["POSITION"] = positions;
    primitive.attributes["NORMAL"] = normals;
    primitive.indices = indices;
    primitive.material = 0;
    primitive.mode = TINYGLTF_MODE_TRIANGLES;
    tinygltf::Mesh mesh;
    mesh.primitives.push_back(primitive);
    model.meshes.push_back(mesh);

    tinygltf::Node node;
    node.mesh = 0;
    model.nodes.push_back(node);

    tinygltf::Scene scene;
    scene.nodes.push_back(0);
    model.scenes.push_back(scene);
    model.defaultScene = 0;
    model.asset.version = "2.0";
    return model;
}

}  // namespace

std::optional<tinygltf::Model> PolygonGltfGenerator::Generate(const std::vector<glm::vec2>& polygon_points, const float height) {
    std::vector<glm::vec2> polygon = WithoutDuplicates(polygon_points);
    if (polygon.size() < kMinimumPoints) {
        return std::nullopt;
    }
    const float area = DoubleSignedArea(polygon);
    if (!std::isfinite(area) || !std::isfinite(height) || std::abs(area) < kMinimumDoubleArea) {
        return std::nullopt;  // collinear or non-finite: no faces to draw
    }
    if (area < 0.0F) {
        std::reverse(polygon.begin(), polygon.end());  // counter-clockwise, so that normals point outwards
    }
    const float half_height = height / 2.0F;
    const auto point_count = static_cast<std::uint32_t>(polygon.size());
    PrismMesh mesh;

    // Top and bottom faces, with separate vertices for sharp edges.
    const std::uint32_t top = mesh.VertexCount();
    for (const auto& point : polygon) {
        mesh.AddVertex(point, half_height, {0.0F, 1.0F, 0.0F});
    }
    const std::uint32_t bottom = mesh.VertexCount();
    for (const auto& point : polygon) {
        mesh.AddVertex(point, -half_height, {0.0F, -1.0F, 0.0F});
    }
    const std::vector<std::vector<glm::vec2>> rings {polygon};
    const auto triangles = mapbox::earcut<std::uint32_t>(rings);
    for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
        mesh.AddTriangle(top + triangles[i], top + triangles[i + 1], top + triangles[i + 2]);
    }
    for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
        // Reversed winding, seen from below.
        mesh.AddTriangle(bottom + triangles[i + 2], bottom + triangles[i + 1], bottom + triangles[i]);
    }

    // Side walls: one quad per edge, with its own vertices for a flat normal.
    for (std::uint32_t i = 0; i < point_count; ++i) {
        const glm::vec2& start = polygon[i];
        const glm::vec2& end = polygon[(i + 1) % point_count];
        // For a counter-clockwise polygon (seen from above), the outward normal of edge (dx, dy) is (dy, -dx).
        const glm::vec2 edge = end - start;
        const glm::vec2 osi_normal = glm::normalize(glm::vec2(edge.y, -edge.x));
        const glm::vec3 normal(osi_normal.x, 0.0F, -osi_normal.y);

        const std::uint32_t wall = mesh.VertexCount();
        mesh.AddVertex(start, half_height, normal);
        mesh.AddVertex(start, -half_height, normal);
        mesh.AddVertex(end, -half_height, normal);
        mesh.AddVertex(end, half_height, normal);
        mesh.AddTriangle(wall, wall + 1, wall + 2);
        mesh.AddTriangle(wall, wall + 2, wall + 3);
    }
    return mesh.ToModel();
}

}  // namespace vecosim::assets
