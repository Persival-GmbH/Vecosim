// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/object_geometry_choice.h"

#include <cmath>

namespace vecosim::assets {

namespace {

constexpr double kDefaultBoxEdge = 1.0;
constexpr double kMaxExtrusionHeight = 1.0e4;

}  // namespace

ObjectGeometry ChooseObjectGeometry(const bool asset_usable, const bool has_base_polygon) {
    if (asset_usable) {
        return ObjectGeometry::kAsset;
    }
    return has_base_polygon ? ObjectGeometry::kBasePolygon : ObjectGeometry::kDefaultBox;
}

float ExtrusionHeight(const osi3::Dimension3d& dimension) {
    const double height = dimension.height();
    return std::isfinite(height) && height > 0.0 && height <= kMaxExtrusionHeight ? static_cast<float>(height) : kDefaultExtrusionHeight;
}

glm::vec3 DefaultBoxSize(const osi3::Dimension3d& dimension) {
    return {dimension.has_length() ? dimension.length() : kDefaultBoxEdge, dimension.has_width() ? dimension.width() : kDefaultBoxEdge,
            dimension.has_height() ? dimension.height() : kDefaultBoxEdge};
}

scene::Bounds AssetBounds(const AssetBoundingBox& bounding_box) {
    const glm::vec3 first(bounding_box.x.first, bounding_box.y.first, bounding_box.z.first);
    const glm::vec3 second(bounding_box.x.second, bounding_box.y.second, bounding_box.z.second);
    return {glm::min(first, second), glm::max(first, second)};
}

}  // namespace vecosim::assets
