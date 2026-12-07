# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the co-simulation scheduler with fake nodes and a fake clock: no FMUs, threads or
# real sleeps.
vecosim_add_gtest(vecosim_cosim_tests
    SOURCES
        execution_plan_test.cpp
        osi_buffer_test.cpp
        pacer_test.cpp
        rational_test.cpp
        run_control_test.cpp
        simulation_test.cpp
        system_model_test.cpp
    LIBRARIES vecosim_cosim
)
target_include_directories(vecosim_cosim_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
