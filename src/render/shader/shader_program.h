// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADER_SHADER_PROGRAM_H_
#define VECOSIM_RENDER_SHADER_SHADER_PROGRAM_H_

#include <map>
#include <optional>
#include <string>

#include <glad/glad.h>

#include "render/gl/unique_gl_name.h"

namespace vecosim::render {

/// Deletes shader objects.
struct ShaderTraits {
    /// @param name Name of the shader to delete.
    static void Delete(GLuint name) { glDeleteShader(name); }
};

/// Deletes program objects.
struct ProgramTraits {
    /// @param name Name of the program to delete.
    static void Delete(GLuint name) { glDeleteProgram(name); }
};

/**
 * @brief Uniform locations of the forward shading programs, looked up once after linking.
 *
 * A location of -1 means the program has no such active uniform; glUniform*() calls with it are silently ignored.
 */
struct ProgramUniforms {
    GLint model_matrix = -1;                           ///< mat4 model_matrix.
    GLint view_matrix = -1;                            ///< mat4 view_matrix.
    GLint proj_matrix = -1;                            ///< mat4 proj_matrix.
    GLint normal_matrix = -1;                          ///< mat3 normal_matrix.
    GLint original_model_matrix = -1;                  ///< mat4 original_model_matrix (object matrix before node transforms).
    GLint camera_world_position = -1;                  ///< vec3 camera_world_position.
    GLint u_light_direction_location = -1;             ///< vec3 u_light_direction.
    GLint u_light_intensity_location = -1;             ///< vec3 u_light_intensity.
    GLint u_apply_occlusion = -1;                      ///< int u_apply_occlusion.
    GLint is_ambient = -1;                             ///< int is_ambient.
    GLint u_base_color_texture = -1;                   ///< sampler2D u_base_color_texture.
    GLint u_base_color_factor = -1;                    ///< vec4 u_base_color_factor.
    GLint color_texture_coord_set = -1;                ///< uint color_texture_coord_set.
    GLint base_color_texture_transform = -1;           ///< mat3 base_color_texture_transform.
    GLint u_metallic_roughness_texture = -1;           ///< sampler2D u_metallic_roughness_texture.
    GLint u_metallic_factor = -1;                      ///< float u_metallic_factor.
    GLint u_roughness_factor = -1;                     ///< float u_roughness_factor.
    GLint metallic_roughness_texture_coord_set = -1;   ///< uint metallic_roughness_texture_coord_set.
    GLint metallic_roughness_texture_transform = -1;   ///< mat3 metallic_roughness_texture_transform.
    GLint u_emissive_texture = -1;                     ///< sampler2D u_emissive_texture.
    GLint u_emissive_factor = -1;                      ///< vec3 u_emissive_factor.
    GLint emissive_texture_coord_set = -1;             ///< uint emissive_texture_coord_set.
    GLint emissive_texture_transform = -1;             ///< mat3 emissive_texture_transform.
    GLint u_occlusion_texture = -1;                    ///< sampler2D u_occlusion_texture.
    GLint u_occlusion_strength = -1;                   ///< float u_occlusion_strength.
    GLint occlusion_texture_coord_set = -1;            ///< uint occlusion_texture_coord_set.
    GLint occlusion_texture_transform = -1;            ///< mat3 occlusion_texture_transform.
    GLint u_normal_texture = -1;                       ///< sampler2D u_normal_texture.
    GLint u_normal_scale = -1;                         ///< float u_normal_scale.
    GLint u_has_normal_texture = -1;                   ///< bool u_has_normal_texture.
    GLint normal_texture_coord_set = -1;               ///< uint normal_texture_coord_set.
    GLint normal_texture_transform = -1;               ///< mat3 normal_texture_transform.
    GLint khr_material_ior = -1;                       ///< float khr_material_ior (KHR_materials_ior).
    GLint specular_factor = -1;                        ///< float KHR_materials_specular_specular_factor.
    GLint specular_color_factor = -1;                  ///< vec3 KHR_materials_specular_specular_color_factor.
    GLint specular_sampler = -1;                       ///< sampler2D specular_sampler.
    GLint specular_color_sampler = -1;                 ///< sampler2D specular_color_sampler.
    GLint specular_coord_set = -1;                     ///< uint specular_coord_set.
    GLint specular_color_coord_set = -1;               ///< uint specular_color_coord_Set.
    GLint specular_texture_transform = -1;             ///< mat3 specular_texture_transform.
    GLint specular_color_texture_transform = -1;       ///< mat3 specular_color_texture_transform.
    GLint clearcoat_factor = -1;                       ///< float KHR_materials_clearcoat_clearcoat_factor.
    GLint clearcoat_roughness_factor = -1;             ///< float KHR_materials_clearcoat_clearcoat_roughness_factor.
    GLint clearcoat_sampler = -1;                      ///< sampler2D clearcoat_sampler.
    GLint clearcoat_roughness_sampler = -1;            ///< sampler2D clearcoat_roughness_sampler.
    GLint clearcoat_coord_set = -1;                    ///< uint clearcoat_coord_set.
    GLint clearcoat_roughness_coord_set = -1;          ///< uint clearcoat_roughness_coord_set.
    GLint clearcoat_texture_transform = -1;            ///< mat3 clearcoat_texture_transform.
    GLint clearcoat_roughness_texture_transform = -1;  ///< mat3 clearcoat_roughness_texture_transform.
    GLint is_unlit = -1;                               ///< bool KHR_materials_unlit_is_unlit.
    GLint use_skinning = -1;                           ///< int use_skinning.
    GLint joint_matrices_sampler = -1;                 ///< samplerBuffer joint_matrices_sampler.
    GLint joint_matrix_offset = -1;                    ///< int joint_matrix_offset (first joint matrix of the drawn skin).
    GLint alpha_mode = -1;                             ///< int alpha_mode (0 opaque, 2 mask).
    GLint alpha_cut_of = -1;                           ///< float alpha_cut_of.
    GLint open_material_global_id = -1;                ///< ivec2 open_material_global_id.
    GLint is_shadow_receiver = -1;                     ///< bool is_shadow_receiver.
    GLint lighting_effects_disabled = -1;              ///< bool lighting_effects_disabled.
    GLint has_normal = -1;                             ///< bool has_normal.
    GLint has_tex_coords_0 = -1;                       ///< bool has_tex_coords_0.
    GLint has_tex_coords_1 = -1;                       ///< bool has_tex_coords_1.
    GLint has_color_0_vec3 = -1;                       ///< bool has_color_0_vec3.
    GLint has_color_0_vec4 = -1;                       ///< bool has_color_0_vec4.
    GLint use_depth_offset = -1;                       ///< int use_depth_offset.
    GLint missing_open_material_texture = -1;          ///< sampler2D u_missing_open_material_extension_texture.
    GLint missing_open_material_file_texture = -1;     ///< sampler2D u_missing_open_material_extension_file_texture.
    GLint color_by_primitive_id = -1;                  ///< int color_by_primitive_id (false color).
    GLint color_by_geometry_id = -1;                   ///< int color_by_geometry_id.
    GLint geometry_id = -1;                            ///< int geometry_id.
    GLint color_by_material_id = -1;                   ///< int color_by_material_id.
    GLint material_id = -1;                            ///< int material_id.
    GLint color_by_open_material_existence = -1;       ///< int color_by_open_material_existence.
    GLint is_open_material_exist = -1;                 ///< int is_open_material_exist.
    GLint color_by_open_material_id = -1;              ///< int color_by_open_material_id.
    GLint open_material_id_color = -1;                 ///< vec3 open_material_id_color.
    GLint camera_positive_x = -1;                      ///< mat4 camera_positive_x (tile view of surfaces facing x).
    GLint camera_positive_y = -1;                      ///< mat4 camera_positive_y.
    GLint camera_positive_z = -1;                      ///< mat4 camera_positive_z.
    GLint use_ibl = -1;                                ///< bool use_ibl.
    GLint sky_files_are_ready = -1;                    ///< bool sky_files_are_ready.
    GLint irradiance_map = -1;                         ///< samplerCube irradiance_map.
    GLint prefilter_map = -1;                          ///< samplerCube prefilter_map.
    GLint brdf_lut_texture = -1;                       ///< sampler2D brdf_lut_texture.
    GLint shadow_pass = -1;                            ///< bool shadow_pass.
    GLint shadow_is_enabled = -1;                      ///< bool shadow_is_enabled.
    GLint shadow_map = -1;                             ///< sampler2DArray shadow_map.
    GLint cascade_count = -1;                          ///< int cascade_count.
    GLint shadow_light_direction = -1;                 ///< vec3 shadow_light_direction.
    GLint light_space_matrix = -1;                     ///< mat4 light_space_matrix.
    GLint scene_scale = -1;                            ///< float scene_scale.
    GLint haze_extinction_per_meter = -1;              ///< float haze_extinction_per_meter (transparent pass).
    GLint haze_scale_height_meters = -1;               ///< float haze_scale_height_meters (transparent pass).
    GLint haze_display_color = -1;                     ///< vec3 haze_display_color (transparent pass).
    GLint haze_tone_mapping_enabled = -1;              ///< bool haze_tone_mapping_enabled (transparent pass).
    GLint road_wetness_enabled = -1;                   ///< bool road_wetness_enabled: the frame has a wetness map.
    GLint road_surface = -1;                           ///< bool road_surface: the drawn item gets wet (the environment).
    GLint road_wetness_levels = -1;                    ///< vec4 road_wetness_levels[2]: placement of the map levels.
    GLint road_wetness_map = -1;                       ///< sampler2DArray road_wetness_map.
};

/**
 * @brief A linked OpenGL shader program built from GLSL sources with include and define preprocessing.
 *
 * Move-only; the program is deleted when the object is destroyed (with the creating context current).
 */
class ShaderProgram {
   public:
    /// Defines injected into one shader stage, name to value.
    using Defines = std::map<std::string, std::string>;

