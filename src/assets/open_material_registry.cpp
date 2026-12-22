// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/open_material_registry.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "assets/open_material_file_loader.h"

namespace vecosim::assets {

namespace {

/// A float in [0, 1) from the 23 low bits of a hash, built bit by bit so that it is the same on every platform.
float UnitFloatFromBits(const std::uint32_t hash) {
    constexpr std::uint32_t kExponentOfOne = 127U << 23U;
    constexpr std::uint32_t kMantissaMask = 0x7FFFFFU;
    const std::uint32_t bits = kExponentOfOne | (hash & kMantissaMask);
    float value = 0.0F;
    static_assert(sizeof(value) == sizeof(bits), "IEEE-754 single precision floats are required");
    std::memcpy(&value, &bits, sizeof(value));
    return value - 1.0F;
}

/// The metadata field of a material, or an empty string; null stands for a missing material.
std::string MetadataString(const nlohmann::json* material, const std::string& field) {
    if (material == nullptr || !material->is_object()) {
        return "";
    }
    const auto metadata = material->find("metadata");
    if (metadata == material->end() || !metadata->is_object()) {
        return "";
    }
    const auto value = metadata->find(field);
    return value != metadata->end() && value->is_string() ? value->get<std::string>() : "";
}

OpenMaterialExistence ExistenceOf(const nlohmann::json* material) {
    if (material == nullptr) {
        return OpenMaterialExistence::kMissing;
    }
    return MetadataString(material, "uuid").empty() ? OpenMaterialExistence::kInvalid : OpenMaterialExistence::kValid;
}

const nlohmann::json* Pointer(const std::optional<nlohmann::json>& material) { return material.has_value() ? &*material : nullptr; }

}  // namespace

std::string ExtractMetadataString(const std::optional<nlohmann::json>& material, const std::string& field) { return MetadataString(Pointer(material), field); }

OpenMaterialExistence DetermineExistenceStatus(const std::optional<nlohmann::json>& material) { return ExistenceOf(Pointer(material)); }

glm::vec3 HashUuidToColor(const std::string& material_uuid) {
    // Constants of an xxHash-inspired hash (https://xxhash.com/).
    constexpr std::uint32_t kPrime1 = 1182219877U;
    constexpr std::uint32_t kPrime2 = 2246822519U;
    constexpr std::uint32_t kPrime3 = 3266489917U;
    constexpr std::uint32_t kPrime4 = 668265263U;
    constexpr std::uint32_t kPrime5 = 374761393U;

    // One 32-bit hash per channel, each seeded and mixed differently.
    std::uint32_t red = kPrime5;
    std::uint32_t green = kPrime2;
    std::uint32_t blue = kPrime3;
    for (const char character : material_uuid) {
        const auto byte = static_cast<std::uint8_t>(character);
        red = ((red ^ byte) * kPrime1) ^ (red >> 15U);
        green = ((green ^ byte) * kPrime2) ^ (green >> 13U);
        blue = ((blue ^ byte) * kPrime3) ^ (blue >> 11U);
    }

    red ^= red >> 16U;
    red *= kPrime4;
    red ^= red >> 13U;

    green ^= green >> 17U;
    green *= kPrime5;
    green ^= green >> 11U;

    blue ^= blue >> 15U;
    blue *= kPrime1;
    blue ^= blue >> 14U;

    return {UnitFloatFromBits(red), UnitFloatFromBits(green), UnitFloatFromBits(blue)};
}

namespace {

glm::vec3 IdColorOf(const nlohmann::json* material) {
    const std::string uuid = MetadataString(material, "uuid");
    if (!uuid.empty()) {
        return HashUuidToColor(uuid);
    }
    return material != nullptr ? kInvalidOpenMaterialIdColor : kMissingOpenMaterialIdColor;
}

}  // namespace

glm::vec3 OpenMaterialIdColor(const std::optional<nlohmann::json>& material) { return IdColorOf(Pointer(material)); }

OpenMaterialRegistry::OpenMaterialRegistry(std::shared_ptr<OpenMaterialProblemCollector> problems, FileStampReader stamp_reader)
    : problems_(std::move(problems)), stamp_reader_(std::move(stamp_reader)) {
    if (!problems_) {
        throw std::invalid_argument("OpenMaterialRegistry needs a problem collector.");
    }
    if (!stamp_reader_) {
        throw std::invalid_argument("OpenMaterialRegistry needs a file stamp reader.");
    }
}

OpenMaterialRegistry::Material OpenMaterialRegistry::Load(const std::filesystem::path& file) {
    const std::string key = file.lexically_normal().u8string();
    {
        const std::lock_guard lock(mutex_);
        if (const auto found = files_.find(key); found != files_.end()) {
            return found->second;
        }
    }
    // Loaded without holding the lock, so that the workers validate different files in parallel. Two workers may load
    // the same file at the same time; the first result is kept and the problem collector lists the file once.
    Material material;
    // Stamped before it is read, so that a change while (or after) it is read shows up as a change of the file.
    const StampedFile stamped {std::filesystem::u8path(key), stamp_reader_(std::filesystem::u8path(key))};
    material.files.push_back(stamped);
    try {
        MaterialFile loaded = LoadMaterialFile(file);
        if (loaded.unknown_version) {
            problems_->Add(OpenMaterialProblem::kUnknownMaterialVersion, key, UnknownVersionReason(*loaded.unknown_version));
            material.problem = true;
        }
        material.document = std::make_shared<const nlohmann::json>(std::move(loaded.document));
    } catch (const OpenMaterialError& error) {
        // The material exists but is invalid; an empty object has no UUID.
        problems_->Add(OpenMaterialProblem::kInvalidMaterialFile, key, error.what());
        material.problem = true;
        material.document = std::make_shared<const nlohmann::json>(nlohmann::json::object());
    }

    const std::lock_guard lock(mutex_);
    const std::string uuid = MetadataString(material.document.get(), "uuid");
    if (!uuid.empty()) {
        // Materials with the same UUID are the same material; the document comes from the first file, which a model
        // using it then depends on too.
        const SharedDocument& shared = by_uuid_.try_emplace(uuid, SharedDocument {material.document, stamped}).first->second;
        material.document = shared.document;
        if (shared.source.file != stamped.file) {
            material.files.push_back(shared.source);
        }
    }
    return files_.try_emplace(key, std::move(material)).first->second;
}

OpenMaterialAssignments OpenMaterialRegistry::Resolve(const tinygltf::Model& gltf, const std::optional<MaterialMappingFile>& mapping, const std::filesystem::path& mapping_file) {
    OpenMaterialAssignments result;
    result.materials.resize(gltf.materials.size());
    // Without (valid) mapping, all materials are missing.
    result.incomplete = !mapping.has_value();
    if (!mapping.has_value()) {
        return result;
    }
    const auto& rows = mapping->material_mapping;
    for (std::size_t index = 0; index < gltf.materials.size(); ++index) {
        const std::string& name = gltf.materials[index].name;
        const auto row = std::find_if(rows.begin(), rows.end(), [&name](const MaterialMappingEntry& entry) { return entry.material_name_or_rgb == name; });
        if (row == rows.end()) {
            result.incomplete = true;
            continue;
        }
        std::filesystem::path material_file = std::filesystem::u8path(row->material_file_path);
        if (!material_file.is_absolute()) {
            material_file = mapping_file.parent_path() / material_file;
        }
        const Material loaded = Load(material_file);
        for (const auto& stamped : loaded.files) {
            const auto same_file = [&stamped](const StampedFile& listed) { return listed.file == stamped.file; };
            if (std::none_of(result.material_files.begin(), result.material_files.end(), same_file)) {
                result.material_files.push_back(stamped);
            }
        }
        result.file_problems = result.file_problems || loaded.problem;
        OpenMaterialAssignment& assignment = result.materials[index];
        assignment.material = loaded.document;
        assignment.existence = ExistenceOf(assignment.material.get());
        assignment.id_color = IdColorOf(assignment.material.get());
        result.incomplete = result.incomplete || assignment.existence != OpenMaterialExistence::kValid;
    }
    return result;
}

void OpenMaterialRegistry::Clear() {
    const std::lock_guard lock(mutex_);
    files_.clear();
    by_uuid_.clear();
}

}  // namespace vecosim::assets
