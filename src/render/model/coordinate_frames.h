// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_COORDINATE_FRAMES_H_
#define VECOSIM_RENDER_MODEL_COORDINATE_FRAMES_H_

#include <glm/glm.hpp>

#include "scene/osi_rotation.h"

namespace vecosim::render {

/**
 * @brief Conversion between the frame of glTF models and the OSI world frame the scene is rendered in.
 *
 * The scene, the camera and the lighting use the OSI world frame: x forward, y left, z up. glTF models are y-up; the
 * object models of a scene are authored with x forward, y up and z to the right. A model point (x, y, z) therefore
 * lies at (x, -z, y) in OSI axes. This is a proper rotation (+90 degrees about x), so it keeps the handedness and the
 * winding order of the triangles.
 *
 * @return The 4x4 matrix mapping glTF model coordinates onto OSI axes.
 */
glm::mat4 GltfToOsiMatrix();

/**
 * @param osi_vector A vector in the OSI frame.
 * @return The same vector in the glTF model frame (x, z, -y).
 */
glm::vec3 OsiToGltf(const glm::vec3& osi_vector);

/**
 * @param gltf_vector A vector in the glTF model frame.
 * @return The same vector in the OSI frame (x, -z, y).
 */
glm::vec3 GltfToOsi(const glm::vec3& gltf_vector);

/// Rotation of an OSI orientation, shared with the scene math (see scene::OsiRotationMatrix()).
using scene::OsiRotationMatrix;

/**
 * @brief Pose of an object in the OSI world frame.
 */
struct ObjectPose {
    glm::vec3 position {0.0F};  ///< Position of the object (center of its bounding box), in meters.
    float yaw = 0.0F;           ///< Yaw in radians.
    float pitch = 0.0F;         ///< Pitch in radians.
    float roll = 0.0F;          ///< Roll in radians.
};

/**
 * @brief Model matrix of a glTF model placed at an object pose.
 *
 * Composes T(position') * R(yaw, pitch, roll) * GltfToOsiMatrix() * S(model_scale). The scale is given in the glTF
 * model frame, i.e. (length, height, width) to stretch a model to an object's dimension.
 *
 * Models of the scene's 3D asset convention have their origin at the bottom center of their bounding box, while the
 * OSI position is the center of the bounding box. For such models pass their (unscaled) height; the origin is then
 * moved down by half of it along the object's rotated z axis: position' = position - height / 2 * R * (0, 0, 1). Pass 0
 * for models whose origin is the bounding box center.
 *
 * @param pose The object pose.
 * @param model_scale Scale in the glTF model frame.
 * @param ground_origin_height Height of a model with its origin on the ground, 0 otherwise.
 * @return The model matrix, mapping glTF model coordinates to OSI world coordinates.
 */
glm::mat4 GltfObjectModelMatrix(const ObjectPose& pose, const glm::vec3& model_scale = glm::vec3(1.0F), float ground_origin_height = 0.0F);

/**
 * @brief Scale that stretches a model to an object's dimension.
 * @param length Length (OSI x extent) in meters.
 * @param width Width (OSI y extent) in meters.
 * @param height Height (OSI z extent) in meters.
 * @return The scale in the glTF model frame: (length, height, width).
 */
glm::vec3 GltfScaleForDimension(float length, float width, float height);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_COORDINATE_FRAMES_H_
