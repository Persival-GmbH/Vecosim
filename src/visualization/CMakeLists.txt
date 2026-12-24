# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The 3D scene: composition from OSI ground truth and loaded assets, and its rendering. No Qt; OpenGL only in
# scene_view_renderer.cpp, whose header hides it, so the Qt widget can include it next to Qt's OpenGL headers.
add_library(vecosim_visualization STATIC
    camera_image.cpp
    detected_objects.cpp
    gpu_model_eviction.cpp
    lane_boundary.cpp
    object_animation.cpp
    point_cloud_style.cpp
    render_mapping.cpp
    render_options.cpp
    road_surfaces.cpp
    scene_composer.cpp
    scene_overlays.cpp
    sensor_point_clouds.cpp
    scene_view_renderer.cpp
    sky_selection.cpp
)
target_link_libraries(vecosim_visualization PUBLIC vecosim_assets PRIVATE vecosim_render)
