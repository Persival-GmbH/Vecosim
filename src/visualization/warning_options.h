// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_WARNING_OPTIONS_H_
#define VECOSIM_VISUALIZATION_WARNING_OPTIONS_H_

#include "assets/open_material_problems.h"

namespace vecosim::visualization {

/**
 * @brief Which warnings of the 3D assets are reported, chosen on the "Warnings" page of the settings window.
 *
 * A disabled warning is not reported at all: its reports are dropped where they are made, the error mechanism itself is
 * not filtered. OpenGL- and Qt-free, so the Qt layer can use it.
 */
struct WarningOptions {
    bool invalid_asset_files = true;             ///< Summary of invalid OpenMATERIAL 3D asset (`.xoma`) files.
    bool invalid_material_mapping_files = true;  ///< Summary of invalid material mapping (`.xomm`) files.
    bool invalid_material_files = true;          ///< Summary of invalid material (`.xomp`) files and unknown material versions.
    bool missing_open_material = true;           ///< Notice that missing or corrupted OpenMATERIAL 3D materials are shown as tiles.

    /// Equality, e.g. to skip redundant updates.
    bool operator==(const WarningOptions& other) const {
        return invalid_asset_files == other.invalid_asset_files && invalid_material_mapping_files == other.invalid_material_mapping_files &&
               invalid_material_files == other.invalid_material_files && missing_open_material == other.missing_open_material;
    }

    /// Inequality.
    bool operator!=(const WarningOptions& other) const { return !(*this == other); }
};

/**
 * @brief The OpenMATERIAL 3D file summaries the options allow.
 * @param options The warning options.
 * @return The filter of the asset loader.
 */
inline assets::OpenMaterialReportFilter ToReportFilter(const WarningOptions& options) {
    assets::OpenMaterialReportFilter filter;
    filter.asset_files = options.invalid_asset_files;
    filter.material_mapping_files = options.invalid_material_mapping_files;
    filter.material_files = options.invalid_material_files;
    return filter;
}

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_WARNING_OPTIONS_H_
