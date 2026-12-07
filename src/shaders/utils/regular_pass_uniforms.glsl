// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

uniform vec3 u_light_direction;
uniform vec3 u_light_intensity;

uniform bool lighting_effects_disabled;

uniform vec4 u_base_color_factor;
uniform uint color_texture_coord_set;
uniform float u_metallic_factor;
uniform float u_roughness_factor;
uniform uint metallic_roughness_texture_coord_set;
uniform vec3 u_emissive_factor;
uniform uint emissive_texture_coord_set;
uniform float u_occlusion_strength;
uniform uint  occlusion_texture_coord_set;

uniform float u_normal_scale;
uniform bool u_has_normal_texture;
uniform uint normal_texture_coord_set;

uniform sampler2D u_base_color_texture;
uniform sampler2D u_metallic_roughness_texture;
uniform sampler2D u_emissive_texture;
uniform sampler2D u_occlusion_texture;
uniform sampler2D u_normal_texture;
uniform sampler2D u_missing_open_material_extension_texture;
uniform sampler2D u_missing_open_material_extension_file_texture;

uniform mat3 base_color_texture_transform;
uniform mat3 metallic_roughness_texture_transform;
uniform mat3 emissive_texture_transform;
uniform mat3 occlusion_texture_transform;
uniform mat3 normal_texture_transform;

uniform int u_apply_occlusion;
uniform int is_ambient;

uniform int use_depth_offset;// 0 or 1
uniform float depth_offset;


uniform int color_by_primitive_id;

uniform int color_by_geometry_id;
uniform int geometry_id;

uniform int color_by_material_id;
uniform int material_id;

uniform int color_by_open_material_existence;
uniform int is_open_material_exist;

uniform int color_by_open_material_id;
uniform vec3 open_material_id_color;

uniform ivec2 open_material_global_id;

uniform int alpha_mode;
uniform float alpha_cut_of;

uniform mat4 original_model_matrix;
uniform mat4 camera_positive_y;
uniform mat4 camera_positive_x;
uniform mat4 camera_positive_z;
uniform mat4 model_matrix;
uniform vec3 camera_world_position;

// IBL
uniform samplerCube irradiance_map;
uniform samplerCube prefilter_map;
uniform sampler2D brdf_lut_texture;
uniform bool sky_files_are_ready;
uniform bool use_ibl;
uniform mat3 normal_matrix;

// KHR_materials_ior
uniform float khr_material_ior;

// KHR_materials_specular
uniform sampler2D specular_sampler;
uniform uint specular_coord_set;
uniform mat3 specular_texture_transform;

uniform sampler2D specular_color_sampler;
uniform uint specular_color_coord_Set;
uniform mat3 specular_color_texture_transform;

uniform vec3 KHR_materials_specular_specular_color_factor;
uniform float KHR_materials_specular_specular_factor;

// KHR_materials_clearcoat
uniform float KHR_materials_clearcoat_clearcoat_factor;
uniform float KHR_materials_clearcoat_clearcoat_roughness_factor;

uniform sampler2D clearcoat_sampler;
uniform uint clearcoat_coord_set;
uniform mat3 clearcoat_texture_transform;

uniform sampler2D clearcoat_roughness_sampler;
uniform uint clearcoat_roughness_coord_set;
uniform mat3 clearcoat_roughness_texture_transform;

// KHR_materials_unlit
uniform bool KHR_materials_unlit_is_unlit;

// shadows
uniform bool shadow_is_enabled;
uniform int cascade_count;
uniform mat4 view_matrix;
uniform sampler2DArray shadow_map;
uniform float scene_scale;
uniform bool is_shadow_receiver;

layout (std140, binding = 0) uniform LightSpaceMatrices
{
    mat4 light_space_matrices[16];
};

layout(std430, binding = 1) buffer FloatArrayBuffer {
    float cascade_distances[];
};

uniform vec3 shadow_light_direction;
