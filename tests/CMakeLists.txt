# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

find_package(GTest REQUIRED)
include(GoogleTest)

if(WIN32)
    # The tests write their systems into the temporary folder and use FMUs of the build tree. On Windows, a system file
    # cannot refer to an FMU on another drive, so the temporary folder must be on the build tree's drive, which it is
    # not, e.g., on GitHub's runners (build on D:, %TEMP% on C:). CTest reads this file before it runs any test and sets
    # TMP and TEMP for itself, so that every test gets a temporary folder in the build tree.
    file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/tmp" VECOSIM_TEST_TEMP_DIR)
    string(REPLACE "\\" "\\\\" VECOSIM_TEST_TEMP_DIR_ESCAPED "${VECOSIM_TEST_TEMP_DIR}")
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/test_temp_dir.cmake
         "file(MAKE_DIRECTORY \"${CMAKE_BINARY_DIR}/tmp\")\nset(ENV{TMP} \"${VECOSIM_TEST_TEMP_DIR_ESCAPED}\")\nset(ENV{TEMP} \"${VECOSIM_TEST_TEMP_DIR_ESCAPED}\")\n")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${CMAKE_CURRENT_BINARY_DIR}/test_temp_dir.cmake)
endif()

# Adds a GoogleTest executable built from the given sources and registers its tests with CTest.
function(vecosim_add_gtest name)
    cmake_parse_arguments(ARG "" "TEST_PREFIX" "SOURCES;LIBRARIES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE ${ARG_LIBRARIES} GTest::gtest GTest::gmock GTest::gtest_main)
    # With the code page of Vecosim's executables, since many tests load FMUs into the test process.
    vecosim_use_utf8_code_page(${name})
    # TEST_PREFIX tells apart the tests of executables built from the same sources.
    gtest_discover_tests(${name} DISCOVERY_MODE PRE_TEST TEST_PREFIX "${ARG_TEST_PREFIX}")
endfunction()

# Adds a Qt Test executable. GUI tests run on the offscreen platform, so no display is needed.
function(vecosim_add_qtest name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBRARIES" ${ARGN})
    qt_add_executable(${name} ${ARG_SOURCES})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE ${ARG_LIBRARIES} Qt6::Test)
    vecosim_use_utf8_code_page(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(WIN32)
        # Windows has no rpath: the tests find the Qt DLLs through PATH. The offscreen platform finds no fonts on Windows
        # by itself, which makes text metrics and size hints wrong: it gets the system's font folder.
        file(TO_CMAKE_PATH "$ENV{WINDIR}/Fonts" VECOSIM_WINDOWS_FONT_DIR)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION
                             "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_QPA_FONTDIR=set:${VECOSIM_WINDOWS_FONT_DIR}")
    endif()
endfunction()

# Unit tests, mirroring src/
vecosim_add_gtest(vecosim_core_tests
    SOURCES
        about/bundled_sensor_models_test.cpp
        about/online_help_test.cpp
        about/third_party_components_test.cpp
        about/third_party_notices_test.cpp
        data/data_model_test.cpp
        osi/arena_message_test.cpp
        osi/host_vehicle_test.cpp
        osi/mcap_file_test.cpp
        osi/mcap_trace_reader_test.cpp
        osi/mcap_trace_writer_test.cpp
        osi/message_arena_pool_test.cpp
        osi/message_header_test.cpp
        osi/osi_normalization_test.cpp
        osi/osi_version_check_test.cpp
        osi/trace_file_name_test.cpp
        osi/trace_reader_test.cpp
        osi/trace_writer_test.cpp
        playback/playback_controller_test.cpp
        playback/timeline_test.cpp
        report/log_file_sink_test.cpp
        report/log_location_test.cpp
        report/reporter_test.cpp
        report/session_log_test.cpp
        scene/camera_controller_test.cpp
        scene/camera_manager_test.cpp
        scene/camera_scene_test.cpp
        scene/camera_test.cpp
        scene/default_camera_test.cpp
        scene/first_person_camera_controller_test.cpp
        scene/loading_indicator_test.cpp
        scene/osi_rotation_test.cpp
        scene/scene_builder_test.cpp
        scene/screen_projection_test.cpp
        scene/track_object_camera_controller_test.cpp
        scene/trackball_camera_controller_test.cpp
        platform/asset_directory_test.cpp
        platform/bundled_fmus_test.cpp
        platform/display_platform_test.cpp
        platform/engine_executable_test.cpp
        platform/engine_gpu_test.cpp
        platform/example_systems_test.cpp
        platform/example_trace_test.cpp
        platform/utf8_code_page_test.cpp
        texture/block_compression_test.cpp
        texture/rgba_image_test.cpp
        weather/weather_conditions_test.cpp
        weather/road_spray_test.cpp
        weather/road_wetness_test.cpp
        weather/weather_parameters_test.cpp
    LIBRARIES vecosim_core
)
# The license texts and libraries of the source tree are checked against the list of third-party components.
target_compile_definitions(vecosim_core_tests PRIVATE VECOSIM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_subdirectory(assets)
add_subdirectory(compression)
add_subdirectory(cosim)
add_subdirectory(fmus)
add_subdirectory(editor)
add_subdirectory(engine)
add_subdirectory(fmi)
add_subdirectory(link)
vecosim_add_gtest(vecosim_net_tests
    SOURCES
        net/osi_decoding_test.cpp
        net/osi_stream_receiver_test.cpp
        net/tcp_connection_settings_test.cpp
        net/zmq_message_socket_test.cpp
    LIBRARIES vecosim_net vecosim_cppzmq
)
add_subdirectory(render)
add_subdirectory(ssp)
vecosim_add_gtest(vecosim_visualization_tests
    SOURCES
        visualization/camera_image_test.cpp
        visualization/detected_objects_test.cpp
        visualization/gpu_model_eviction_test.cpp
        visualization/lane_boundary_test.cpp
        visualization/object_animation_test.cpp
        visualization/point_cloud_style_test.cpp
        visualization/road_surfaces_test.cpp
        visualization/render_mapping_test.cpp
        visualization/scene_composer_test.cpp
        visualization/scene_overlays_test.cpp
        visualization/scene_visibility_test.cpp
        visualization/sensor_point_clouds_test.cpp
        visualization/sky_selection_test.cpp
    LIBRARIES vecosim_visualization vecosim_render
)

# GUI tests with Qt Test
vecosim_add_qtest(about_dialog_test SOURCES gui/about_dialog_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(camera_image_window_test SOURCES gui/camera_image_window_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(cameras_panel_test SOURCES gui/cameras_panel_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(main_window_test SOURCES gui/main_window_test.cpp LIBRARIES vecosim_gui vecosim_cppzmq)
target_compile_definitions(main_window_test PRIVATE VECOSIM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
vecosim_add_qtest(media_icons_test SOURCES gui/media_icons_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(playback_bar_test SOURCES gui/playback_bar_test.cpp LIBRARIES vecosim_gui)
# The Orchestration tab with Vecosim's test FMUs.
vecosim_add_qtest(orchestration_tab_test SOURCES gui/orchestration_tab_test.cpp LIBRARIES vecosim_gui)
target_include_directories(orchestration_tab_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(orchestration_tab_test PRIVATE VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}" VECOSIM_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
                                                          VECOSIM_BUNDLED_FMU_DIR="${VECOSIM_BUNDLED_FMU_DIR}")
add_dependencies(orchestration_tab_test vecosim_test_fmus)
# The Bundled section of the library with the FMUs staged in the build tree.
if(TARGET vecosim_bundled_lidar)
    add_dependencies(orchestration_tab_test vecosim_bundled_lidar)
    target_compile_definitions(orchestration_tab_test PRIVATE VECOSIM_BUNDLED_LIDAR)
endif()
if(TARGET vecosim_bundled_esmini)
    add_dependencies(orchestration_tab_test vecosim_bundled_esmini)
    target_compile_definitions(orchestration_tab_test PRIVATE VECOSIM_BUNDLED_ESMINI)
endif()
# Editing on the canvas with simulated mouse events.
vecosim_add_qtest(canvas_editing_test SOURCES gui/canvas_editing_test.cpp LIBRARIES vecosim_gui)
target_include_directories(canvas_editing_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(canvas_editing_test PRIVATE VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}")
add_dependencies(canvas_editing_test vecosim_test_fmus)
# Editing in the properties panel: values, system settings, recording, Update Node and Locate FMU.
vecosim_add_qtest(properties_editing_test SOURCES gui/properties_editing_test.cpp support/key_input.cpp LIBRARIES vecosim_gui)
target_include_directories(properties_editing_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(properties_editing_test PRIVATE VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}" VECOSIM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_dependencies(properties_editing_test vecosim_test_fmus)
# Keyboard use of the orchestration editor and the shortcut overview.
vecosim_add_qtest(editor_keyboard_test SOURCES gui/editor_keyboard_test.cpp support/key_input.cpp LIBRARIES vecosim_gui)
target_include_directories(editor_keyboard_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(editor_keyboard_test PRIVATE VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}")
add_dependencies(editor_keyboard_test vecosim_test_fmus)
# Files of the orchestration editor: New, Save As, Open Recent and the save prompts.
vecosim_add_qtest(system_files_test SOURCES gui/system_files_test.cpp LIBRARIES vecosim_gui)
target_include_directories(system_files_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(system_files_test PRIVATE VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}")
add_dependencies(system_files_test vecosim_test_fmus)
# Help > Open Example System with the examples copied into the build tree.
vecosim_add_qtest(example_systems_test SOURCES gui/example_systems_test.cpp LIBRARIES vecosim_gui)
target_include_directories(example_systems_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(example_systems_test PRIVATE VECOSIM_BUILD_EXAMPLE_DIR="${VECOSIM_BUILD_EXAMPLE_DIR}" VECOSIM_BUNDLED_FMU_DIR="${VECOSIM_BUNDLED_FMU_DIR}")
add_dependencies(example_systems_test vecosim_build_examples)
if(TARGET vecosim_bundled_esmini)
    add_dependencies(example_systems_test vecosim_bundled_esmini)
    target_compile_definitions(example_systems_test PRIVATE VECOSIM_BUNDLED_ESMINI)
endif()
if(TARGET vecosim_bundled_lidar)
    target_compile_definitions(example_systems_test PRIVATE VECOSIM_BUNDLED_LIDAR)
endif()
vecosim_add_qtest(detected_objects_panel_test SOURCES gui/detected_objects_panel_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(menu_scroll_area_test SOURCES gui/menu_scroll_area_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(lighting_panel_test SOURCES gui/lighting_panel_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(scene_view_test SOURCES gui/scene_view_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(sensors_panel_test SOURCES gui/sensors_panel_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(settings_dialog_test SOURCES gui/settings_dialog_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(settings_store_test SOURCES gui/settings_store_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(sidebar_form_test SOURCES gui/sidebar_form_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(streams_panel_test SOURCES gui/streams_panel_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(surface_format_test SOURCES gui/surface_format_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(tcp_connection_dialog_test SOURCES gui/tcp_connection_dialog_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(tcp_session_test SOURCES gui/tcp_session_test.cpp LIBRARIES vecosim_gui vecosim_cppzmq)
vecosim_add_qtest(trace_loader_test SOURCES gui/trace_loader_test.cpp LIBRARIES vecosim_gui)
target_compile_definitions(trace_loader_test PRIVATE VECOSIM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
vecosim_add_qtest(trace_session_test SOURCES gui/trace_session_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(view_options_panel_test SOURCES gui/view_options_panel_test.cpp LIBRARIES vecosim_gui)
vecosim_add_qtest(visualizing_elements_panel_test SOURCES gui/visualizing_elements_panel_test.cpp LIBRARIES vecosim_gui)

# Render smoke test: needs xvfb-run and the example trace from Git LFS (not just its pointer file).
# The release detection for the documentation links (cmake/VecosimReleaseBuild.cmake), on scratch Git repositories.
add_test(NAME release_build_test
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/release_build_test -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/release_build_test.cmake)

add_executable(image_check smoke/image_check.cpp)
target_link_libraries(image_check PRIVATE Qt6::Gui)

set(VECOSIM_EXAMPLE_TRACE ${PROJECT_SOURCE_DIR}/examples/trace_files/20250501T084511Z_sd_370_2112_84_example.osi)
find_program(XVFB_RUN xvfb-run)
set(VECOSIM_LFS_POINTER_MAX_SIZE 1024)
if(XVFB_RUN AND EXISTS ${VECOSIM_EXAMPLE_TRACE})
    file(SIZE ${VECOSIM_EXAMPLE_TRACE} VECOSIM_EXAMPLE_TRACE_SIZE)
    if(VECOSIM_EXAMPLE_TRACE_SIZE GREATER VECOSIM_LFS_POINTER_MAX_SIZE)
        add_test(NAME render_smoke_test
            COMMAND ${PROJECT_SOURCE_DIR}/tools/render_smoke_test.sh $<TARGET_FILE:vecosim> $<TARGET_FILE:image_check> ${VECOSIM_EXAMPLE_TRACE}
                ${CMAKE_CURRENT_BINARY_DIR}/render_smoke_test)
    else()
        message(WARNING "Example trace is a Git LFS pointer; run 'git lfs pull' to enable the render smoke test.")
    endif()
else()
    message(STATUS "xvfb-run or example trace not found; render smoke test disabled.")
endif()
# Two-stream variant: a frame set of synthetic messages, no trace needed.
add_executable(two_stream_smoke_test smoke/two_stream_smoke.cpp)
target_link_libraries(two_stream_smoke_test PRIVATE vecosim_gui Qt6::Test)
if(XVFB_RUN)
    add_test(NAME two_stream_smoke_test COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:two_stream_smoke_test>
                                                ${CMAKE_CURRENT_BINARY_DIR}/two_stream_smoke_test.png)
    # As tools/render_smoke_test.sh: software OpenGL, and no leak reports from inside the desktop libraries.
    set_tests_properties(two_stream_smoke_test PROPERTIES ENVIRONMENT
                         "LIBGL_ALWAYS_SOFTWARE=1;LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tools/lsan_suppressions.txt:use_tls=0")
endif()

# Road effects smoke test: wet roads and road spray on a frame of the example trace (needs it from Git LFS). Run by hand
# with a folder as third argument, it saves a screenshot of every variant there.
add_executable(road_effects_smoke_test smoke/road_effects_smoke.cpp)
target_link_libraries(road_effects_smoke_test PRIVATE vecosim_gui Qt6::Test)
vecosim_use_utf8_code_page(road_effects_smoke_test)
if(XVFB_RUN AND EXISTS ${VECOSIM_EXAMPLE_TRACE} AND VECOSIM_EXAMPLE_TRACE_SIZE GREATER VECOSIM_LFS_POINTER_MAX_SIZE)
    add_test(NAME road_effects_smoke_test COMMAND ${XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:road_effects_smoke_test> ${VECOSIM_EXAMPLE_TRACE}
                                                  ${PROJECT_SOURCE_DIR}/assets)
    set_tests_properties(road_effects_smoke_test PROPERTIES ENVIRONMENT
                         "LIBGL_ALWAYS_SOFTWARE=1;LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tools/lsan_suppressions.txt:use_tls=0")
endif()

# vecosim-cli (after VECOSIM_LFS_POINTER_MAX_SIZE, for its reference trace)
add_subdirectory(cli)
# The bundled FMUs: esmini (with VECOSIM_BUILD_ESMINI) and the lidar model
add_subdirectory(bundled)
# End-to-end tests with esmini, the example scenario and the example systems
add_subdirectory(e2e)

# The GUI's live runs with the real engine and Vecosim's test FMUs.
vecosim_add_qtest(live_session_test SOURCES gui/live_session_test.cpp LIBRARIES vecosim_gui vecosim_ssp)
target_include_directories(live_session_test PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(live_session_test PRIVATE
    VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
    VECOSIM_CLI_EXECUTABLE="$<TARGET_FILE:vecosim-cli>"
)
add_dependencies(live_session_test vecosim-cli vecosim_test_fmus)
set_tests_properties(live_session_test PROPERTIES TIMEOUT 600)
