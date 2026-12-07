// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_GLTF_BOUNDS_H_
#define VECOSIM_ASSETS_GLTF_BOUNDS_H_

#include <optional>

#include <glm/glm.hpp>

#include "assets/gltf_model.h"
#include "scene/scene_builder.h"

namespace vecosim::assets {

/// Half edge length to which computed scene bounds are clamped, in meters.
constexpr float kMaxSceneBounds = 400.0F;

/**
 * @brief Returns the transform from a node's local space to its parent's space, combined with the parent transform.
 *
 * Uses the node's `matrix` if set, otherwise translation, rotation and scale (glTF 2.0, "Transformations").
 *
 * @param node The node.
 * @param parent_transform Transform of the parent node (identity for root nodes).
 * @return parent_transform * local transform.
 */
glm::mat4 NodeTransform(const tinygltf::Node& node, const glm::mat4& parent_transform);

/**
 * @brief Computes the axis-aligned bounding box of all mesh positions of the default scene.
 *
 * Traverses the node hierarchy of the default scene (or the first scene) and transforms every vertex position that
 * is referenced (by the index buffer, if the primitive has one) into the scene's space. Quantized positions
 * (KHR_mesh_quantization) are dequantized. Each axis is clamped to [-kMaxSceneBounds, kMaxSceneBounds]. Malformed
 * accessors are skipped.
 *
 * @param model The glTF model.
 * @return The bounds in the glTF frame (y up), or no value if the scene has no readable vertex.
 */
std::optional<scene::Bounds> ComputeSceneBounds(const tinygltf::Model& model);

/**
 * @brief Matrix that maps the glTF frame of a model onto the OSI frame.
 *
 * glTF models (assets and extruded base polygons) are y up: x forward, y up, z right. The OSI frame is x forward,
 * y left, z up. The mapping is (x, y, z)_glTF -> (x, -z, y)_OSI.
 *
 * @return The rotation matrix.
 */
glm::mat4 GltfToOsiMatrix();

/**
 * @brief Maps a point from the glTF frame to the OSI frame, see GltfToOsiMatrix().
 * @param point The point in the glTF frame.
 * @return The point in the OSI frame.
 */
glm::vec3 GltfToOsi(const glm::vec3& point);

/**
 * @brief Maps an axis-aligned box from the glTF frame to the OSI frame, see GltfToOsiMatrix().
 * @param bounds The box in the glTF frame.
 * @return The box in the OSI frame.
 */
scene::Bounds GltfToOsi(const scene::Bounds& bounds);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_GLTF_BOUNDS_H_
