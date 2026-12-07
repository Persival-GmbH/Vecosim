// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Computes adaptive depth bias to reduce shadow acne while minimizing Peter Panning
// Uses slope-scaled bias with cascade-aware scaling
float ComputeShadowBias2(int cascade_index, vec3 normal, vec3 light_dir)
{
    // Base slope-scaled bias: larger bias for surfaces nearly perpendicular to light
    float slope_factor = 1.0 - dot(normal, light_dir);
    slope_factor = max(slope_factor, 0.0);
    
    // Adaptive base bias based on scene scale
    // For small scenes, use smaller base bias; for large scenes, scale it up
    float base_bias_scale = 0.0002; // Base multiplier (works well for most scenes)
    if (scene_scale > 1000.0) {
        base_bias_scale = 0.0005; // Larger scenes need more bias
    } else if (scene_scale < 40.0) {
        base_bias_scale = 0.00005; // Small scenes need minimal bias
    }
    
    // Slope-scaled bias: increases with surface angle relative to light
    float bias = base_bias_scale * (1.0 + slope_factor * 2.0);
    
    // Minimum bias to prevent acne on flat surfaces
    float min_bias = 0.0001;
    if (scene_scale < 40.0) {
        min_bias = 0.00001; // Even smaller for tiny scenes
    }
    bias = max(bias, min_bias);
    
    // Cascade-aware scaling: far cascades need more bias due to lower resolution
    const float bias_modifier = 0.15;
    const float far_plane = cascade_distances[cascade_index + 1];
    const float near_plane = cascade_distances[cascade_index];
    const float cascade_range = far_plane - near_plane;
    
    // Scale bias inversely with cascade range (larger range = more bias needed)
    float cascade_scale = 1.0 + (cascade_range / far_plane) * 0.5;
    bias *= cascade_scale / (far_plane * bias_modifier);
    
    // Maximum bias clamp to prevent excessive Peter Panning
    float max_bias = 0.01;
    if (scene_scale < 40.0) {
        max_bias = 0.001;
    }
    bias = min(bias, max_bias);
    
    return bias;
}

int GetCascadeIndex(float current_depth) {
    uint count = cascade_distances.length();
    for (int i = 0; i < int(count) - 1; ++i) {
        if (current_depth < cascade_distances[i + 1]) {
            return i;
        }
    }
    return int(count) - 2;// fallback to last cascade if depth exceeds
}

// Industry-standard shadow sampling with normal offset bias and improved PCF
// Normal offset reduces both shadow acne and Peter Panning simultaneously
float SampleShadowPCF(vec4 world_pos, vec3 normal, vec3 light_direction)
{
    if (!is_shadow_receiver) { return 0; }

    // Convert worldPos to view space
    float view_depth = abs((view_matrix * world_pos).z);

    // get cascade index
    int cascade_index =  GetCascadeIndex(view_depth);

    // Transform position to light space for this cascade
    vec4 light_space_pos = light_space_matrices[cascade_index] * world_pos;
    vec3 proj_coords = light_space_pos.xyz / light_space_pos.w;
    proj_coords = proj_coords * 0.5 + 0.5;// NDC to [0,1]

    // Discard fragments outside light frustum
    if (proj_coords.z > 1.0 || proj_coords.x < 0.0 || proj_coords.x > 1.0 || 
        proj_coords.y < 0.0 || proj_coords.y > 1.0) { 
        return 0.0; 
    }

    // Compute depth bias
    float depth_bias = ComputeShadowBias2(cascade_index, normal, light_direction);

    // NORMAL OFFSET BIAS: Offset shadow lookup position along surface normal
    // This is the key technique used in modern game engines (Unreal, Unity, etc.)
    // It reduces shadow acne without causing Peter Panning
    float texel_size = 1.0 / textureSize(shadow_map, 0).x;
    
    // Transform normal to light space for proper offset direction
    // We need the normal in light space to offset correctly
    vec3 light_space_normal = mat3(light_space_matrices[cascade_index]) * normal;
    light_space_normal = normalize(light_space_normal);
    
    // Calculate normal offset scale - adaptive based on cascade and scene scale
    float normal_offset_scale = 0.5; // Base offset multiplier
    if (scene_scale > 1000.0) {
        normal_offset_scale = 1.0; // Larger scenes need more offset
    } else if (scene_scale < 40.0) {
        normal_offset_scale = 0.2; // Small scenes need less offset
    }
    
    // Scale offset with cascade (far cascades need more offset due to lower effective resolution)
    const float far_plane = cascade_distances[cascade_index + 1];
    normal_offset_scale *= (1.0 + cascade_index * 0.2);
    
    // Apply normal offset in light space (offset in XY plane, perpendicular to light direction)
    // The offset should be proportional to texel size to maintain quality
    vec2 normal_offset = light_space_normal.xy * normal_offset_scale * texel_size * 2.0;
    proj_coords.xy += normal_offset;

    // Clamp offset coordinates to valid range
    proj_coords.xy = clamp(proj_coords.xy, vec2(0.001), vec2(0.999));

    // Improved PCF with optimized Poisson disk sampling
    // Using a well-distributed 16-sample Poisson disk for smooth shadows
    vec2 poisson_disk[16] = vec2[](
        vec2(-0.94201624, -0.39906216),
        vec2(0.94558609, -0.76890725),
        vec2(-0.094184101, -0.92938870),
        vec2(0.34495938, 0.29387760),
        vec2(-0.91588581, 0.45771432),
        vec2(-0.81544232, -0.87912464),
        vec2(-0.38277543, 0.27676845),
        vec2(0.97484398, 0.75648379),
        vec2(0.44323325, -0.97511554),
        vec2(0.53742981, -0.47373420),
        vec2(-0.26496911, 0.41893023),
        vec2(0.79197514, 0.19090188),
        vec2(-0.24188840, 0.99706507),
        vec2(-0.81409955, 0.91437590),
        vec2(0.19984126, 0.78641367),
        vec2(0.14383161, -0.14100790)
    );

    // Adaptive PCF radius based on cascade (far cascades use larger filter radius)
    float pcf_radius = 1.0 + cascade_index * 0.3;
    float filter_radius = texel_size * pcf_radius;
    
    float shadow = 0.0;
    for (int i = 0; i < 16; ++i)
    {
        vec2 sample_offset = poisson_disk[i] * filter_radius;
        vec2 sample_coords = proj_coords.xy + sample_offset;
        
        // Clamp sample coordinates to prevent sampling outside texture
        sample_coords = clamp(sample_coords, vec2(0.0), vec2(1.0));
        
        float sample_depth = texture(shadow_map, vec3(sample_coords, cascade_index)).r;
        
        // Compare with depth bias applied
        // Using > instead of >= for better precision
        shadow += (proj_coords.z - depth_bias) > sample_depth ? 1.0 : 0.0;
    }
    shadow /= 16.0; // Average the samples

    return shadow;
}
