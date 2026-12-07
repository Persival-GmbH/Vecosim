# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The esmini OSMP FMU, built by bundled/esmini/CMakeLists.txt as an ExternalProject in Release: esmini's
# upstream wrapper lib/esmini/OSMP_FMU/esmini.cpp linked statically with esmini's libraries and esmini's OSI package.
#
# - The wrapper and the model description template are used unchanged from the submodule. Since esmini PR #861 they send
#   esmini's messages through the FMI logger (category "esmini", no log.txt), call SE_Close on free, declare the right
#   MIME types and list no SourceFiles.
# - Only the fmi2* functions are exported (a version script on Linux, a .def file on Windows); every other symbol, among
#   them those of OSI and protobuf, stays inside the FMU, so it never meets the protobuf of the engine or of another FMU
#   in the same process.
# - The model description is the template with the version, GUID, time stamp and the OSI and OSMP versions filled in
#   here, since esmini's own OSMP_FMU/CMakeLists.txt is not used.
# - documentation/licenses/ holds the license texts of esmini and of everything compiled into the FMU, so the
#   FMU stays compliant when it is copied out of Vecosim.

cmake_minimum_required(VERSION 3.22)
project(vecosim_esmini_fmu LANGUAGES C CXX)

foreach(variable IN ITEMS ESMINI_SOURCE_DIR ESMINI_BINARY_DIR ESMINI_VERSION ESMINI_COMMIT OSI_PACKAGE_DIR OSI_VERSION OSMP_VERSION FMI2_HEADERS_DIR LICENSE_DIR FMU_FILE)
    if("${${variable}}" STREQUAL "")
        message(FATAL_ERROR "${variable} is not set; this project is built by bundled/esmini/CMakeLists.txt.")
    endif()
endforeach()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32)
    set(fmi_platform win64)
else()
    set(fmi_platform linux64)
endif()
set(staging_dir ${CMAKE_CURRENT_BINARY_DIR}/fmu)

# --- The shared library ----------------------------------------------------------------------------------------------

add_library(esmini SHARED ${ESMINI_SOURCE_DIR}/OSMP_FMU/esmini.cpp)
# The generator expression keeps multi-configuration generators from adding a folder per configuration.
set_target_properties(esmini PROPERTIES
    PREFIX ""
    LIBRARY_OUTPUT_DIRECTORY ${staging_dir}/binaries/${fmi_platform}$<0:>
    RUNTIME_OUTPUT_DIRECTORY ${staging_dir}/binaries/${fmi_platform}$<0:>
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/import_library$<0:>
)
# FMU_SHARED_OBJECT: the fmi2* functions without a name prefix, as an FMU exports them.
target_compile_definitions(esmini PRIVATE FMU_SHARED_OBJECT)
# esmini.h, esmini's logger (CommonMini, fmt) for the log callback, and Vecosim's copy of the official FMI 2.0 headers
# (lib/fmi) instead of esmini's submodule externals/fmi2. Without _USE_OSG: no viewer.
target_include_directories(esmini SYSTEM PRIVATE ${ESMINI_SOURCE_DIR}/OSMP_FMU ${ESMINI_SOURCE_DIR}/EnvironmentSimulator/Libraries/esminiLib
                                                 ${ESMINI_SOURCE_DIR}/EnvironmentSimulator/Modules/CommonMini ${ESMINI_SOURCE_DIR}/externals/fmt/include
                                                 ${OSI_PACKAGE_DIR}/include ${FMI2_HEADERS_DIR})

