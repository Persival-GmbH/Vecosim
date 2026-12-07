// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/coordinate_frames.h"

#include <glm/gtc/matrix_transform.hpp>

namespace vecosim::render {

glm::mat4 GltfToOsiMatrix() {
    // Columns are the images of the glTF axes: x -> x, y (up) -> z, z (right) -> -y.
    return {glm::vec4(1.0F, 0.0F, 0.0F, 0.0F), glm::vec4(0.0F, 0.0F, 1.0F, 0.0F), glm::vec4(0.0F, -1.0F, 0.0F, 0.0F), glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)};
}

glm::vec3 OsiToGltf(const glm::vec3& osi_vector) { return {osi_vector.x, osi_vector.z, -osi_vector.y}; }

glm::vec3 GltfToOsi(const glm::vec3& gltf_vector) { return {gltf_vector.x, -gltf_vector.z, gltf_vector.y}; }

glm::mat4 GltfObjectModelMatrix(const ObjectPose& pose, const glm::vec3& model_scale, const float ground_origin_height) {
    const glm::mat3 rotation = OsiRotationMatrix(pose.yaw, pose.pitch, pose.roll);
    const glm::vec3 origin = pose.position - (ground_origin_height / 2.0F) * rotation[2];
    glm::mat4 model_matrix = glm::translate(glm::mat4(1.0F), origin);
    model_matrix = model_matrix * glm::mat4(rotation);
    model_matrix = model_matrix * GltfToOsiMatrix();
    return glm::scale(model_matrix, model_scale);
}

glm::vec3 GltfScaleForDimension(const float length, const float width, const float height) { return {length, height, width}; }

}  // namespace vecosim::render
