# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# FMUs for the FMI tests, built as .fmu archives at build time. Test-only: none of them is installed or
# shipped, so they are not listed in the About dialog.
#
# - Modelica Association Reference FMUs v0.0.42 (BSD-2-Clause, git submodule tests/third_party/Reference-FMUs): the FMI
#   2.0 Co-Simulation FMUs BouncingBall, Dahlquist, Feedthrough, Resource, Stair and VanDerPol, plus the FMI 3.0
#   Dahlquist to check that FMI 3.0 is rejected. Built with their own CMake project through ExternalProject,
#   because it sets global compiler flags (-Werror, a static MSVC runtime, hidden visibility) and builds one FMI version
#   per configuration. They are built without sanitizers, which is fine for loading them into a sanitized test.
# - Vecosim's test FMU (vecosim_test_fmu.cpp): fails, finishes, logs and crashes on request; a second variant lacks
#   fmi2DoStep. The variants TestSource, TestSensor, TestTraffic and TestLoopSource add OSMP ports for the engine tests;
#   they encode their OSI messages by hand and need neither OSI nor protobuf, so they run everywhere.
# - The OSMP example FMUs OSMPDummySource and OSMPDummySensor v1.6.0 (MPL-2.0, git submodule
#   tests/third_party/osi-sensor-model-packaging) for the OSMP tests; see osmp_examples/CMakeLists.txt.

include(ExternalProject)

set(VECOSIM_REFERENCE_FMUS_SOURCE_DIR ${PROJECT_SOURCE_DIR}/tests/third_party/Reference-FMUs)
if(NOT EXISTS ${VECOSIM_REFERENCE_FMUS_SOURCE_DIR}/CMakeLists.txt)
    message(FATAL_ERROR "The Reference FMUs are missing; run 'git submodule update --init --recursive'.")
endif()

set(VECOSIM_REFERENCE_FMI2_MODELS BouncingBall Dahlquist Feedthrough Resource Stair VanDerPol)
set(VECOSIM_REFERENCE_FMI3_MODELS Dahlquist)

# Builds the given models of the Reference FMUs for one FMI version; the .fmu files end up in <binary dir>/fmus.
function(vecosim_add_reference_fmus fmi_version)
    set(models ${ARGN})
    set(binary_dir ${CMAKE_CURRENT_BINARY_DIR}/reference_fmus_fmi${fmi_version})
    set(byproducts "")
    foreach(model IN LISTS models)
        list(APPEND byproducts ${binary_dir}/fmus/${model}.fmu)
    endforeach()
    ExternalProject_Add(vecosim_reference_fmus_fmi${fmi_version}
        SOURCE_DIR ${VECOSIM_REFERENCE_FMUS_SOURCE_DIR}
        BINARY_DIR ${binary_dir}
        CMAKE_ARGS -DFMI_VERSION=${fmi_version} -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release --target ${models}
        INSTALL_COMMAND ""
        BUILD_BYPRODUCTS ${byproducts}
    )
endfunction()

vecosim_add_reference_fmus(2 ${VECOSIM_REFERENCE_FMI2_MODELS})
vecosim_add_reference_fmus(3 ${VECOSIM_REFERENCE_FMI3_MODELS})

if(WIN32)
    set(VECOSIM_TEST_FMU_PLATFORM win64)
else()
    set(VECOSIM_TEST_FMU_PLATFORM linux64)
endif()
set(VECOSIM_TEST_FMU_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/fmus)
file(MAKE_DIRECTORY ${VECOSIM_TEST_FMU_OUTPUT_DIR})

# Number of the variables of modelDescription.xml.in before the OSMP variables; the OSMP outputs are listed by index.
set(VECOSIM_TEST_FMU_FIXED_VARIABLE_COUNT 13)
set(VECOSIM_TEST_FMU_OSI_VERSION 3.8.0)
set(VECOSIM_TEST_FMU_OSMP_NAMESPACE "xmlns:osmp=\"http://xsd.pmsf.net/OSISensorModelPackaging\"")

