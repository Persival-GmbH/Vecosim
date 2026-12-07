# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Tests of vecosim-cli: the command line parser and the console sink, the run in-process
# with Vecosim's test FMUs, and the executable as a child process (exit codes, Ctrl+C, a crashing FMU, no display). The
# engine process (`serve`) is tested in-process and as a child process against a test client that plays
# the GUI (tests/support/engine_link_test_client.h).

# The test system tests/data/systems/dummy_sensor runs the OSMP example FMUs, which are built for the tests only and
# only with a static protobuf built with -fPIC (tests/fmus/CMakeLists.txt); it is never shipped. The build copies the SSD
# and the two FMUs into <build>/tests/cli/dummy_sensor, where vecosim-cli can run it; the test compares its trace with the
# reference trace in tests/data/cli (Git LFS).
set(VECOSIM_DUMMY_SENSOR_DIR ${CMAKE_CURRENT_BINARY_DIR}/dummy_sensor)
set(VECOSIM_DUMMY_SENSOR_REFERENCE ${PROJECT_SOURCE_DIR}/tests/data/cli/20261113T000000Z_sd_380_32112_20_dummy_sensor_reference.osi)
if(VECOSIM_OSMP_EXAMPLE_FMUS)
    set(dummy_sensor_files ${VECOSIM_DUMMY_SENSOR_DIR}/dummy_sensor.ssd)
    set(dummy_sensor_commands COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PROJECT_SOURCE_DIR}/tests/data/systems/dummy_sensor/dummy_sensor.ssd ${VECOSIM_DUMMY_SENSOR_DIR}/)
    foreach(fmu IN ITEMS OSMPDummySource OSMPDummySensor)
        list(APPEND dummy_sensor_files ${VECOSIM_DUMMY_SENSOR_DIR}/fmus/${fmu}.fmu)
        list(APPEND dummy_sensor_commands COMMAND ${CMAKE_COMMAND} -E copy_if_different ${VECOSIM_OSMP_EXAMPLE_FMU_DIR}/${fmu}/${fmu}.fmu ${VECOSIM_DUMMY_SENSOR_DIR}/fmus/)
    endforeach()
    add_custom_command(OUTPUT ${dummy_sensor_files}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${VECOSIM_DUMMY_SENSOR_DIR}/fmus
        ${dummy_sensor_commands}
        DEPENDS ${PROJECT_SOURCE_DIR}/tests/data/systems/dummy_sensor/dummy_sensor.ssd OSMPDummySource OSMPDummySensor
        COMMENT "Copying the test system dummy_sensor with its FMUs"
        VERBATIM)
    add_custom_target(vecosim_test_system_dummy_sensor ALL DEPENDS ${dummy_sensor_files})
else()
    message(STATUS "The OSMP example FMUs are not built, so the test system dummy_sensor and its end-to-end test are skipped; "
        "vecosim-cli is tested end to end with Vecosim's own test FMUs.")
endif()

vecosim_add_gtest(vecosim_cli_tests
    SOURCES
        cli_app_test.cpp
        cli_process_test.cpp
        command_line_test.cpp
        console_sink_test.cpp
        link_outbox_test.cpp
        serve_process_test.cpp
        serve_test.cpp
        status_forwarder_test.cpp
    LIBRARIES vecosim_cli
)
target_include_directories(vecosim_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_cli_tests PRIVATE
    VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
    VECOSIM_CLI_EXECUTABLE="$<TARGET_FILE:vecosim-cli>"
)
add_dependencies(vecosim_cli_tests vecosim-cli vecosim_test_fmus)
if(VECOSIM_OSMP_EXAMPLE_FMUS)
    if(EXISTS ${VECOSIM_DUMMY_SENSOR_REFERENCE})
        file(SIZE ${VECOSIM_DUMMY_SENSOR_REFERENCE} reference_size)
    else()
        set(reference_size 0)
    endif()
    if(reference_size GREATER VECOSIM_LFS_POINTER_MAX_SIZE)
        target_compile_definitions(vecosim_cli_tests PRIVATE
            VECOSIM_DUMMY_SENSOR_SSD="${VECOSIM_DUMMY_SENSOR_DIR}/dummy_sensor.ssd"
            VECOSIM_DUMMY_SENSOR_REFERENCE="${VECOSIM_DUMMY_SENSOR_REFERENCE}")
        add_dependencies(vecosim_cli_tests vecosim_test_system_dummy_sensor)
    else()
        message(WARNING "The reference trace of the dummy sensor test system is missing or a Git LFS pointer; run 'git lfs pull' to enable its test.")
    endif()
endif()