# esmini's static libraries (target esminiLib_static of its build) and the static libraries of the OSI package.
set(esmini_libraries
    EnvironmentSimulator/Libraries/esminiLib/esminiLib_static
    EnvironmentSimulator/Modules/PlayerBase/PlayerBase
    EnvironmentSimulator/Modules/ScenarioEngine/ScenarioEngine
    EnvironmentSimulator/Modules/Controllers/Controllers
    EnvironmentSimulator/Modules/RoadManager/RoadManager
    EnvironmentSimulator/Modules/CommonMini/CommonMini
    EnvironmentSimulator/Modules/RoadManager/pugixml_lib
    externals/fmt/fmt
)
set(library_files "")
foreach(library IN LISTS esmini_libraries)
    get_filename_component(library_dir ${library} DIRECTORY)
    get_filename_component(library_name ${library} NAME)
    set(library_path ${ESMINI_BINARY_DIR}/${library_dir})
    if(ESMINI_LIBRARY_SUBDIR)
        string(APPEND library_path /${ESMINI_LIBRARY_SUBDIR})
    endif()
    list(APPEND library_files ${library_path}/${CMAKE_STATIC_LIBRARY_PREFIX}${library_name}${CMAKE_STATIC_LIBRARY_SUFFIX})
endforeach()
if(WIN32)
    set(osi_libraries open_simulation_interface_pic libprotobuf absl_combined libupb utf8_validity utf8_range zlibstatic)
    set(osi_library_suffix .lib)
else()
    set(osi_libraries libopen_simulation_interface_pic libprotobuf absl_combined libupb libutf8_validity libutf8_range libz)
    set(osi_library_suffix .a)
endif()
foreach(library IN LISTS osi_libraries)
    list(APPEND library_files ${OSI_PACKAGE_DIR}/lib/release/${library}${osi_library_suffix})
endforeach()

# A missing library would otherwise only show up as an unclear link error (e.g. after an esmini update).
foreach(library_file IN LISTS library_files)
    if(NOT EXISTS ${library_file})
        message(FATAL_ERROR "A library of esmini or its OSI package is missing: ${library_file}")
    endif()
endforeach()

if(MSVC)
    # Like esmini's libraries and the OSI package: release C runtime as a DLL (/MD), UTF-8 sources.
    set_property(TARGET esmini PROPERTY MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
    target_compile_definitions(esmini PRIVATE NOMINMAX)
    # Upstream code: no warnings from it.
    target_compile_options(esmini PRIVATE /utf-8 /bigobj /permissive- /w)
    target_sources(esmini PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/esmini.def)
    # Ws2_32 and winmm as in esmini's own FMU build.
    target_link_libraries(esmini PRIVATE ${library_files} Ws2_32 winmm)
else()
    find_package(Threads REQUIRED)
    target_compile_options(esmini PRIVATE -w)
    # The libraries refer to each other, so they are linked as a group. --exclude-libs keeps their symbols out of the
    # dynamic symbol table, the version script exports only fmi2*, --no-undefined makes a missing library a link error,
    # and -s strips the binary.
    #
    # -z nodelete: the library stays mapped after dlclose. Protobuf and esmini allocate global state that is never
    # freed, even after SE_Close; once unmapped, LeakSanitizer reports it at the end of a sanitized
    # engine run. The memory would stay allocated anyway, as for the OSMP example FMUs.
    target_link_libraries(esmini PRIVATE -Wl,--start-group ${library_files} -Wl,--end-group Threads::Threads ${CMAKE_DL_LIBS} m)
    target_link_options(esmini PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/fmi2.map -Wl,--exclude-libs,ALL -Wl,--no-undefined -Wl,-z,nodelete -s)
    set_property(TARGET esmini APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/fmi2.map)
endif()

# --- The model description -------------------------------------------------------------------------------------------

# esmini's template (MIME types, no SourceFiles, the log category "esmini"); a change reconfigures this project.
set(template_file ${ESMINI_SOURCE_DIR}/OSMP_FMU/modelDescription.in.xml)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${template_file})
file(READ ${template_file} template)

