# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the FMU library. The FMU archives are built in the tests with miniz; the model
# description fixtures are small text files in tests/data/fmi. The FMI runtime is tested with fake FMI functions and
# with real FMUs (tests/fmus): the Modelica Reference FMUs and Vecosim's test FMU. The OSMP exchange is tested
# with a fake FMU and with the OSMP example FMUs, if those can be built (see tests/fmus/CMakeLists.txt).
vecosim_add_gtest(vecosim_fmi_tests
    SOURCES
        fmi2_fmu_test.cpp
        fmi2_logger_test.cpp
        fmu_archive_test.cpp
        fmu_checks_test.cpp
        fmu_corpus_test.cpp
        fmu_interface_test.cpp
        known_fmus_test.cpp
        fmu_paths_test.cpp
        fmu_runtime_test.cpp
        model_description_test.cpp
        osmp_configuration_test.cpp
        osmp_exchange_test.cpp
        osmp_ports_test.cpp
        shared_library_test.cpp
    LIBRARIES vecosim_fmi vecosim_miniz
)
target_include_directories(vecosim_fmi_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_fmi_tests PRIVATE
    VECOSIM_FMI_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data/fmi"
    VECOSIM_REFERENCE_FMI2_DIR="${VECOSIM_REFERENCE_FMI2_DIR}"
    VECOSIM_REFERENCE_FMI3_DIR="${VECOSIM_REFERENCE_FMI3_DIR}"
    VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}"
)
add_dependencies(vecosim_fmi_tests vecosim_test_fmus)
if(VECOSIM_OSMP_EXAMPLE_FMUS)
    target_sources(vecosim_fmi_tests PRIVATE osmp_examples_test.cpp)
    target_compile_definitions(vecosim_fmi_tests PRIVATE VECOSIM_OSMP_EXAMPLE_FMU_DIR="${VECOSIM_OSMP_EXAMPLE_FMU_DIR}")
endif()

# the FMU description, which the GUI may link, never loads FMU binaries.
get_target_property(VECOSIM_FMU_DESCRIPTION_SOURCES vecosim_fmu_description SOURCES)
foreach(loader_source IN ITEMS shared_library.cpp fmi2_fmu.cpp fmu.cpp)
    if(loader_source IN_LIST VECOSIM_FMU_DESCRIPTION_SOURCES)
        message(FATAL_ERROR "vecosim_fmu_description must not contain ${loader_source}, which loads FMU binaries.")
    endif()
endforeach()
get_target_property(VECOSIM_FMU_DESCRIPTION_LIBRARIES vecosim_fmu_description LINK_LIBRARIES)
if("vecosim_fmi" IN_LIST VECOSIM_FMU_DESCRIPTION_LIBRARIES OR "${CMAKE_DL_LIBS}" IN_LIST VECOSIM_FMU_DESCRIPTION_LIBRARIES)
    message(FATAL_ERROR "vecosim_fmu_description must not link vecosim_fmi or the dynamic loader.")
endif()
