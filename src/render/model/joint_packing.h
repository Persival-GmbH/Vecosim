// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_JOINT_PACKING_H_
#define VECOSIM_RENDER_MODEL_JOINT_PACKING_H_

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>

namespace vecosim::render {

/// Most joint matrices of one frame: OpenGL guarantees buffer textures of 65536 texels, four per matrix.
inline constexpr std::size_t kMaxJointMatrices = 16384;

/**
 * @brief The joint matrices one drawn model asks for.
 */
struct JointRequest {
    const std::vector<glm::mat4>* joint_matrices = nullptr;  ///< The model's joint matrices (ModelPose::joint_matrices), or nullptr.
    std::size_t joint_count = 0;                             ///< Number of joints of all skins of the model.
};

/**
 * @brief The joint matrices of all drawn models of a frame, packed into one buffer.
 */
struct PackedJointMatrices {
    std::vector<glm::mat4> matrices;  ///< The buffer; starts with one identity matrix, so it is never empty.
    std::vector<int> offsets;         ///< Per request: index of its first matrix, or -1 if its skins are not applied.
};

/**
 * @brief Packs the joint matrices of the drawn models into one buffer.
 *
 * A request gets an offset if its model has joints and it provides at least that many matrices; the first joint_count
 * matrices are packed. Requests that would exceed @p max_matrices are not packed (their skins are not applied).
 *
 * @param requests One request per drawn model.
 * @param max_matrices Size limit of the buffer, in matrices.
 * @return The buffer and the offsets.
 */
PackedJointMatrices PackJointMatrices(const std::vector<JointRequest>& requests, std::size_t max_matrices = kMaxJointMatrices);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_JOINT_PACKING_H_
