# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Tests of the bundled FMUs. The esmini FMU, only with
# VECOSIM_BUILD_ESMINI: its messages through the FMI logger (no log.txt, nothing on stdout), its interface as
# the orchestration editor reads it, the build-tree folder of the bundled FMUs, headless runs with vecosim-cli (esmini ->
# trace writer, and esmini -> OSMPDummySensor in one engine process when the OSMP example FMUs are built), and on Linux
# the exported symbols of the binary.

if(VECOSIM_BUILD_ESMINI)
    vecosim_add_gtest(vecosim_bundled_tests
        SOURCES esmini_fmu_test.cpp
        LIBRARIES vecosim_cli vecosim_fmu_description
    )
    target_include_directories(vecosim_bundled_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
    target_compile_definitions(vecosim_bundled_tests PRIVATE
        VECOSIM_ESMINI_FMU="${VECOSIM_ESMINI_FMU}"
        VECOSIM_BUNDLED_FMU_DIR="${VECOSIM_BUNDLED_FMU_DIR}"
        VECOSIM_ESMINI_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data/esmini"
        VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
        VECOSIM_CLI_EXECUTABLE="$<TARGET_FILE:vecosim-cli>"
    )
    add_dependencies(vecosim_bundled_tests vecosim-cli vecosim_bundled_esmini)
    if(VECOSIM_OSMP_EXAMPLE_FMUS)
        target_compile_definitions(vecosim_bundled_tests PRIVATE VECOSIM_OSMP_DUMMY_SENSOR_FMU="${VECOSIM_OSMP_EXAMPLE_FMU_DIR}/OSMPDummySensor/OSMPDummySensor.fmu")
        add_dependencies(vecosim_bundled_tests OSMPDummySensor)
    endif()

    # Only the fmi2* functions are exported; checked with nm on the unpacked binary.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        if(CMAKE_NM)
            add_test(NAME esmini_fmu_exports_only_fmi2
                COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DLIBRARY=${VECOSIM_ESMINI_FMU_BINARY} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_exports.cmake)
        else()
            message(WARNING "nm was not found; the test of the esmini FMU's exported symbols is disabled.")
        endif()
    endif()
endif()

# The bundled lidar model: its interface from the real FMU, its staging next to
# its license, and with the esmini FMU two headless runs: without a CUDA device (the GPU hint) and, only where an NVIDIA
# GPU is present, with lidar detections.
if(VECOSIM_LIDAR_FMU)
    vecosim_add_gtest(vecosim_bundled_lidar_tests
        SOURCES lidar_fmu_test.cpp
        LIBRARIES vecosim_cli vecosim_fmu_description
    )
    target_include_directories(vecosim_bundled_lidar_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
    target_compile_definitions(vecosim_bundled_lidar_tests PRIVATE
        VECOSIM_LIDAR_FMU="${VECOSIM_LIDAR_FMU}"
        VECOSIM_BUNDLED_FMU_DIR="${VECOSIM_BUNDLED_FMU_DIR}"
        VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
        VECOSIM_CLI_EXECUTABLE="$<TARGET_FILE:vecosim-cli>"
        VECOSIM_LIDAR_LSAN_SUPPRESSIONS="${CMAKE_CURRENT_SOURCE_DIR}/lidar_lsan_suppressions.txt"
    )
    add_dependencies(vecosim_bundled_lidar_tests vecosim-cli vecosim_bundled_lidar)
    if(VECOSIM_BUILD_ESMINI)
        target_compile_definitions(vecosim_bundled_lidar_tests PRIVATE
            VECOSIM_ESMINI_FMU="${VECOSIM_ESMINI_FMU}"
            VECOSIM_ESMINI_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data/esmini"
        )
        add_dependencies(vecosim_bundled_lidar_tests vecosim_bundled_esmini)
    endif()
endif()
