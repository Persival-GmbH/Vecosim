// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ABOUT_BUNDLED_SENSOR_MODELS_H_
#define VECOSIM_ABOUT_BUNDLED_SENSOR_MODELS_H_

#include <vector>

#include "about/third_party_components.h"

namespace vecosim::about {

/**
 * @brief Returns the sensor models shipped with Vecosim as FMUs, for the section "Bundled sensor
 * models" of the About dialog.
 *
 * They are no third-party libraries of Vecosim, but separate programs under their own licenses, shipped unchanged next
 * to it; their licenses must be visible all the same. Each is described with the fields of a third-party component:
 * the license is an SPDX expression (a `LicenseRef-` for a license of its own), the license file and the source folder
 * are relative to the source tree's root.
 *
 * @return The sensor models.
 */
const std::vector<ThirdPartyComponent>& BundledSensorModels();

}  // namespace vecosim::about

#endif  // VECOSIM_ABOUT_BUNDLED_SENSOR_MODELS_H_