# Writes the model description variables of OSMP ports into the variables VARIABLES and OUTPUTS of the caller. Each
# port is "<name>:<input|output|request|config>:<OSI message>"; the value references start at 100, three per port, in
# the order of the ports, as vecosim_test_fmu.cpp expects.
function(vecosim_test_fmu_osmp_variables)
    set(variables "")
    set(outputs "")
    set(reference 100)
    set(index ${VECOSIM_TEST_FMU_FIXED_VARIABLE_COUNT})
    foreach(port IN LISTS ARGN)
        string(REPLACE ":" ";" fields "${port}")
        list(GET fields 0 port_name)
        list(GET fields 1 kind)
        list(GET fields 2 message)
        if(kind STREQUAL "input")
            set(attributes "causality=\"input\" variability=\"discrete\"")
            set(value "<Integer start=\"0\"/>")
        elseif(kind STREQUAL "output")
            set(attributes "causality=\"output\" variability=\"discrete\" initial=\"exact\"")
            set(value "<Integer start=\"0\"/>")
        elseif(kind STREQUAL "request")
            set(attributes "causality=\"calculatedParameter\" variability=\"fixed\" initial=\"calculated\"")
            set(value "<Integer/>")
        else()
            set(attributes "causality=\"parameter\" variability=\"fixed\"")
            set(value "<Integer start=\"0\"/>")
        endif()
        foreach(role IN ITEMS base.lo base.hi size)
            math(EXPR index "${index} + 1")
            string(APPEND variables "    <ScalarVariable name=\"${port_name}.${role}\" valueReference=\"${reference}\" ${attributes}>${value}"
                "<Annotations><Tool name=\"net.pmsf.osmp\" ${VECOSIM_TEST_FMU_OSMP_NAMESPACE}><osmp:osmp-binary-variable name=\"${port_name}\" role=\"${role}\" "
                "mime-type=\"application/x-open-simulation-interface; type=${message}; version=${VECOSIM_TEST_FMU_OSI_VERSION}\"/></Tool></Annotations></ScalarVariable>\n")
            if(kind STREQUAL "output")
                string(APPEND outputs "      <Unknown index=\"${index}\"/>\n")
            endif()
            math(EXPR reference "${reference} + 1")
        endforeach()
    endforeach()
    set(VARIABLES "${variables}" PARENT_SCOPE)
    set(OUTPUTS "${outputs}" PARENT_SCOPE)
endfunction()

# Builds a variant of the test FMU and packs <name>.fmu after each build. PORTS: OSMP ports, see
# vecosim_test_fmu_osmp_variables(); they must match the role chosen by DEFINITIONS. ONCE_PER_PROCESS sets the FMI flag
# canBeInstantiatedOnlyOncePerProcess.
function(vecosim_add_test_fmu name)
    cmake_parse_arguments(ARG "ONCE_PER_PROCESS" "" "DEFINITIONS;PORTS" ${ARGN})
    set(staging ${CMAKE_CURRENT_BINARY_DIR}/${name})
    add_library(${name} SHARED vecosim_test_fmu.cpp)
    target_link_libraries(${name} PRIVATE vecosim_fmi2_headers)
    target_compile_definitions(${name} PRIVATE ${ARG_DEFINITIONS})
    # The generator expressions keep multi-configuration generators from adding a folder per configuration.
    set_target_properties(${name} PROPERTIES
        PREFIX ""
        LIBRARY_OUTPUT_DIRECTORY ${staging}/binaries/${VECOSIM_TEST_FMU_PLATFORM}$<0:>
        RUNTIME_OUTPUT_DIRECTORY ${staging}/binaries/${VECOSIM_TEST_FMU_PLATFORM}$<0:>
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/import_libraries$<0:>
    )
    set(VECOSIM_TEST_FMU_NAME ${name})
    set(VECOSIM_TEST_FMU_COSIMULATION_ATTRIBUTES "")
    if(ARG_ONCE_PER_PROCESS)
        set(VECOSIM_TEST_FMU_COSIMULATION_ATTRIBUTES " canBeInstantiatedOnlyOncePerProcess=\"true\"")
    endif()
    set(VECOSIM_TEST_FMU_OSMP_ANNOTATION "")
    set(VECOSIM_TEST_FMU_OSMP_VARIABLES "")
    set(VECOSIM_TEST_FMU_OSMP_OUTPUTS "")
    if(ARG_PORTS)
        vecosim_test_fmu_osmp_variables(${ARG_PORTS})
        set(VECOSIM_TEST_FMU_OSMP_VARIABLES "${VARIABLES}")
        set(VECOSIM_TEST_FMU_OSMP_OUTPUTS "${OUTPUTS}")
        string(CONCAT VECOSIM_TEST_FMU_OSMP_ANNOTATION "  <VendorAnnotations>\n    <Tool name=\"net.pmsf.osmp\" ${VECOSIM_TEST_FMU_OSMP_NAMESPACE}><osmp:osmp version=\"1.6.0\" "
            "osi-version=\"${VECOSIM_TEST_FMU_OSI_VERSION}\"/></Tool>\n  </VendorAnnotations>\n")
    endif()
    configure_file(modelDescription.xml.in ${staging}/modelDescription.xml @ONLY)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E tar cf ${VECOSIM_TEST_FMU_OUTPUT_DIR}/${name}.fmu --format=zip modelDescription.xml binaries
        WORKING_DIRECTORY ${staging}
        BYPRODUCTS ${VECOSIM_TEST_FMU_OUTPUT_DIR}/${name}.fmu
        COMMENT "Packing ${name}.fmu"
        VERBATIM
    )
