// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_MODEL_DIRECTORY_H_
#define VECOSIM_SSP_MODEL_DIRECTORY_H_

#include <filesystem>
#include <string_view>

#include "ssp/ssd_document.h"

namespace vecosim::ssp {

/**
 * @brief The folder that relative `model_reference` paths of a live stream are resolved against, as far as
 * possible without knowing the scenario.
 *
 * The folder of the producing component's path parameter if it has exactly one (a parameter listed in Vecosim's
 * `vc:Paths`): the parameter itself if it names an existing folder, else its parent folder (e.g. the folder of
 * a scenario file). Otherwise, and for an unknown component, the folder of the SSD.
 *
 * @param document The system.
 * @param component The producing component of the ground-truth source.
 * @param ssd_directory The folder of the SSD.
 * @return The folder.
 */
std::filesystem::path ModelBaseDirectory(const SsdDocument& document, std::string_view component, const std::filesystem::path& ssd_directory);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_MODEL_DIRECTORY_H_
