// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/shader_program.h"

#include <stdexcept>
#include <utility>
#include <vector>

#include "render/shader/define_directive.h"
#include "render/shader/include_directive.h"
#include "render/shader/shader_library.h"

namespace vecosim::render {

namespace {

using UniqueShader = UniqueGlName<ShaderTraits>;

std::string ShaderInfoLog(const GLuint shader) {
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    if (length <= 0) {
        return {};
    }
    std::vector<char> buffer(static_cast<std::size_t>(length), '\0');
    glGetShaderInfoLog(shader, length, nullptr, buffer.data());
    return {buffer.data()};
}

std::string ProgramInfoLog(const GLuint program) {
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    if (length <= 0) {
        return {};
    }
    std::vector<char> buffer(static_cast<std::size_t>(length), '\0');
    glGetProgramInfoLog(program, length, nullptr, buffer.data());
    return {buffer.data()};
}

const char* StageName(const GLenum stage) {
    switch (stage) {
        case GL_VERTEX_SHADER:
            return "vertex";
        case GL_FRAGMENT_SHADER:
            return "fragment";
        case GL_GEOMETRY_SHADER:
            return "geometry";
        default:
            return "unknown";
    }
}

/// Compiles one stage; returns an empty handle and sets the error on failure.
UniqueShader CompileShader(const std::string& source, const GLenum stage, std::string& error) {
    UniqueShader shader(glCreateShader(stage));
    const char* source_pointer = source.c_str();
    glShaderSource(shader.Get(), 1, &source_pointer, nullptr);
    glCompileShader(shader.Get());
    GLint status = GL_FALSE;
    glGetShaderiv(shader.Get(), GL_COMPILE_STATUS, &status);
    if (status != GL_TRUE) {
        error = std::string("compiling the ") + StageName(stage) + " shader failed: " + ShaderInfoLog(shader.Get());
        return {};
    }
    return shader;
}

void SetError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

}  // namespace

ShaderProgram::ShaderProgram(const GLuint program) : program_(program) { LoadUniforms(); }

std::optional<ShaderProgram> ShaderProgram::Create(const char* vertex_code, const char* fragment_code, const char* geometry_code, const std::map<std::string, std::string>& files,
                                                   std::string* error, const Defines& vertex_defines, const Defines& fragment_defines, const Defines& geometry_defines) {
    if (vertex_code == nullptr || fragment_code == nullptr) {
        SetError(error, "a shader program needs a vertex and a fragment shader");
        return std::nullopt;
    }

    std::vector<std::pair<std::string, GLenum>> stages;
    try {
        stages.emplace_back(DefineDirective::Process(IncludeDirective::Process(vertex_code, files).c_str(), vertex_defines), GL_VERTEX_SHADER);
        stages.emplace_back(DefineDirective::Process(IncludeDirective::Process(fragment_code, files).c_str(), fragment_defines), GL_FRAGMENT_SHADER);
        if (geometry_code != nullptr) {
            stages.emplace_back(DefineDirective::Process(IncludeDirective::Process(geometry_code, files).c_str(), geometry_defines), GL_GEOMETRY_SHADER);
        }
    } catch (const std::runtime_error& preprocessing_error) {
        SetError(error, std::string("preprocessing the shader failed: ") + preprocessing_error.what());
        return std::nullopt;
    }

    std::vector<UniqueShader> shaders;
    for (const auto& [source, stage] : stages) {
        std::string compile_error;
        UniqueShader shader = CompileShader(source, stage, compile_error);
        if (shader.Get() == 0) {
            SetError(error, compile_error);
            return std::nullopt;
        }
        shaders.push_back(std::move(shader));
    }

    UniqueGlName<ProgramTraits> program(glCreateProgram());
    for (const auto& shader : shaders) {
        glAttachShader(program.Get(), shader.Get());
    }
    glLinkProgram(program.Get());
    for (const auto& shader : shaders) {
        glDetachShader(program.Get(), shader.Get());
    }
    GLint status = GL_FALSE;
    glGetProgramiv(program.Get(), GL_LINK_STATUS, &status);
    if (status != GL_TRUE) {
        SetError(error, "linking the shader program failed: " + ProgramInfoLog(program.Get()));
        return std::nullopt;
    }
    return ShaderProgram(program.Release());
}

std::optional<ShaderProgram> ShaderProgram::FromEmbeddedFiles(const std::string& vertex_file, const std::string& fragment_file, std::string* error, const Defines& vertex_defines) {
    const char* vertex_code = EmbeddedShaderSource(vertex_file);
    const char* fragment_code = EmbeddedShaderSource(fragment_file);
    if (vertex_code == nullptr || fragment_code == nullptr) {
        SetError(error, "embedded shader not found: " + (vertex_code == nullptr ? vertex_file : fragment_file));
        return std::nullopt;
    }
    auto program = Create(vertex_code, fragment_code, nullptr, EmbeddedShaderFiles(), error, vertex_defines);
    if (!program && error != nullptr) {
        *error = vertex_file + " + " + fragment_file + ": " + *error;
    }
    return program;
}

void ShaderProgram::UseProgram() const { glUseProgram(program_.Get()); }

GLuint ShaderProgram::GetProgramId() const { return program_.Get(); }

GLint ShaderProgram::UniformLocation(const char* name) const { return glGetUniformLocation(program_.Get(), name); }

void ShaderProgram::LoadUniforms() {
    auto& u = uniforms_;
    u.model_matrix = UniformLocation("model_matrix");
    u.view_matrix = UniformLocation("view_matrix");
    u.proj_matrix = UniformLocation("proj_matrix");
    u.normal_matrix = UniformLocation("normal_matrix");
    u.original_model_matrix = UniformLocation("original_model_matrix");
    u.camera_world_position = UniformLocation("camera_world_position");
    u.u_light_direction_location = UniformLocation("u_light_direction");
    u.u_light_intensity_location = UniformLocation("u_light_intensity");
    u.u_apply_occlusion = UniformLocation("u_apply_occlusion");
    u.is_ambient = UniformLocation("is_ambient");
    u.u_base_color_texture = UniformLocation("u_base_color_texture");
    u.u_base_color_factor = UniformLocation("u_base_color_factor");
    u.color_texture_coord_set = UniformLocation("color_texture_coord_set");
    u.base_color_texture_transform = UniformLocation("base_color_texture_transform");
    u.u_metallic_roughness_texture = UniformLocation("u_metallic_roughness_texture");
    u.u_metallic_factor = UniformLocation("u_metallic_factor");
    u.u_roughness_factor = UniformLocation("u_roughness_factor");
    u.metallic_roughness_texture_coord_set = UniformLocation("metallic_roughness_texture_coord_set");
    u.metallic_roughness_texture_transform = UniformLocation("metallic_roughness_texture_transform");
    u.u_emissive_texture = UniformLocation("u_emissive_texture");
    u.u_emissive_factor = UniformLocation("u_emissive_factor");
    u.emissive_texture_coord_set = UniformLocation("emissive_texture_coord_set");
    u.emissive_texture_transform = UniformLocation("emissive_texture_transform");
    u.u_occlusion_texture = UniformLocation("u_occlusion_texture");
    u.u_occlusion_strength = UniformLocation("u_occlusion_strength");
    u.occlusion_texture_coord_set = UniformLocation("occlusion_texture_coord_set");
    u.occlusion_texture_transform = UniformLocation("occlusion_texture_transform");
    u.u_normal_texture = UniformLocation("u_normal_texture");
    u.u_normal_scale = UniformLocation("u_normal_scale");
    u.u_has_normal_texture = UniformLocation("u_has_normal_texture");
    u.normal_texture_coord_set = UniformLocation("normal_texture_coord_set");
    u.normal_texture_transform = UniformLocation("normal_texture_transform");
    u.khr_material_ior = UniformLocation("khr_material_ior");
    u.specular_factor = UniformLocation("KHR_materials_specular_specular_factor");
    u.specular_color_factor = UniformLocation("KHR_materials_specular_specular_color_factor");
    u.specular_sampler = UniformLocation("specular_sampler");
    u.specular_color_sampler = UniformLocation("specular_color_sampler");
    u.specular_coord_set = UniformLocation("specular_coord_set");
    u.specular_color_coord_set = UniformLocation("specular_color_coord_Set");
    u.specular_texture_transform = UniformLocation("specular_texture_transform");
    u.specular_color_texture_transform = UniformLocation("specular_color_texture_transform");
    u.clearcoat_factor = UniformLocation("KHR_materials_clearcoat_clearcoat_factor");
    u.clearcoat_roughness_factor = UniformLocation("KHR_materials_clearcoat_clearcoat_roughness_factor");
    u.clearcoat_sampler = UniformLocation("clearcoat_sampler");
    u.clearcoat_roughness_sampler = UniformLocation("clearcoat_roughness_sampler");
    u.clearcoat_coord_set = UniformLocation("clearcoat_coord_set");
    u.clearcoat_roughness_coord_set = UniformLocation("clearcoat_roughness_coord_set");
    u.clearcoat_texture_transform = UniformLocation("clearcoat_texture_transform");
    u.clearcoat_roughness_texture_transform = UniformLocation("clearcoat_roughness_texture_transform");
    u.is_unlit = UniformLocation("KHR_materials_unlit_is_unlit");
    u.use_skinning = UniformLocation("use_skinning");
    u.joint_matrices_sampler = UniformLocation("joint_matrices_sampler");
    u.joint_matrix_offset = UniformLocation("joint_matrix_offset");
    u.alpha_mode = UniformLocation("alpha_mode");
    u.alpha_cut_of = UniformLocation("alpha_cut_of");
    u.open_material_global_id = UniformLocation("open_material_global_id");
    u.is_shadow_receiver = UniformLocation("is_shadow_receiver");
    u.lighting_effects_disabled = UniformLocation("lighting_effects_disabled");
    u.has_normal = UniformLocation("has_normal");
    u.has_tex_coords_0 = UniformLocation("has_tex_coords_0");
    u.has_tex_coords_1 = UniformLocation("has_tex_coords_1");
    u.has_color_0_vec3 = UniformLocation("has_color_0_vec3");
    u.has_color_0_vec4 = UniformLocation("has_color_0_vec4");
    u.use_depth_offset = UniformLocation("use_depth_offset");
    u.missing_open_material_texture = UniformLocation("u_missing_open_material_extension_texture");
    u.missing_open_material_file_texture = UniformLocation("u_missing_open_material_extension_file_texture");
    u.color_by_primitive_id = UniformLocation("color_by_primitive_id");
    u.color_by_geometry_id = UniformLocation("color_by_geometry_id");
    u.geometry_id = UniformLocation("geometry_id");
    u.color_by_material_id = UniformLocation("color_by_material_id");
    u.material_id = UniformLocation("material_id");
    u.color_by_open_material_existence = UniformLocation("color_by_open_material_existence");
    u.is_open_material_exist = UniformLocation("is_open_material_exist");
    u.color_by_open_material_id = UniformLocation("color_by_open_material_id");
    u.open_material_id_color = UniformLocation("open_material_id_color");
    u.camera_positive_x = UniformLocation("camera_positive_x");
    u.camera_positive_y = UniformLocation("camera_positive_y");
    u.camera_positive_z = UniformLocation("camera_positive_z");
    u.use_ibl = UniformLocation("use_ibl");
    u.sky_files_are_ready = UniformLocation("sky_files_are_ready");
    u.irradiance_map = UniformLocation("irradiance_map");
    u.prefilter_map = UniformLocation("prefilter_map");
    u.brdf_lut_texture = UniformLocation("brdf_lut_texture");
    u.shadow_pass = UniformLocation("shadow_pass");
    u.shadow_is_enabled = UniformLocation("shadow_is_enabled");
    u.shadow_map = UniformLocation("shadow_map");
    u.cascade_count = UniformLocation("cascade_count");
    u.shadow_light_direction = UniformLocation("shadow_light_direction");
    u.light_space_matrix = UniformLocation("light_space_matrix");
    u.scene_scale = UniformLocation("scene_scale");
    u.haze_extinction_per_meter = UniformLocation("haze_extinction_per_meter");
    u.haze_scale_height_meters = UniformLocation("haze_scale_height_meters");
    u.haze_display_color = UniformLocation("haze_display_color");
    u.haze_tone_mapping_enabled = UniformLocation("haze_tone_mapping_enabled");
    u.road_wetness_enabled = UniformLocation("road_wetness_enabled");
    u.road_surface = UniformLocation("road_surface");
    u.road_wetness_levels = UniformLocation("road_wetness_levels");
    u.road_wetness_map = UniformLocation("road_wetness_map");
}

}  // namespace vecosim::render
