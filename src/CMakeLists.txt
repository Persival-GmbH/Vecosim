# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

include(${PROJECT_SOURCE_DIR}/cmake/VecosimReleaseBuild.cmake)
configure_file(version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)

# Core: reporting, OSI data layer, playback logic, scene math, the weather model and texture compression. No Qt dependency, so the same code can run
# in the headless engine later.
add_library(vecosim_core STATIC
    about/bundled_sensor_models.cpp
    about/online_help.cpp
    about/third_party_components.cpp
    about/third_party_notices.cpp
    data/data_model.cpp
    osi/host_vehicle.cpp
    osi/mcap_file.cpp
    osi/mcap_trace_reader.cpp
    osi/mcap_trace_writer.cpp
    osi/message_arena_pool.cpp
    osi/message_header.cpp
    osi/osi_normalization.cpp
    osi/osi_version_check.cpp
    osi/trace_file_name.cpp
    osi/trace_reader.cpp
    osi/trace_writer.cpp
    playback/playback_controller.cpp
    playback/timeline.cpp
    report/log_file_sink.cpp
    report/log_location.cpp
    report/session_log.cpp
    report/reporter.cpp
    scene/camera.cpp
    scene/camera_controller.cpp
    scene/camera_manager.cpp
    scene/camera_scene.cpp
    scene/default_camera.cpp
    scene/first_person_camera_controller.cpp
    scene/loading_indicator.cpp
    scene/osi_rotation.cpp
    scene/scene_builder.cpp
    scene/screen_projection.cpp
    scene/track_object_camera_controller.cpp
    scene/trackball_camera_controller.cpp
    platform/asset_directory.cpp
    platform/display_platform.cpp
    platform/engine_executable.cpp
    platform/engine_gpu.cpp
    platform/bundled_fmus.cpp
    platform/example_trace.cpp
    platform/example_systems.cpp
    texture/block_compression.cpp
    texture/rgba_image.cpp
    weather/weather_conditions.cpp
    weather/road_spray.cpp
    weather/road_wetness.cpp
    weather/weather_parameters.cpp
)
target_include_directories(vecosim_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)
# stb_dxt of stb (lib/stb, commit 2186693, MIT OR Unlicense): compresses textures into BC1 and BC3 blocks on the asset
# workers (texture/block_compression.cpp), so that the driver does not compress them on the rendering thread.
target_include_directories(vecosim_core SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/lib/stb)
target_link_libraries(vecosim_core PUBLIC
    open_simulation_interface::open_simulation_interface_pic
    protobuf::libprotobuf
    glm::glm
)
add_subdirectory(assets)
add_subdirectory(cli)
add_subdirectory(compression)
add_subdirectory(cosim)
add_subdirectory(editor)
add_subdirectory(engine)
add_subdirectory(fmi)
add_subdirectory(link)
add_subdirectory(net)
add_subdirectory(render)
add_subdirectory(ssp)
add_subdirectory(visualization)

