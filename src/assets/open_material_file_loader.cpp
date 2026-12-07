// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/open_material_file_loader.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <regex>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json-schema.hpp>

#include "assets/embedded_schemas.h"

namespace vecosim::assets {

namespace {

using nlohmann::json;
using nlohmann::json_schema::json_validator;

/// The OpenMATERIAL 3D versions whose schemas are embedded, oldest first; the last one is used for unknown versions.
constexpr std::array<std::string_view, 2> kSupportedVersions {"1.0.0", "1.1.0"};

constexpr std::string_view NewestVersion() { return kSupportedVersions.back(); }

/// Largest OpenMATERIAL 3D file that is read, in bytes; real files are a few kilobytes.
constexpr std::uintmax_t kMaxOpenMaterialFileSize = 64ULL * 1024 * 1024;

/// Kinds of OpenMATERIAL 3D files with a schema.
enum class SchemaKind : std::uint8_t { kAsset, kMapping, kMaterial };

std::string_view SchemaPrefix(const SchemaKind kind) {
    switch (kind) {
        case SchemaKind::kAsset:
            return "asset_schema";
        case SchemaKind::kMapping:
            return "mapping_schema";
        case SchemaKind::kMaterial:
            return "material_schema";
    }
    return "";
}

/// File name of an embedded schema, e.g. "asset_schema_v1_0_0.json" for the asset schema of version 1.0.0.
std::string SchemaFileName(const SchemaKind kind, const std::string_view version) {
    std::string version_suffix(version);
    std::replace(version_suffix.begin(), version_suffix.end(), '.', '_');
    return std::string(SchemaPrefix(kind)) + "_v" + version_suffix + ".json";
}

std::string_view EmbeddedSchemaText(const std::string& file_name) {
    for (const auto& schema : schemas::kEmbeddedSchemas) {
        if (schema.file_name == file_name) {
            return schema.content;
        }
    }
    throw std::logic_error("The OpenMATERIAL 3D schema " + file_name + " is not embedded.");
}

/// Keeps the first schema violation, with the JSON pointer of the offending value.
class FirstErrorHandler final : public nlohmann::json_schema::basic_error_handler {
   public:
    void error(const json::json_pointer& pointer, const json& instance,
               const std::string& message) override {  // NOLINT(readability-identifier-naming): overrides the library's name
        basic_error_handler::error(pointer, instance, message);
        if (first_error_.empty()) {
            const std::string location = pointer.to_string();
            first_error_ = (location.empty() ? std::string("/") : location) + ": " + message;
        }
    }

    [[nodiscard]] const std::string& FirstError() const { return first_error_; }

   private:
    std::string first_error_;
};

/**
 * Checks the string formats of the schemas: as the validator does by default, and also `uri-reference`, which the
 * validator does not support. OpenMATERIAL 3D (from 1.1) uses `uri-reference` for file paths that may be relative or
 * absolute; its schema only recommends Unix-style paths, so a strict URI check would reject valid files, e.g. with a
 * space or a Windows path. Any path without control characters is accepted.
 */
void CheckStringFormat(const std::string& format, const std::string& value) {
    if (format == "uri-reference") {
        if (std::any_of(value.begin(), value.end(), [](const char character) { return static_cast<unsigned char>(character) < 0x20 || character == 0x7F; })) {
            throw std::invalid_argument("\"" + value + "\" contains a control character, so it is no file path.");
        }
        return;
    }
    nlohmann::json_schema::default_string_format_check(format, value);
}

/// Validators for one kind of file, one per supported version. Built once and reused for every file.
class SchemaValidators {
   public:
    explicit SchemaValidators(const SchemaKind kind) {
        for (const auto version : kSupportedVersions) {
            json schema = json::parse(EmbeddedSchemaText(SchemaFileName(kind, version)));
            validators_.emplace_back(std::string(version), json_validator(std::move(schema), nullptr, CheckStringFormat));
        }
    }

