// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#version 450

layout (location = 0) in vec3 a_position;
layout (location = 1) in vec3 a_normal;
layout (location = 2) in vec2 a_tex_coords_0;
layout (location = 3) in vec2 a_tex_coords_1;
layout (location = 4) in vec4 a_color_0;
layout (location = 5) in vec4 a_joint;
layout (location = 6) in vec4 a_weight;

#ifdef USE_INSTANCING
layout (location = 8)  in vec4 a_instance_col0;
layout (location = 9)  in vec4 a_instance_col1;
layout (location = 10) in vec4 a_instance_col2;
layout (location = 11) in vec4 a_instance_col3;
#endif

out VS_OUT {
    vec2 v_tex_coords_0;
    vec2 v_tex_coords_1;
    vec4 v_color_0;
    vec3 world_position;
    vec3 world_normal;
    vec3 Normal;
    vec3 Position;
} vs_out;

uniform mat4 model_matrix;
uniform mat4 view_matrix;
uniform mat4 proj_matrix;
uniform mat3 normal_matrix;

uniform int use_skinning;

uniform bool has_normal;
uniform bool has_color_0_vec3;
uniform bool has_color_0_vec4;
uniform bool has_tex_coords_0;
uniform bool has_tex_coords_1;

uniform samplerBuffer joint_matrices_sampler;
// Index of the first joint matrix of the drawn skin in joint_matrices_sampler, which holds the skins of all objects.
uniform int joint_matrix_offset;

uniform bool shadow_pass;
uniform mat4 light_space_matrix;  // per-cascade light VP matrix (set each multi-pass iteration)

mat4 getJointMatrix(int index) {
    int first_texel = (joint_matrix_offset + index) * 4;
    return mat4(
    texelFetch(joint_matrices_sampler, first_texel + 0),
    texelFetch(joint_matrices_sampler, first_texel + 1),
    texelFetch(joint_matrices_sampler, first_texel + 2),
    texelFetch(joint_matrices_sampler, first_texel + 3)
    );
}

void main()
{
    vs_out.world_position = a_position;
    vs_out.world_normal = a_normal;
    mat4 mv_matrix;

#ifdef USE_INSTANCING
    // The instance attributes hold the transform of the node within the model; model_matrix places the model in the
    // world, so that a model can be moved without rewriting its instance buffer.
    mat4 transfomed_model_matrix = model_matrix * mat4(a_instance_col0, a_instance_col1,
                                                       a_instance_col2, a_instance_col3);
    mat3 transfomed_normal_matrix = transpose(inverse(mat3(transfomed_model_matrix)));
#else
    mat4 transfomed_model_matrix = model_matrix;
    mat3 transfomed_normal_matrix = normal_matrix;
    if (use_skinning == 1)
    {
        mat4 skinMat =
        a_weight.x * getJointMatrix(int(a_joint.x)) +
        a_weight.y * getJointMatrix(int(a_joint.y)) +
        a_weight.z * getJointMatrix(int(a_joint.z)) +
        a_weight.w * getJointMatrix(int(a_joint.w));
        transfomed_model_matrix = model_matrix * skinMat;
        transfomed_normal_matrix = transpose(inverse(mat3(transfomed_model_matrix)));
    }
#endif

    mv_matrix = view_matrix * transfomed_model_matrix;
    mat4 mvp_matrix = proj_matrix * mv_matrix;
    vs_out.Position = vec3(transfomed_model_matrix * vec4(a_position, 1.0));
    if (has_normal)
    {
        vs_out.Normal = transfomed_normal_matrix * a_normal;
    }
    else
    {
        vs_out.Normal = vec3(0, 0, 1);
    }

    if (has_tex_coords_0)
    {
        vs_out.v_tex_coords_0 = a_tex_coords_0;
    }
    if (has_tex_coords_1)
    {
        vs_out.v_tex_coords_1 = a_tex_coords_1;
    }

    if (has_color_0_vec3)
    {
        vs_out.v_color_0 = vec4(a_color_0.rgb, 1.0);
    } else if (has_color_0_vec4)
    {
        vs_out.v_color_0 = a_color_0;
    } else
    {
        vs_out.v_color_0 = vec4(1.0, 1.0, 1.0, 1.0);
    }

    if (shadow_pass){
        gl_Position = light_space_matrix * transfomed_model_matrix * vec4(a_position, 1);
    } else {
        gl_Position = mvp_matrix * vec4(a_position, 1);
    }

}
