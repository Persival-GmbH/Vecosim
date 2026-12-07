// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_OPEN_MATERIAL_TYPES_H_
#define VECOSIM_ASSETS_OPEN_MATERIAL_TYPES_H_

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace vecosim::assets {

/**
 * @brief Metadata common to all ASAM OpenMATERIAL 3D files.
 */
struct BaseMetadata {
    std::string name;                          ///< Display name.
    std::optional<std::string> description;    ///< Description.
    std::string uuid;                          ///< Unique identifier.
    std::string open_material_version;         ///< OpenMATERIAL 3D version the file follows, e.g. "1.0.0".
    std::vector<std::string> copyrights;       ///< Copyright notices.
    std::string license;                       ///< License, e.g. "MPL-2.0".
    std::vector<std::string> authors;          ///< Authors.
    std::optional<std::string> creation_date;  ///< Creation date (ISO 8601).
};

/**
 * @brief An OpenMATERIAL 3D version that Vecosim does not know, stated by a file it read anyway.
 *
 * Such a file is checked against the schema of the newest version Vecosim knows; newer versions usually only add
 * features, so most files still pass. Violations do not reject the file: Vecosim reads the parts it needs and reports
 * the file as an Info.
 */
struct UnknownVersion {
    std::string version;          ///< The stated version, e.g. "1.2.0".
    std::string schema_problems;  ///< First violation of the newest known schema; empty if that schema accepts the file.
};

/**
 * @brief Axis-aligned bounding box of an asset in the OSI axes (x forward, y left, z up), in meters.
 *
 * The origin of an asset is the center of its bounding box projected to the ground.
 */
struct AssetBoundingBox {
    std::pair<double, double> x {0.0, 0.0};  ///< Minimum and maximum along x.
    std::pair<double, double> y {0.0, 0.0};  ///< Minimum and maximum along y.
    std::pair<double, double> z {0.0, 0.0};  ///< Minimum and maximum along z.
};

/**
 * @brief One axle of a vehicle.
 */
struct Axle {
    double max_steering = 0.0;    ///< Maximum steering angle in radians.
    double wheel_diameter = 0.0;  ///< Wheel diameter in meters.
    double track_width = 0.0;     ///< Distance between the wheel center lines in meters.
    double position_x = 0.0;      ///< Longitudinal position relative to the bounding box center in meters.
    double position_z = 0.0;      ///< Vertical position relative to the bounding box center in meters.
};

/**
 * @brief Axles of a vehicle.
 */
struct Axles {
    Axle front_axle;                     ///< Front axle.
    Axle rear_axle;                      ///< Rear axle.
    std::vector<Axle> additional_axles;  ///< Further axles.
};

/**
 * @brief Driving performance of a vehicle.
 */
struct Performance {
    double max_speed = 0.0;         ///< Maximum speed in m/s.
    double max_acceleration = 0.0;  ///< Maximum acceleration in m/s².
    double max_deceleration = 0.0;  ///< Maximum deceleration in m/s².
};

/**
 * @brief Vehicle-specific asset data.
 */
struct VehicleClassData {
    std::string vehicle_category;  ///< Vehicle category, e.g. "car".
    Performance performance;       ///< Driving performance.
    Axles axles;                   ///< Axle configuration.
};

/**
 * @brief Assignment of an OpenMATERIAL 3D material texture to a material of the 3D model.
 */
struct MaterialTextureAssignment {
    std::string material_name;      ///< Material name in the glTF file.
    std::string texture_file_path;  ///< Material assignment texture, relative to the asset file.
};

/**
 * @brief Metadata of an asset (`.xoma`) file.
 */
struct AssetMetadata {
    BaseMetadata base;                                   ///< Common metadata.
    std::string asset_version;                           ///< Version of the asset.
    std::string model_creation_tool;                     ///< Tool the 3D model was created with.
    std::string modeling_method;                         ///< How the model was created, e.g. scanned.
    std::string validation_description;                  ///< How the asset was validated.
    std::string asset_type;                              ///< "object", "environment" or "scene"; empty if not stated (optional since 1.1).
    std::string object_class;                            ///< Object class, e.g. "vehicle".
    bool animated = false;                               ///< True if the asset is animated.
    std::string pbr_material_workflow;                   ///< PBR workflow, e.g. "metallic".
    int triangle_count = 0;                              ///< Number of triangles.
    int mesh_count = 0;                                  ///< Number of meshes.
    std::vector<std::string> texture_resolutions;        ///< Texture resolutions, e.g. "2K".
    std::string normal_map_format;                       ///< Normal map convention, e.g. "OpenGL".
    AssetBoundingBox bounding_box;                       ///< Bounding box (required by the schema).
    std::optional<VehicleClassData> vehicle_class_data;  ///< Vehicle data, only for vehicles.
};

/**
 * @brief A parsed and validated asset (`.xoma`) file.
 */
struct AssetFile {
    AssetMetadata metadata;                                               ///< Metadata.
    std::optional<std::string> material_mapping_uri;                      ///< Material mapping file, relative to the asset file.
    std::vector<MaterialTextureAssignment> material_texture_assignments;  ///< Material texture assignments.
    std::optional<UnknownVersion> unknown_version;                        ///< Set if the file states a version Vecosim does not know.
    nlohmann::json document;                                              ///< The complete validated JSON document, e.g. for display.
};

/**
 * @brief Metadata of a material mapping (`.xomm`) file.
 */
struct MaterialMappingMetadata {
    BaseMetadata base;            ///< Common metadata.
    std::string mapping_version;  ///< Version of the mapping.
};

/**
 * @brief One row of a material mapping table.
 */
struct MaterialMappingEntry {
    std::string material_name_or_rgb;  ///< Material name in the glTF file or an RGB code ("rgb:255;0;0").
    std::string material_file_path;    ///< Material (`.xomp`) file, relative to the mapping file.
    std::string description;           ///< Description of the material.
};

/**
 * @brief A parsed and validated material mapping (`.xomm`) file.
 */
struct MaterialMappingFile {
    MaterialMappingMetadata metadata;                    ///< Metadata.
    std::vector<MaterialMappingEntry> material_mapping;  ///< Mapping rows.
    std::optional<UnknownVersion> unknown_version;       ///< Set if the file states a version Vecosim does not know.
    nlohmann::json document;                             ///< The complete validated JSON document.
};

/**
 * @brief A validated material (`.xomp`) file.
 *
 * Materials stay raw JSON: the schema allows custom properties, and newer versions may add fields.
 */
struct MaterialFile {
    nlohmann::json document;                        ///< The complete validated JSON document.
    std::optional<UnknownVersion> unknown_version;  ///< Set if the file states a version Vecosim does not know.
};

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_OPEN_MATERIAL_TYPES_H_
