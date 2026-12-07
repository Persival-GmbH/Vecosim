# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Copies the example systems with everything they reference relative to themselves (the scenario, its road network,
# catalog and 3D models) into <build>/examples. There, as in both installed layouts, the folders
# examples and fmus are siblings, so the example SSDs reach the bundled FMUs staged in <build>/fmus as ../../../fmus
# without any rewriting; Help > Open Example System finds them there in development builds
# (platform/example_systems.h). The example trace is not copied: the GUI finds it in the source tree.

set(VECOSIM_BUILD_EXAMPLE_DIR ${PROJECT_BINARY_DIR}/examples)
# The test system dummy_sensor was copied here by earlier builds; it is no example (tests/cli copies it elsewhere now).
file(REMOVE_RECURSE ${VECOSIM_BUILD_EXAMPLE_DIR}/systems/dummy_sensor)
set(example_source_dir ${PROJECT_SOURCE_DIR}/examples)
file(GLOB_RECURSE example_files CONFIGURE_DEPENDS RELATIVE ${example_source_dir}
    ${example_source_dir}/models/*
    ${example_source_dir}/xodr/*
    ${example_source_dir}/xosc/*
    ${example_source_dir}/systems/*)
# The lidar example only where the lidar model is staged (64-bit Linux and Windows, bundled/lidar_32layer).
if(NOT VECOSIM_LIDAR_FMU)
    list(FILTER example_files EXCLUDE REGEX "^systems/two_vehicles_with_lidar/")
endif()
set(example_outputs "")
foreach(example_file IN LISTS example_files)
    set(output ${VECOSIM_BUILD_EXAMPLE_DIR}/${example_file})
    add_custom_command(OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${example_source_dir}/${example_file} ${output}
        DEPENDS ${example_source_dir}/${example_file}
        VERBATIM)
    list(APPEND example_outputs ${output})
endforeach()
add_custom_target(vecosim_build_examples ALL DEPENDS ${example_outputs} COMMENT "Copying the example systems into the build tree")