# The placeholders of the template. The GUID changes with the interface and the version; the time stamp follows
# SOURCE_DATE_EPOCH if it is set.
set(VERSION ${ESMINI_VERSION})
set(OSIVERSION ${OSI_VERSION})
set(OSMPVERSION ${OSMP_VERSION})
string(MD5 guid_hash "${template}${ESMINI_VERSION}${OSI_VERSION}${OSMP_VERSION}")
string(SUBSTRING ${guid_hash} 0 8 guid_1)
string(SUBSTRING ${guid_hash} 8 4 guid_2)
string(SUBSTRING ${guid_hash} 12 4 guid_3)
string(SUBSTRING ${guid_hash} 16 4 guid_4)
string(SUBSTRING ${guid_hash} 20 12 guid_5)
set(FMUGUID "{${guid_1}-${guid_2}-${guid_3}-${guid_4}-${guid_5}}")
string(TIMESTAMP FMUTIMESTAMP "%Y-%m-%dT%H:%M:%SZ" UTC)
string(CONFIGURE "${template}" model_description @ONLY)
string(REGEX MATCH "@[A-Za-z_]+@" leftover "${model_description}")
if(leftover)
    message(FATAL_ERROR "esmini's modelDescription.in.xml has a placeholder that is not filled in: ${leftover}")
endif()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/modelDescription.xml CONTENT "${model_description}" @ONLY)

# --- Packing ---------------------------------------------------------------------------------------------------------

# License texts of everything in the binary, from Vecosim's licenses folder (copies of the upstream texts, see
# licenses/README.md). The About dialog lists the same components (src/about/third_party_components.cpp).
set(license_files
    esmini.txt
    esmini-fmt.txt
    esmini-pugixml.txt
    esmini-expr.txt
    esmini-tiny-yaml.txt
    esmini-odrspiral.txt
    esmini-clothoids.txt
    esmini-jrc-fsm-EUPL-1.2.txt
    open-simulation-interface.txt
    protobuf.txt
    abseil.txt
    utf8_range.txt
    zlib.txt
)
if(WIN32)
    list(APPEND license_files esmini-dirent.txt)
endif()
set(license_commands "")
set(license_sources "")
foreach(file IN LISTS license_files)
    list(APPEND license_sources ${LICENSE_DIR}/${file})
    list(APPEND license_commands COMMAND ${CMAKE_COMMAND} -E copy ${LICENSE_DIR}/${file} ${staging_dir}/documentation/licenses/${file})
endforeach()
# The full Apache-2.0 text that odrSpiral's notice refers to.
list(APPEND license_sources ${LICENSE_DIR}/ktx-software-Apache-2.0.txt)
list(APPEND license_commands COMMAND ${CMAKE_COMMAND} -E copy ${LICENSE_DIR}/ktx-software-Apache-2.0.txt ${staging_dir}/documentation/licenses/Apache-2.0.txt)

# Which text belongs to which component, and where the source code is (MPL-2.0, EUPL-1.2).
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/README.txt.in ${CMAKE_CURRENT_BINARY_DIR}/README.txt @ONLY)

add_custom_command(OUTPUT ${FMU_FILE}
    COMMAND ${CMAKE_COMMAND} -E remove_directory ${staging_dir}/documentation
    COMMAND ${CMAKE_COMMAND} -E make_directory ${staging_dir}/documentation/licenses
    ${license_commands}
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/README.txt ${staging_dir}/documentation/licenses/README.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/modelDescription.xml ${staging_dir}/modelDescription.xml
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/output
    COMMAND ${CMAKE_COMMAND} -E chdir ${staging_dir} ${CMAKE_COMMAND} -E tar cf ${CMAKE_CURRENT_BINARY_DIR}/output/esmini.fmu --format=zip modelDescription.xml
        binaries/${fmi_platform}/$<TARGET_FILE_NAME:esmini> documentation
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/output/esmini.fmu ${FMU_FILE}
    DEPENDS esmini ${CMAKE_CURRENT_BINARY_DIR}/modelDescription.xml ${license_sources} ${CMAKE_CURRENT_BINARY_DIR}/README.txt
    COMMENT "Packing esmini.fmu"
    VERBATIM
)
add_custom_target(esmini_fmu ALL DEPENDS ${FMU_FILE})