    /**
     * Validates a document against the schema of one supported version.
     * @return An empty string if the schema accepts the document, otherwise its first violation.
     */
    [[nodiscard]] std::string Validate(const json& document, const std::string_view version) const {
        const auto found = std::find_if(validators_.begin(), validators_.end(), [version](const auto& entry) { return entry.first == version; });
        if (found == validators_.end()) {
            throw std::logic_error("No OpenMATERIAL 3D schema for version " + std::string(version) + ".");
        }
        // The validator does not document thread safety for validate(), so files are validated one at a time.
        const std::lock_guard lock(mutex_);
        FirstErrorHandler handler;
        found->second.validate(document, handler);
        return handler ? handler.FirstError() : std::string();
    }

   private:
    std::vector<std::pair<std::string, json_validator>> validators_;
    mutable std::mutex mutex_;
};

const SchemaValidators& ValidatorsFor(const SchemaKind kind) {
    // Function-local statics are initialized once and thread-safe; each schema is compiled only on first use.
    switch (kind) {
        case SchemaKind::kAsset: {
            static const SchemaValidators kAsset(SchemaKind::kAsset);
            return kAsset;
        }
        case SchemaKind::kMapping: {
            static const SchemaValidators kMapping(SchemaKind::kMapping);
            return kMapping;
        }
        case SchemaKind::kMaterial:
            break;
    }
    static const SchemaValidators kMaterial(SchemaKind::kMaterial);
    return kMaterial;
}

json ReadJson(const std::filesystem::path& path) {
    // Only regular files of a sane size are read: a device or FIFO could block the worker forever, a huge file
    // exhaust the memory.
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        throw OpenMaterialError(OpenMaterialError::Code::kOpenFailed, "The file does not exist or is not a regular file.", path);
    }
    const auto file_size = std::filesystem::file_size(path, error);
    if (error || file_size > kMaxOpenMaterialFileSize) {
        throw OpenMaterialError(OpenMaterialError::Code::kOpenFailed, "The file is too large for an OpenMATERIAL 3D file.", path);
    }
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        throw OpenMaterialError(OpenMaterialError::Code::kOpenFailed, "The file cannot be opened.", path);
    }
    try {
        return json::parse(file);
    } catch (const json::parse_error& error) {
        throw OpenMaterialError(OpenMaterialError::Code::kParseFailed, std::string("The file is not valid JSON: ") + error.what(), path);
    }
}

/// The version the document states in `metadata.openMaterial3dVersion`, if it is a string.
std::optional<std::string> StatedVersion(const json& document) {
    const json::json_pointer pointer("/metadata/openMaterial3dVersion");
    if (!document.is_object() || !document.contains(pointer) || !document.at(pointer).is_string()) {
        return std::nullopt;
    }
    return document.at(pointer).get<std::string>();
}

bool IsKnownVersion(const std::string& version) { return std::find(kSupportedVersions.begin(), kSupportedVersions.end(), version) != kSupportedVersions.end(); }

/// Versions in the form the schemas require (semantic versioning, `x.y.z`).
bool IsWellFormedVersion(const std::string& version) {
    static const std::regex kPattern(R"(\d+\.\d+\.\d+)");
    return std::regex_match(version, kPattern);
}

/**
 * Validates a document for the version it states.
 *
 * A known version is validated against its own schema, and so is a missing or malformed version against the newest
 * schema, which then reports it; a violation throws. A well-formed version Vecosim does not know is checked against
 * the newest schema without throwing: newer versions usually only add features, and the caller reads what it needs.
 *
 * @return The unknown version with the violation of the newest schema, if the file states an unknown version.
 */
std::optional<UnknownVersion> ValidateForVersion(const json& document, const SchemaKind kind, const std::filesystem::path& path) {
    const std::optional<std::string> version = StatedVersion(document);
    if (version && !IsKnownVersion(*version) && IsWellFormedVersion(*version)) {
        return UnknownVersion {*version, ValidatorsFor(kind).Validate(document, NewestVersion())};
    }
    const std::string_view schema_version = version && IsKnownVersion(*version) ? std::string_view(*version) : NewestVersion();
    if (const std::string error = ValidatorsFor(kind).Validate(document, schema_version); !error.empty()) {
        throw OpenMaterialError(OpenMaterialError::Code::kInvalidSchema, "The file violates the OpenMATERIAL 3D " + std::string(schema_version) + " schema: " + error, path);
    }
    return std::nullopt;
}

