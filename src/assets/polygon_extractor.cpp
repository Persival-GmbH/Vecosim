// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/polygon_extractor.h"

#include <algorithm>
#include <cmath>

namespace vecosim::assets {

namespace {

constexpr std::size_t kMinimumPolygonPoints = 3;
// Extrusion runs on the GUI thread and triangulation is quadratic in the worst case, so larger polygons fall back to
// a box. Real object outlines have tens of points.
constexpr std::size_t kMaximumPolygonPoints = 1000;

}  // namespace

std::vector<glm::vec2> PolygonExtractor::ExtractFromBaseMoving(const osi3::BaseMoving& base, const bool close_polygon) { return ExtractPolygon(base, close_polygon); }

std::vector<glm::vec2> PolygonExtractor::ExtractFromBaseStationary(const osi3::BaseStationary& base, const bool close_polygon) { return ExtractPolygon(base, close_polygon); }

template <typename BaseType>
std::vector<glm::vec2> PolygonExtractor::ExtractPolygon(const BaseType& base, const bool close_polygon) {
    std::vector<glm::vec2> polygon;
    if (static_cast<std::size_t>(base.base_polygon_size()) < kMinimumPolygonPoints) {
        return polygon;
    }
    polygon.reserve(static_cast<std::size_t>(base.base_polygon_size()));
    for (const auto& point : base.base_polygon()) {
        polygon.emplace_back(static_cast<float>(point.x()), static_cast<float>(point.y()));
    }
    if (!IsValidPolygon(polygon, close_polygon)) {
        polygon.clear();
    }
    return polygon;
}

bool PolygonExtractor::IsValidPolygon(const std::vector<glm::vec2>& polygon, const bool /*close_polygon*/) {
    // A closed ground truth polygon must not repeat its first point (OSI), but a repeated point is tolerated: the
    // extrusion skips zero-length edges. So only the number of points and their finiteness decide.
    const auto is_finite = [](const glm::vec2& point) { return std::isfinite(point.x) && std::isfinite(point.y); };
    return polygon.size() >= kMinimumPolygonPoints && polygon.size() <= kMaximumPolygonPoints && std::all_of(polygon.begin(), polygon.end(), is_finite);
}

}  // namespace vecosim::assets
