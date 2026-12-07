// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_POLYGON_GLTF_GENERATOR_H_
#define VECOSIM_ASSETS_POLYGON_GLTF_GENERATOR_H_

#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "assets/gltf_model.h"

namespace vecosim::assets {

/**
 * @brief Generates in-memory glTF models of extruded base polygons.
 */
class PolygonGltfGenerator {
   public:
    /**
     * @brief Extrudes a 2D polygon to a prism.
     *
     * The polygon is in the OSI object frame (x forward, y left). Like asset models, the result is in the glTF frame
     * (y up): an OSI point (x, y) becomes (x, ±height / 2, -y), so the prism is centered on the origin, which is the
     * bounding box center of the OSI object. Top and bottom faces are triangulated with earcut; each side wall has its
     * own vertices for flat shading, with outward normals (clockwise polygons are reversed first). The material is a
     * double-sided, rough, non-metallic white. Consecutive duplicate points (e.g. a repeated first point) are skipped.
     *
     * Layout: buffer 0 holds positions (accessor 0, float VEC3), normals (accessor 1, float VEC3) and indices
     * (accessor 2, uint32 SCALAR); one mesh with one triangle primitive, one node, one scene.
     *
     * @param polygon_points The polygon vertices in the OSI object frame.
     * @param height The height of the prism in meters.
     * @return The model, or no value if the polygon has fewer than 3 distinct points, no area or non-finite values.
     */
    static std::optional<tinygltf::Model> Generate(const std::vector<glm::vec2>& polygon_points, float height);
};

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_POLYGON_GLTF_GENERATOR_H_
