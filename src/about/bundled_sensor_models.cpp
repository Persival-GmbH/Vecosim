// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/bundled_sensor_models.h"

namespace vecosim::about {

const std::vector<ThirdPartyComponent>& BundledSensorModels() {
    // The version is the one of the FMU's model description; keep it in sync with bundled/lidar_32layer/README.md.
    static const std::vector<ThirdPartyComponent> kModels {
        {"Lidar 32 layer",
         "0.6.0",
         "LicenseRef-Persival-lidar-32layer",
         "Persival's free sensor model of a generic 32-layer spinning lidar, shipped unchanged as the bundled OSMP FMU lidar_32layer.fmu. "
         "Closed source; it runs on NVIDIA GPUs only.",
         "https://github.com/Persival-GmbH/standardized-co-simulation-demo",
         {"bundled/lidar_32layer/LICENSE.md"},
         "bundled/lidar_32layer"},
    };
    return kModels;
}

}  // namespace vecosim::about