template <typename T>
std::optional<T> Optional(const json& object, const char* key) {
    const auto found = object.find(key);
    return found == object.end() ? std::nullopt : std::optional<T>(found->get<T>());
}

// The metadata is informational: Vecosim does not use it to draw the asset. It is read leniently, so a file of a
// version Vecosim does not know is not rejected for a field that version dropped; files of known versions have every
// field their schema requires.
BaseMetadata ParseBaseMetadata(const json& metadata) {
    BaseMetadata base;
    base.name = Optional<std::string>(metadata, "name").value_or("");
    base.description = Optional<std::string>(metadata, "description");
    base.uuid = Optional<std::string>(metadata, "uuid").value_or("");
    base.open_material_version = Optional<std::string>(metadata, "openMaterial3dVersion").value_or("");
    base.copyrights = Optional<std::vector<std::string>>(metadata, "copyrights").value_or(std::vector<std::string> {});
    base.license = Optional<std::string>(metadata, "license").value_or("");
    base.authors = Optional<std::vector<std::string>>(metadata, "authors").value_or(std::vector<std::string> {});
    base.creation_date = Optional<std::string>(metadata, "creationDate");
    return base;
}

Axle ParseAxle(const json& axle) {
    return Axle {axle.at("maxSteering").get<double>(), axle.at("wheelDiameter").get<double>(), axle.at("trackWidth").get<double>(), axle.at("positionX").get<double>(),
                 axle.at("positionZ").get<double>()};
}

VehicleClassData ParseVehicleClassData(const json& data) {
    VehicleClassData vehicle;
    vehicle.vehicle_category = data.at("vehicleCategory").get<std::string>();
    const auto& performance = data.at("performance");
    vehicle.performance = {performance.at("maxSpeed").get<double>(), performance.at("maxAcceleration").get<double>(), performance.at("maxDeceleration").get<double>()};
    const auto& axles = data.at("axles");
    vehicle.axles.front_axle = ParseAxle(axles.at("frontAxle"));
    vehicle.axles.rear_axle = ParseAxle(axles.at("rearAxle"));
    if (const auto additional = axles.find("additionalAxles"); additional != axles.end()) {
        for (const auto& axle : *additional) {
            vehicle.axles.additional_axles.push_back(ParseAxle(axle));
        }
    }
    return vehicle;
}

std::pair<double, double> ParseRange(const json& range) { return {range.at(0).get<double>(), range.at(1).get<double>()}; }

AssetMetadata ParseAssetMetadata(const json& metadata) {
    AssetMetadata result;
    result.base = ParseBaseMetadata(metadata);
    result.asset_version = Optional<std::string>(metadata, "assetVersion").value_or("");
    result.model_creation_tool = Optional<std::string>(metadata, "modelCreationTool").value_or("");
    result.modeling_method = Optional<std::string>(metadata, "modelingMethod").value_or("");
    result.validation_description = Optional<std::string>(metadata, "validationDescription").value_or("");
    result.asset_type = Optional<std::string>(metadata, "assetType").value_or("");  // optional since OpenMATERIAL 3D 1.1
    result.object_class = Optional<std::string>(metadata, "objectClass").value_or("");
    result.animated = Optional<bool>(metadata, "animated").value_or(false);
    result.pbr_material_workflow = Optional<std::string>(metadata, "pbrMaterialWorkflow").value_or("");
    result.triangle_count = Optional<int>(metadata, "triangleCount").value_or(0);
    result.mesh_count = Optional<int>(metadata, "meshCount").value_or(0);
    result.texture_resolutions = Optional<std::vector<std::string>>(metadata, "textureResolutions").value_or(std::vector<std::string> {});
    result.normal_map_format = Optional<std::string>(metadata, "normalMapFormat").value_or("");
    // The bounding box places the model, so it is required in every version.
    const auto& bounding_box = metadata.at("boundingBox");
    result.bounding_box = {ParseRange(bounding_box.at("x")), ParseRange(bounding_box.at("y")), ParseRange(bounding_box.at("z"))};
    if (const auto vehicle = metadata.find("vehicleClassData"); vehicle != metadata.end()) {
        result.vehicle_class_data = ParseVehicleClassData(*vehicle);
    }
    return result;
}

