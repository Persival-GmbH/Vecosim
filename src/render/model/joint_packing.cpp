// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/joint_packing.h"

#include <iterator>

namespace vecosim::render {

PackedJointMatrices PackJointMatrices(const std::vector<JointRequest>& requests, const std::size_t max_matrices) {
    PackedJointMatrices packed;
    packed.matrices.emplace_back(1.0F);
    packed.offsets.reserve(requests.size());
    for (const auto& request : requests) {
        const bool usable = request.joint_matrices != nullptr && request.joint_count > 0 && request.joint_matrices->size() >= request.joint_count &&
                            packed.matrices.size() + request.joint_count <= max_matrices;
        if (!usable) {
            packed.offsets.push_back(-1);
            continue;
        }
        packed.offsets.push_back(static_cast<int>(packed.matrices.size()));
        const auto first = request.joint_matrices->begin();
        packed.matrices.insert(packed.matrices.end(), first, std::next(first, static_cast<std::ptrdiff_t>(request.joint_count)));
    }
    return packed;
}

}  // namespace vecosim::render
