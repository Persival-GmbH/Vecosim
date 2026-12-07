# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Rendering core: OpenGL 4.5 Core through glad, forward PBR shading of glTF models, MSAA render targets.
# No Qt dependency: the GUI provides the context, loads glad and passes the framebuffer to draw into.

include(${PROJECT_SOURCE_DIR}/cmake/EmbeddedResource.cmake)

# GLSL sources, embedded into the binary. The header is regenerated whenever a shader changes; new files are picked
# up at the next configure run (CONFIGURE_DEPENDS triggers it automatically).
file(GLOB_RECURSE VECOSIM_SHADER_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/src/shaders/*.glsl)
list(SORT VECOSIM_SHADER_FILES)
# Outside of src/ so that the generated code is not analyzed by clang-tidy (HeaderFilterRegex).
set(VECOSIM_EMBEDDED_SHADERS_DIR ${PROJECT_BINARY_DIR}/generated_render)
set(VECOSIM_EMBEDDED_SHADERS_HEADER ${VECOSIM_EMBEDDED_SHADERS_DIR}/render/embedded_shaders.h)
add_embedded_resources(vecosim_embedded_shaders ${VECOSIM_EMBEDDED_SHADERS_HEADER} vecosim::render::embedded_shaders ${VECOSIM_SHADER_FILES})

add_library(vecosim_render STATIC
    culling/frustum.cpp
    culling/instance_clusters.cpp
    culling/object_cull.cpp
    environment_map/cube_map_image.cpp
    environment_map/sky_environment.cpp
    environment_map/sky_image_reader.cpp
    environment_map/sky_load_state.cpp
    environment_map/sky_paths.cpp
    false_color.cpp
    forward_pass_resources.cpp
    frame_policy.cpp
    gl/frame_buffer.cpp
    gl/gl_errors.cpp
    gl/gpu_memory_info.cpp
    gl/shader_storage_buffer_object.cpp
    gl/texture.cpp
    gl/uniform_buffer_object.cpp
    lighting/sun_light.cpp
    model/coordinate_frames.cpp
    model/draw_state.cpp
    model/gltf_buffers_generator.cpp
    model/gpu_box.cpp
    model/gpu_model.cpp
    model/joint_packing.cpp
    model/material_parameters.cpp
    model/mesh_instancing.cpp
    model/model_material_binder.cpp
    model/node_transforms.cpp
    model/primitive_layout.cpp
    overlay/overlay_geometry.cpp
    overlay/overlay_renderer.cpp
    point_cloud/point_cloud_geometry.cpp
    point_cloud/point_cloud_renderer.cpp
    render_targets.cpp
    scene_renderer.cpp
    shader/define_directive.cpp
    shader/include_directive.cpp
    shader/shader_library.cpp
    shader/shader_program.cpp
    shadows/cascaded_shadow_map.cpp
    shadows/shadow_budget.cpp
    shadows/shadow_maps.cpp
    textures/model_textures.cpp
    textures/multiple_models_textures_loader.cpp
    textures/texture_uploader.cpp
    weather/atmospheric_haze.cpp
    weather/road_wetness_map.cpp
    weather/weather_renderer.cpp
    ${VECOSIM_EMBEDDED_SHADERS_HEADER}
)
add_dependencies(vecosim_render vecosim_embedded_shaders)
target_include_directories(vecosim_render PRIVATE ${VECOSIM_EMBEDDED_SHADERS_DIR})
# tinygltf (lib/tinygltf, MIT) is header-only here; its implementation is compiled once by vecosim_assets. The
# definitions match the ones of vecosim_assets so that every translation unit sees the same tinygltf declarations.
target_include_directories(vecosim_render SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/lib/tinygltf)
target_compile_definitions(vecosim_render PUBLIC TINYGLTF_NO_INCLUDE_JSON TINYGLTF_NO_STB_IMAGE_WRITE)
# The sky images are read on a background thread (environment_map/sky_image_reader).
find_package(Threads REQUIRED)
target_link_libraries(vecosim_render PUBLIC
    vecosim_core
    glad
    glm::glm
    Threads::Threads
)
# KTX-Software v4.4.2 (lib/KTX-Software, Apache-2.0): reads the ZSTD-compressed KTX2 sky cube maps. Only its
# read library is linked; the textures are uploaded through glad.
target_link_libraries(vecosim_render PRIVATE ktx_read)
