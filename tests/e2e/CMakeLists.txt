# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# End-to-end tests: vecosim-cli runs with the bundled esmini FMU and the example scenario,
# compared with the reference traces in tests/data/e2e (Git LFS; regenerated with tools/update_reference_traces.sh),
# and the example systems copied into <build>/examples. Only with VECOSIM_BUILD_ESMINI.

if(NOT VECOSIM_BUILD_ESMINI)
    message(STATUS "VECOSIM_BUILD_ESMINI is OFF: the end-to-end tests are skipped.")
    return()
endif()

vecosim_add_gtest(vecosim_e2e_tests
    SOURCES e2e_test.cpp
    LIBRARIES vecosim_cli vecosim_editor vecosim_fmu_description
)
target_include_directories(vecosim_e2e_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_e2e_tests PRIVATE
    VECOSIM_ESMINI_FMU="${VECOSIM_ESMINI_FMU}"
    VECOSIM_SOURCE_EXAMPLE_DIR="${PROJECT_SOURCE_DIR}/examples"
    VECOSIM_BUILD_EXAMPLE_DIR="${VECOSIM_BUILD_EXAMPLE_DIR}"
    VECOSIM_E2E_REFERENCE_DIR="${PROJECT_SOURCE_DIR}/tests/data/e2e"
    VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
    VECOSIM_CLI_EXECUTABLE="$<TARGET_FILE:vecosim-cli>"
)
add_dependencies(vecosim_e2e_tests vecosim-cli vecosim_bundled_esmini vecosim_build_examples vecosim_test_fmus)
if(VECOSIM_OSMP_EXAMPLE_FMUS)
    target_compile_definitions(vecosim_e2e_tests PRIVATE VECOSIM_OSMP_DUMMY_SENSOR_FMU="${VECOSIM_OSMP_EXAMPLE_FMU_DIR}/OSMPDummySensor/OSMPDummySensor.fmu")
    add_dependencies(vecosim_e2e_tests OSMPDummySensor)
endif()
if(VECOSIM_LIDAR_FMU)
    target_compile_definitions(vecosim_e2e_tests PRIVATE VECOSIM_LIDAR_LSAN_SUPPRESSIONS="${PROJECT_SOURCE_DIR}/tests/bundled/lidar_lsan_suppressions.txt")
    add_dependencies(vecosim_e2e_tests vecosim_bundled_lidar)
endif()
