// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/point_cloud/point_cloud_geometry.h"

#include <algorithm>
#include <cmath>

namespace vecosim::render {

std::size_t PointBufferCapacity(const std::size_t allocated, const std::size_t required) {
    if (required <= allocated) {
        return allocated;
    }
    return required + (required / 2);
}

float DevicePointSize(const float size_pixels, const float device_pixel_ratio, const float minimum_size, const float maximum_size) {
    const float ratio = device_pixel_ratio > 0.0F && std::isfinite(device_pixel_ratio) ? device_pixel_ratio : 1.0F;
    const float size = std::isfinite(size_pixels) ? size_pixels * ratio : minimum_size;
    return std::clamp(size, minimum_size, std::max(minimum_size, maximum_size));
}

}  // namespace vecosim::render