endfunction()

vecosim_add_test_fmu(VecosimTestFmu)
vecosim_add_test_fmu(VecosimTestFmuWithoutDoStep DEFINITIONS VECOSIM_TEST_FMU_WITHOUT_DO_STEP)
# OSMP variants for the engine tests; see vecosim_test_fmu.cpp.
vecosim_add_test_fmu(TestSource DEFINITIONS VECOSIM_TEST_FMU_SOURCE PORTS OSMPSensorViewOut:output:SensorView)
vecosim_add_test_fmu(TestSourceOncePerProcess ONCE_PER_PROCESS DEFINITIONS VECOSIM_TEST_FMU_SOURCE PORTS OSMPSensorViewOut:output:SensorView)
vecosim_add_test_fmu(TestSensor DEFINITIONS VECOSIM_TEST_FMU_SENSOR
    PORTS OSMPSensorViewIn:input:SensorView OSMPSensorDataOut:output:SensorData OSMPSensorViewInConfigRequest:request:SensorViewConfiguration
          OSMPSensorViewInConfig:config:SensorViewConfiguration)
vecosim_add_test_fmu(TestTraffic DEFINITIONS VECOSIM_TEST_FMU_TRAFFIC PORTS OSMPSensorViewIn:input:SensorView OSMPTrafficUpdateOut:output:TrafficUpdate)
vecosim_add_test_fmu(TestLoopSource DEFINITIONS VECOSIM_TEST_FMU_LOOP_SOURCE PORTS OSMPTrafficUpdateIn:input:TrafficUpdate OSMPSensorViewOut:output:SensorView)

# All test FMUs, for the tests to depend on.
add_custom_target(vecosim_test_fmus)
add_dependencies(vecosim_test_fmus vecosim_reference_fmus_fmi2 vecosim_reference_fmus_fmi3 VecosimTestFmu VecosimTestFmuWithoutDoStep TestSource TestSensor TestTraffic
    TestLoopSource TestSourceOncePerProcess)

