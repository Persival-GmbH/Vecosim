# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the rendering core. They need no OpenGL context: GL-bound code is covered by the render smoke test;
# the logic around it is extracted and tested here.
vecosim_add_gtest(vecosim_render_tests
    SOURCES
        culling/frustum_test.cpp
        culling/instance_clusters_test.cpp
        culling/object_cull_test.cpp
        environment_map/cube_map_image_test.cpp
        environment_map/sky_image_reader_test.cpp
        environment_map/sky_load_state_test.cpp
        environment_map/sky_paths_test.cpp
        false_color_test.cpp
        frame_policy_test.cpp
        gl/gpu_memory_info_test.cpp
        gl/texture_test.cpp
        lighting/sun_light_test.cpp
        model/coordinate_frames_test.cpp
        model/draw_state_test.cpp
        model/gpu_box_test.cpp
        model/joint_packing_test.cpp
        model/material_parameters_test.cpp
        model/mesh_instancing_test.cpp
        model/model_material_binder_test.cpp
        model/node_transforms_test.cpp
        model/primitive_layout_test.cpp
        overlay/overlay_geometry_test.cpp
        point_cloud/point_cloud_geometry_test.cpp
        shader/define_directive_test.cpp
        shader/include_directive_test.cpp
        shader/shader_library_test.cpp
        shadows/cascaded_shadow_map_test.cpp
        shadows/shadow_budget_test.cpp
        textures/model_textures_test.cpp
        textures/multiple_models_textures_loader_test.cpp
        textures/texture_uploader_test.cpp
        weather/atmospheric_haze_test.cpp
        weather/road_wetness_map_test.cpp
    LIBRARIES vecosim_render
)
target_include_directories(vecosim_render_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
# The sky cube maps (Git LFS); tests that need them are skipped while they are only pointer files.
target_compile_definitions(vecosim_render_tests PRIVATE VECOSIM_SKY_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets/sky")