# GUI layer: Qt Widgets and OpenGL
add_library(vecosim_gui STATIC
    gui/about_dialog.cpp
    gui/camera_image_view.cpp
    gui/camera_image_window.cpp
    gui/camera_section.cpp
    gui/canvas_items.cpp
    gui/cameras_panel.cpp
    gui/collapsible_section.cpp
    gui/detected_object_section.cpp
    gui/detected_objects_panel.cpp
    gui/design_tokens.cpp
    gui/engine_process.cpp
    gui/error_dialog_sink.cpp
    gui/example_systems_menu.cpp
    gui/gpu_info.cpp
    gui/library_panel.cpp
    gui/lighting_panel.cpp
    gui/live_session.cpp
    gui/main_window.cpp
    gui/media_icons.cpp
    gui/menu_scroll_area.cpp
    gui/orchestration_actions.cpp
    gui/orchestration_tab.cpp
    gui/parameter_table_view.cpp
    gui/playback_bar.cpp
    gui/problems_dialog.cpp
    gui/properties_panel.cpp
    gui/scene_view.cpp
    gui/sensor_section.cpp
    gui/sensors_panel.cpp
    gui/streams_panel.cpp
    gui/surface_format.cpp
    gui/settings_dialog.cpp
    gui/settings_store.cpp
    gui/sidebar_form.cpp
    gui/shortcuts_dialog.cpp
    gui/system_canvas_view.cpp
    gui/system_scene.cpp
    gui/tcp_connection_dialog.cpp
    gui/tcp_session.cpp
    gui/trace_loader.cpp
    gui/trace_session.cpp
    gui/validated_line_edit.cpp
    gui/view_options_panel.cpp
    gui/visualizing_elements_panel.cpp
)
# The GUI runs systems in the engine process: it links the engine link, never the engine itself. It reads
# SSDs and FMU interfaces for the orchestration editor (vecosim_editor, vecosim_ssp, vecosim_fmu_description), which
# never load FMU code; checked at configure time in tests/editor. It opens .mcap traces with the MCAP decompression
# that uses the zstd copy inside KTX-Software (src/compression).
target_link_libraries(vecosim_gui PUBLIC
    vecosim_core
    vecosim_editor
    vecosim_gui_mcap_decompression
    vecosim_link
    vecosim_net
    vecosim_ssp
    vecosim_visualization
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
)
# License texts of Vecosim, its third-party components and the bundled sensor models, shown in the About dialog
# as :/vecosim/<path>.
file(GLOB VECOSIM_LICENSE_TEXTS CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/licenses/*.txt)
qt_add_resources(vecosim_gui vecosim_licenses PREFIX /vecosim BASE ${PROJECT_SOURCE_DIR}
                 FILES ${PROJECT_SOURCE_DIR}/LICENSE ${VECOSIM_LICENSE_TEXTS} ${PROJECT_SOURCE_DIR}/bundled/lidar_32layer/LICENSE.md)

# Application
qt_add_executable(vecosim app/main.cpp)
# Windows: a GUI application, started without a console window (qt_add_executable does not set this).
set_target_properties(vecosim PROPERTIES WIN32_EXECUTABLE ON)
if(WIN32)
    # The application icon (packaging/windows/app.ico), shown by Explorer, the taskbar and shortcuts.
    target_sources(vecosim PRIVATE ${PROJECT_SOURCE_DIR}/packaging/windows/app.rc)
endif()
target_link_libraries(vecosim PRIVATE vecosim_gui)
vecosim_use_utf8_code_page(vecosim)
# Building the GUI builds its engine process, which it finds next to itself or in the build tree.
add_dependencies(vecosim vecosim-cli)
if(NOT WIN32)
    # The application icon as the window icon in the build folder, where the installed theme icon is missing.
    qt_add_resources(vecosim vecosim_icon PREFIX /vecosim BASE ${PROJECT_SOURCE_DIR}/packaging/linux FILES ${PROJECT_SOURCE_DIR}/packaging/linux/de.persival.Vecosim.svg)
endif()
# Windows has no rpath: copy the Qt DLLs and plugins next to the executable, so it runs from the build folder without Qt
# on PATH. qt_standard_project_setup() puts all executables into one folder on Windows, so the Qt tests load this copy
# as well and need its offscreen platform plugin.
if(WIN32)
    add_custom_command(TARGET vecosim POST_BUILD
        COMMAND $<TARGET_FILE:Qt6::windeployqt> --no-translations --no-compiler-runtime --include-plugins qoffscreen --verbose 0
                $<TARGET_FILE:vecosim>
        COMMENT "Copying the Qt libraries next to vecosim.exe"
        VERBATIM)
endif()

# Development builds find the runtime assets (e.g. sky lighting) and the examples in the source tree; installer packages
# (VECOSIM_PACKAGE, cmake/VecosimInstall.cmake) install them next to the executable (see platform/asset_directory.h and
# platform/example_trace.h) and do without this fallback.
if(VECOSIM_PACKAGE)
    set(vecosim_use_source_assets_default OFF)
else()
    set(vecosim_use_source_assets_default ON)
endif()
option(VECOSIM_USE_SOURCE_ASSETS "Let the executable fall back to the source tree's assets folder" ${vecosim_use_source_assets_default})
if(VECOSIM_USE_SOURCE_ASSETS)
    target_compile_definitions(vecosim PRIVATE VECOSIM_SOURCE_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets" VECOSIM_SOURCE_EXAMPLE_DIR="${PROJECT_SOURCE_DIR}/examples")
    # ... and the FMUs shipped with Vecosim where the build stages them.
    target_compile_definitions(vecosim PRIVATE VECOSIM_BUILD_FMU_DIR="${VECOSIM_BUNDLED_FMU_DIR}")
    # ... and the example systems where the build copies them, next to the bundled FMUs (cmake/VecosimExamples.cmake).
    target_compile_definitions(vecosim PRIVATE VECOSIM_BUILD_EXAMPLE_DIR="${VECOSIM_BUILD_EXAMPLE_DIR}")
    # Development builds also find the engine in the build tree (platform/engine_executable.h); packages install it next
    # to the GUI (Linux) or in bin\ (Windows) and do without this fallback.
    target_compile_definitions(vecosim_gui PRIVATE VECOSIM_BUILD_ENGINE_PATH="$<TARGET_FILE:vecosim-cli>")
endif()
# Linux packages: Qt finds its plugins in Vecosim's private library folder through an embedded qt.conf, whose relative
# paths start at the executable's folder (see cmake/VecosimInstall.cmake). Development builds use Qt's own paths.
if(VECOSIM_PACKAGE AND NOT WIN32)
    qt_add_resources(vecosim vecosim_qt_conf PREFIX /qt/etc BASE ${PROJECT_SOURCE_DIR}/packaging/linux FILES ${PROJECT_SOURCE_DIR}/packaging/linux/qt.conf)
endif()