/**
 * Runs a parser on a validated document. A structure the parser does not expect is a schema problem for a known
 * version; for an unknown version, it means the file lacks what Vecosim needs to read it.
 */
template <typename Parser>
auto ParseValidated(const json& document, const std::optional<UnknownVersion>& unknown_version, const std::filesystem::path& path, Parser parser) {
    try {
        return parser(document);
    } catch (const json::exception& error) {
        if (unknown_version) {
            std::string message =
                "OpenMATERIAL 3D " + unknown_version->version + " is a version Vecosim does not know, and the file lacks what Vecosim needs to read it: " + error.what();
            if (!unknown_version->schema_problems.empty()) {
                message += " (OpenMATERIAL 3D " + std::string(NewestVersion()) + " schema: " + unknown_version->schema_problems + ")";
            }
            throw OpenMaterialError(OpenMaterialError::Code::kInvalidVersion, message, path);
        }
        throw OpenMaterialError(OpenMaterialError::Code::kInvalidSchema, std::string("Unexpected file content: ") + error.what(), path);
    }
}

}  // namespace

OpenMaterialError::OpenMaterialError(const Code code, const std::string& message, std::filesystem::path path) : std::runtime_error(message), code_(code), path_(std::move(path)) {}

std::vector<std::string_view> SupportedOpenMaterialVersions() { return {kSupportedVersions.begin(), kSupportedVersions.end()}; }

AssetFile LoadAssetFile(const std::filesystem::path& path) {
    json document = ReadJson(path);
    std::optional<UnknownVersion> unknown_version = ValidateForVersion(document, SchemaKind::kAsset, path);
    AssetFile asset = ParseValidated(document, unknown_version, path, [](const json& content) {
        AssetFile parsed;
        parsed.metadata = ParseAssetMetadata(content.at("metadata"));
        parsed.material_mapping_uri = Optional<std::string>(content, "materialMappingUri");
        if (const auto assignments = content.find("materialTextureAssignment"); assignments != content.end()) {
            for (const auto& assignment : *assignments) {
                parsed.material_texture_assignments.push_back({assignment.at(0).get<std::string>(), assignment.at(1).get<std::string>()});
            }
        }
        return parsed;
    });
    asset.unknown_version = std::move(unknown_version);
    asset.document = std::move(document);
    return asset;
}

MaterialMappingFile LoadMaterialMappingFile(const std::filesystem::path& path) {
    json document = ReadJson(path);
    std::optional<UnknownVersion> unknown_version = ValidateForVersion(document, SchemaKind::kMapping, path);
    MaterialMappingFile mapping = ParseValidated(document, unknown_version, path, [](const json& content) {
        MaterialMappingFile parsed;
        const auto& metadata = content.at("metadata");
        parsed.metadata.base = ParseBaseMetadata(metadata);
        parsed.metadata.mapping_version = Optional<std::string>(metadata, "mappingVersion").value_or("");
        for (const auto& row : content.at("materialMapping")) {
            parsed.material_mapping.push_back({row.at(0).get<std::string>(), row.at(1).get<std::string>(), row.at(2).get<std::string>()});
        }
        return parsed;
    });
    mapping.unknown_version = std::move(unknown_version);
    mapping.document = std::move(document);
    return mapping;
}

MaterialFile LoadMaterialFile(const std::filesystem::path& path) {
    MaterialFile material;
    material.document = ReadJson(path);
    material.unknown_version = ValidateForVersion(material.document, SchemaKind::kMaterial, path);
    return material;
}

}  // namespace vecosim::assets
