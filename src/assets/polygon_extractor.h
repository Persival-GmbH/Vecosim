// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_POLYGON_EXTRACTOR_H_
#define VECOSIM_ASSETS_POLYGON_EXTRACTOR_H_

#include <vector>

#include "osi_common.pb.h"
#include <glm/glm.hpp>

namespace vecosim::assets {

/**
 * @brief Extracts the OSI `base_polygon` of an object.
 *
 * The base polygon is the 2D ground footprint of an object in its local frame: x forward, y left, origin at the
 * bounding box center, projected onto the xy plane. Ground truth polygons must not repeat the first point at the end;
 * a repeated point is tolerated.
 */
class PolygonExtractor {
   public:
    /**
     * @brief Extracts the base polygon of a moving object.
     * @param base The base of the object.
     * @param close_polygon True for ground truth, where the polygon is implicitly closed.
     * @return The polygon vertices, or an empty vector if the polygon has fewer than 3 points.
     */
    static std::vector<glm::vec2> ExtractFromBaseMoving(const osi3::BaseMoving& base, bool close_polygon = true);

    /**
     * @brief Extracts the base polygon of a stationary object.
     * @param base The base of the object.
     * @param close_polygon True for ground truth, where the polygon is implicitly closed.
     * @return The polygon vertices, or an empty vector if the polygon has fewer than 3 points.
     */
    static std::vector<glm::vec2> ExtractFromBaseStationary(const osi3::BaseStationary& base, bool close_polygon = true);

    /**
     * @brief Checks the OSI requirements of a polygon: at least 3 points, all finite.
     *
     * A ground truth polygon whose last point repeats the first one violates OSI but is accepted.
     *
     * @param polygon The polygon vertices.
     * @param close_polygon Whether the polygon is a closed ground truth polygon.
     * @return True if the polygon is usable.
     */
    static bool IsValidPolygon(const std::vector<glm::vec2>& polygon, bool close_polygon);

   private:
    template <typename BaseType>
    static std::vector<glm::vec2> ExtractPolygon(const BaseType& base, bool close_polygon);
};

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_POLYGON_EXTRACTOR_H_
