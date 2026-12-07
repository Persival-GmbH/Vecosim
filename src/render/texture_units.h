// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_TEXTURE_UNITS_H_
#define VECOSIM_RENDER_TEXTURE_UNITS_H_

#include <glad/glad.h>

namespace vecosim::render {

/**
 * @brief Fixed texture units of the samplers of the forward shading program.
 *
 * Every sampler has its own unit: samplers of different types on one unit make draw calls fail with
 * GL_INVALID_OPERATION (Mesa validates this for every active sampler, even on paths that are switched off by a
 * uniform). OpenGL 4.5 guarantees 16 samplers in the fragment stage, which the forward program uses up with the road
 * wetness map, and at least 80 units in all, so unit 16 is valid.
 */
struct TextureUnit {
    static constexpr GLint kBaseColor = 0;                ///< sampler2D u_base_color_texture.
    static constexpr GLint kMetallicRoughness = 1;        ///< sampler2D u_metallic_roughness_texture.
    static constexpr GLint kEmissive = 2;                 ///< sampler2D u_emissive_texture.
    static constexpr GLint kOcclusion = 3;                ///< sampler2D u_occlusion_texture.
    static constexpr GLint kMissingOpenMaterial = 4;      ///< sampler2D of the false color mode.
    static constexpr GLint kMissingOpenMaterialFile = 5;  ///< sampler2D of the false color mode.
    static constexpr GLint kIrradianceMap = 6;            ///< samplerCube of image-based lighting.
    static constexpr GLint kPrefilterMap = 7;             ///< samplerCube of image-based lighting.
    static constexpr GLint kBrdfLut = 8;                  ///< sampler2D of image-based lighting.
    static constexpr GLint kSpecular = 9;                 ///< sampler2D specular_sampler.
    static constexpr GLint kSpecularColor = 10;           ///< sampler2D specular_color_sampler.
    static constexpr GLint kNormal = 11;                  ///< sampler2D u_normal_texture.
    static constexpr GLint kShadowMap = 12;               ///< sampler2DArray shadow_map.
    static constexpr GLint kJointMatrices = 13;           ///< samplerBuffer joint_matrices_sampler.
    static constexpr GLint kClearcoat = 14;               ///< sampler2D clearcoat_sampler.
    static constexpr GLint kClearcoatRoughness = 15;      ///< sampler2D clearcoat_roughness_sampler.
    static constexpr GLint kRoadWetness = 16;             ///< sampler2DArray road_wetness_map.
    static constexpr GLint kSkyEnvironment = 0;           ///< samplerCube environment_map of the sky background.
    static constexpr GLint kCompositeAccumulation = 0;    ///< sampler2D accum of the composite pass (binding 0 in the shader).
    static constexpr GLint kCompositeRevealage = 1;       ///< sampler2D reveal of the composite pass (binding 1 in the shader).
    static constexpr GLint kCompositeMaterialId = 2;      ///< isampler2D material of the composite pass (binding 2 in the shader).
    static constexpr GLint kScreenColor = 0;              ///< sampler2D screen of the final screen pass.
    static constexpr GLint kScreenMaterialId = 1;         ///< isampler2D material_id_texture of the final screen pass.
    static constexpr GLint kWeatherSceneDepth = 0;        ///< sampler2DMS scene_depth of the haze and rain passes.
    static constexpr GLint kPointColormap = 0;            ///< sampler2D colormap of the sensor point clouds.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_TEXTURE_UNITS_H_