    /**
     * @brief Preprocesses, compiles and links a program. Requires a current OpenGL context.
     *
     * `#include` directives are resolved against @p files, then the defines are injected after `#version`.
     *
     * @param vertex_code Vertex shader source.
     * @param fragment_code Fragment shader source.
     * @param geometry_code Geometry shader source, or nullptr for none.
     * @param files Files available to `#include`, keyed by file name.
     * @param error Receives the preprocessor, compiler or linker message on failure; may be nullptr.
     * @param vertex_defines Defines of the vertex shader.
     * @param fragment_defines Defines of the fragment shader.
     * @param geometry_defines Defines of the geometry shader.
     * @return The program, or no value on failure.
     */
    static std::optional<ShaderProgram> Create(const char* vertex_code, const char* fragment_code, const char* geometry_code, const std::map<std::string, std::string>& files,
                                               std::string* error, const Defines& vertex_defines = {}, const Defines& fragment_defines = {}, const Defines& geometry_defines = {});

    /**
     * @brief Builds a program from embedded shader files (see EmbeddedShaderFiles()).
     * @param vertex_file File name of the vertex shader, e.g. "forward.vs.glsl".
     * @param fragment_file File name of the fragment shader.
     * @param error Receives the message on failure; may be nullptr.
     * @param vertex_defines Defines of the vertex shader, e.g. {{"USE_INSTANCING", "1"}}.
     * @return The program, or no value on failure.
     */
    static std::optional<ShaderProgram> FromEmbeddedFiles(const std::string& vertex_file, const std::string& fragment_file, std::string* error, const Defines& vertex_defines = {});

    /// @brief Makes the program current (glUseProgram).
    void UseProgram() const;

    /// @return The OpenGL program name.
    [[nodiscard]] GLuint GetProgramId() const;

    /**
     * @param name Uniform name.
     * @return Its location, -1 if the program has no such active uniform.
     */
    [[nodiscard]] GLint UniformLocation(const char* name) const;

    /// @return The uniform locations of the forward shading programs.
    [[nodiscard]] const ProgramUniforms& Uniforms() const { return uniforms_; }

   private:
    explicit ShaderProgram(GLuint program);

    void LoadUniforms();

    UniqueGlName<ProgramTraits> program_;
    ProgramUniforms uniforms_ {};
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADER_SHADER_PROGRAM_H_
