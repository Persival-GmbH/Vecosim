# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Tests of the engine: unit tests of its nodes and the crash handler, and integration tests that
# run systems of Vecosim's OSMP test FMUs (tests/fmus: TestSource, TestSensor, TestTraffic, TestLoopSource) through
# SystemRunner. The test FMUs need neither OSI nor protobuf, so these tests run with any protobuf library.
vecosim_add_gtest(vecosim_engine_tests
    SOURCES
        crash_test.cpp
        mcap_decompression_test.cpp
        run_directory_test.cpp
        node_test.cpp
        system_runner_test.cpp
        trace_player_node_test.cpp
        trace_player_system_test.cpp
        trace_source_test.cpp
        visualizer_node_test.cpp
    LIBRARIES vecosim_engine vecosim_zstd vecosim_lz4
)
target_include_directories(vecosim_engine_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_engine_tests PRIVATE
    VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
    VECOSIM_ENGINE_TEST_OUTPUT_DIR="${CMAKE_CURRENT_BINARY_DIR}/output"
    VECOSIM_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
add_dependencies(vecosim_engine_tests vecosim_test_fmus)
