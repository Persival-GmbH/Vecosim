// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/false_color.h"

#include <array>
#include <cmath>
#include <cstddef>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace vecosim::render {

namespace {

constexpr std::uint32_t kFnvOffsetBasis = 2166136261U;
constexpr std::uint32_t kFnvPrime = 16777619U;
constexpr std::uint32_t kIdOffsetRange = 1000U;
constexpr float kMaximumChannel = 255.0F;

std::uint8_t ToByte(const float channel) { return static_cast<std::uint8_t>(std::lround(glm::clamp(channel, 0.0F, 1.0F) * kMaximumChannel)); }

}  // namespace

FalseColorSwitches SwitchesOf(const FalseColorMode mode) {
    FalseColorSwitches switches;
    switches.primitive_id = mode == FalseColorMode::kPrimitiveId;
    switches.geometry_id = mode == FalseColorMode::kGeometryId;
    switches.material_id = mode == FalseColorMode::kMaterialId;
    switches.open_material_existence = mode == FalseColorMode::kOpenMaterialExistence;
    switches.open_material_id = mode == FalseColorMode::kOpenMaterialId;
    return switches;
}

MaterialFalseColor ModelFalseColors::For(const int material) const {
    if (material < 0 || static_cast<std::size_t>(material) >= materials.size()) {
        return {};
    }
    return materials[static_cast<std::size_t>(material)];
}

int FalseColorIdOffset(const std::string_view model_key) {
    std::uint32_t hash = kFnvOffsetBasis;
    for (const char character : model_key) {
        hash ^= static_cast<std::uint8_t>(character);
        hash *= kFnvPrime;
    }
    return static_cast<int>(hash % kIdOffsetRange);
}

int GeometryId(const int mesh, const int id_offset) { return mesh + 1 + id_offset; }

int MaterialId(const int material, const int id_offset) { return material + 1 + id_offset; }

std::vector<std::uint8_t> TwoColorCheckerImage(const int width, const int height, const glm::vec3& first_color, const glm::vec3& second_color) {
    const std::array<std::uint8_t, 3> first {ToByte(first_color.r), ToByte(first_color.g), ToByte(first_color.b)};
    const std::array<std::uint8_t, 3> second {ToByte(second_color.r), ToByte(second_color.g), ToByte(second_color.b)};
    std::vector<std::uint8_t> image;
    if (width <= 0 || height <= 0) {
        return image;
    }
    image.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * first.size());
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool use_second = (x < width / 2) != (y < height / 2);
            const auto& color = use_second ? second : first;
            image.insert(image.end(), color.begin(), color.end());
        }
    }
    return image;
}

glm::mat4 TileViewMatrix(const TileAxis axis) {
    const glm::vec3 origin(0.0F);
    switch (axis) {
        case TileAxis::kPositiveX:
            return glm::lookAt(glm::vec3(1.0F, 0.0F, 0.0F), origin, glm::vec3(0.0F, 1.0F, 0.0F));
        case TileAxis::kPositiveY:
            return glm::lookAt(glm::vec3(0.0F, 1.0F, 0.0F), origin, glm::vec3(0.0F, 0.0F, 1.0F));
        case TileAxis::kPositiveZ:
            break;
    }
    return glm::lookAt(glm::vec3(0.0F, 0.0F, 1.0F), origin, glm::vec3(0.0F, 1.0F, 0.0F));
}

void ApplyFalseColorMode(const ProgramUniforms& uniforms, const FalseColorMode mode) {
    const FalseColorSwitches switches = SwitchesOf(mode);
    glUniform1i(uniforms.color_by_primitive_id, switches.primitive_id ? 1 : 0);
    glUniform1i(uniforms.color_by_geometry_id, switches.geometry_id ? 1 : 0);
    glUniform1i(uniforms.color_by_material_id, switches.material_id ? 1 : 0);
    glUniform1i(uniforms.color_by_open_material_existence, switches.open_material_existence ? 1 : 0);
    glUniform1i(uniforms.color_by_open_material_id, switches.open_material_id ? 1 : 0);
    if (mode == FalseColorMode::kOff) {
        return;
    }
    static const glm::mat4 kTileViewX = TileViewMatrix(TileAxis::kPositiveX);
    static const glm::mat4 kTileViewY = TileViewMatrix(TileAxis::kPositiveY);
    static const glm::mat4 kTileViewZ = TileViewMatrix(TileAxis::kPositiveZ);
    glUniformMatrix4fv(uniforms.camera_positive_x, 1, GL_FALSE, glm::value_ptr(kTileViewX));
    glUniformMatrix4fv(uniforms.camera_positive_y, 1, GL_FALSE, glm::value_ptr(kTileViewY));
    glUniformMatrix4fv(uniforms.camera_positive_z, 1, GL_FALSE, glm::value_ptr(kTileViewZ));
}

void UploadFalseColorIds(const ProgramUniforms& uniforms, const int geometry_id, const int material_id, const MaterialFalseColor& material) {
    glUniform1i(uniforms.geometry_id, geometry_id);
    glUniform1i(uniforms.material_id, material_id);
    glUniform1i(uniforms.is_open_material_exist, material.open_material_existence);
    glUniform3fv(uniforms.open_material_id_color, 1, glm::value_ptr(material.open_material_id_color));
}

}  // namespace vecosim::render