# The OSMP example FMUs carry their own copies of OSI and protobuf, like every OSMP FMU that is to run next to others.
# That needs a static protobuf library that can be linked into a shared library (see osmp_examples/CMakeLists.txt). On
# Windows, vcpkg's static triplet provides one; elsewhere it is checked here: the libprotobuf.a of Ubuntu's
# libprotobuf-dev is not built with -fPIC, a protobuf built from source with -fPIC is.
set(VECOSIM_OSMP_EXAMPLE_FMUS ON)
if(NOT WIN32)
    get_target_property(protobuf_type protobuf::libprotobuf TYPE)
    set(protobuf_file "")
    foreach(candidate IN ITEMS "${Protobuf_LIBRARY_RELEASE}" "${Protobuf_LIBRARY_DEBUG}" "${Protobuf_LIBRARY}")
        if(NOT protobuf_file AND candidate AND NOT candidate MATCHES "NOTFOUND")
            set(protobuf_file "${candidate}")
        endif()
    endforeach()
    if(protobuf_type STREQUAL "SHARED_LIBRARY" OR (NOT protobuf_type STREQUAL "STATIC_LIBRARY" AND NOT protobuf_file MATCHES "\\.a$"))
        set(VECOSIM_OSMP_EXAMPLE_FMUS OFF)
        set(osmp_examples_problem "protobuf is a shared library")
    else()
        # The result is cached; checked again when another protobuf library is chosen.
        if(NOT "${VECOSIM_PROTOBUF_PIC_CHECKED_LIBRARY}" STREQUAL "${protobuf_file}")
            unset(VECOSIM_PROTOBUF_LINKS_INTO_SHARED_LIBRARY CACHE)
            set(VECOSIM_PROTOBUF_PIC_CHECKED_LIBRARY "${protobuf_file}" CACHE INTERNAL "Protobuf library of the last -fPIC check")
        endif()
        # Lists are passed with escaped separators, or CMAKE_FLAGS would split them.
        string(REPLACE ";" "\\;" protobuf_prefix_path "${CMAKE_PREFIX_PATH}")
        try_compile(VECOSIM_PROTOBUF_LINKS_INTO_SHARED_LIBRARY
            ${CMAKE_CURRENT_BINARY_DIR}/protobuf_pic_check ${CMAKE_CURRENT_SOURCE_DIR}/protobuf_pic_check protobuf_pic_check
            CMAKE_FLAGS
                "-DCMAKE_PREFIX_PATH=${protobuf_prefix_path}"
                "-DProtobuf_USE_STATIC_LIBS=${Protobuf_USE_STATIC_LIBS}"
                "-DProtobuf_LIBRARY=${Protobuf_LIBRARY}"
                "-DProtobuf_INCLUDE_DIR=${Protobuf_INCLUDE_DIR}"
        )
        if(NOT VECOSIM_PROTOBUF_LINKS_INTO_SHARED_LIBRARY)
            set(VECOSIM_OSMP_EXAMPLE_FMUS OFF)
            set(osmp_examples_problem "the static protobuf library is not built with -fPIC")
        endif()
    endif()
endif()
if(VECOSIM_OSMP_EXAMPLE_FMUS)
    if(NOT EXISTS ${PROJECT_SOURCE_DIR}/tests/third_party/osi-sensor-model-packaging/examples/OSMPDummySensor/CMakeLists.txt)
        message(FATAL_ERROR "The OSMP examples are missing; run 'git submodule update --init --recursive'.")
    endif()
    add_subdirectory(osmp_examples)
    add_dependencies(vecosim_test_fmus OSMPDummySource OSMPDummySensor)
    set(VECOSIM_OSMP_EXAMPLE_FMU_DIR ${CMAKE_CURRENT_BINARY_DIR}/osmp_examples PARENT_SCOPE)
else()
    message(WARNING "The OSMP example FMUs cannot be built (${osmp_examples_problem}); the OSMP tests with them are disabled. "
        "Use a static protobuf built with -fPIC and configure with -DProtobuf_USE_STATIC_LIBS=ON.")
endif()
set(VECOSIM_OSMP_EXAMPLE_FMUS ${VECOSIM_OSMP_EXAMPLE_FMUS} PARENT_SCOPE)

set(VECOSIM_REFERENCE_FMI2_DIR ${CMAKE_CURRENT_BINARY_DIR}/reference_fmus_fmi2/fmus PARENT_SCOPE)
set(VECOSIM_REFERENCE_FMI3_DIR ${CMAKE_CURRENT_BINARY_DIR}/reference_fmus_fmi3/fmus PARENT_SCOPE)
set(VECOSIM_TEST_FMU_DIR ${VECOSIM_TEST_FMU_OUTPUT_DIR} PARENT_SCOPE)
