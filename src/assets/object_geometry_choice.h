// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_OBJECT_GEOMETRY_CHOICE_H_
#define VECOSIM_ASSETS_OBJECT_GEOMETRY_CHOICE_H_

#include <cstdint>

#include "osi_common.pb.h"
#include <glm/glm.hpp>

#include "assets/open_material_types.h"
#include "scene/scene_builder.h"

namespace vecosim::assets {

/**
 * @brief What a ground truth object is drawn as.
 *
 * The fallback chain: the asset the object references, then its extruded base polygon, then a box scaled to its
 * dimension.
 */
enum class ObjectGeometry : std::uint8_t {
    kAsset,        ///< The referenced asset.
    kBasePolygon,  ///< A prism extruded from the OSI base polygon.
    kDefaultBox    ///< A box scaled to the OSI dimension.
};

/// Extrusion height used for objects without a positive height, in meters.
constexpr float kDefaultExtrusionHeight = 1.0F;

/**
 * @brief Chooses the geometry of an object along the fallback chain.
 * @param asset_usable True if the object's asset was resolved and loaded.
 * @param has_base_polygon True if the object has a usable base polygon (see PolygonExtractor).
 * @return The geometry.
 */
ObjectGeometry ChooseObjectGeometry(bool asset_usable, bool has_base_polygon);

/**
 * @brief Height of the prism extruded from an object's base polygon.
 * @param dimension The object's OSI dimension.
 * @return The height, or kDefaultExtrusionHeight if the height is not positive, not finite or above 10 km.
 */
float ExtrusionHeight(const osi3::Dimension3d& dimension);

/**
 * @brief Size of the default box that stands in for an object, in the OSI axes (length, width, height).
 *
 * A dimension the message leaves out becomes one meter, so that an object without a stated size stays visible.
 *
 * @param dimension The object's OSI dimension.
 * @return The box size.
 */
glm::vec3 DefaultBoxSize(const osi3::Dimension3d& dimension);

/**
 * @brief Converts the bounding box an asset file declares into scene bounds.
 *
 * Both are in the OSI axes of the object, with the asset origin (bounding box center projected to the ground).
 *
 * @param bounding_box The box as the asset file declares it.
 * @return The box with ordered corners.
 */
scene::Bounds AssetBounds(const AssetBoundingBox& bounding_box);

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_OBJECT_GEOMETRY_CHOICE_H_
