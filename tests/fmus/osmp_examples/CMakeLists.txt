# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The OSMP example FMUs OSMPDummySource and OSMPDummySensor, built from the unmodified sources and CMake files
# of the OSMP repository (MPL-2.0, git submodule tests/third_party/osi-sensor-model-packaging, v1.6.0). Test-only: never
# installed or shipped, so not listed in the About dialog.
#
# Their top-level examples/CMakeLists.txt is not used, because it builds its own copy of osi-cpp (a nested submodule
# that Vecosim does not need) and the network proxy. This folder stands in for it: it provides what the example folders
# expect from it (OSMPVERSION, OSIVERSION, the FMI 2.0 headers in examples/includes) and lets them link Vecosim's
# lib/osi-cpp (the same commit as their submodule, OSI 3.8.0) and Vecosim's protobuf.
#
# Protobuf: each FMU links OSI and protobuf statically, as the test executable does, so the process holds
# several independent copies of both. That only works with a static protobuf library; with a shared libprotobuf, every
# copy of OSI would register its messages in the one descriptor pool of that library, and protobuf aborts on the
# second registration ("File already exists in database"). The parent folder therefore includes this one only if
# protobuf is a static library that can be linked into a shared library (built with -fPIC).

set(VECOSIM_OSMP_EXAMPLES_DIR ${PROJECT_SOURCE_DIR}/tests/third_party/osi-sensor-model-packaging/examples)

file(READ ${VECOSIM_OSMP_EXAMPLES_DIR}/../VERSION osmp_version_file)
string(REGEX MATCH "VERSION_MAJOR *= *([0-9]+)" _ "${osmp_version_file}")
set(osmp_version_major ${CMAKE_MATCH_1})
string(REGEX MATCH "VERSION_MINOR *= *([0-9]+)" _ "${osmp_version_file}")
set(osmp_version_minor ${CMAKE_MATCH_1})
string(REGEX MATCH "VERSION_PATCH *= *([0-9]+)" _ "${osmp_version_file}")
set(OSMPVERSION "${osmp_version_major}.${osmp_version_minor}.${CMAKE_MATCH_1}")

get_directory_property(osi_version_major DIRECTORY ${PROJECT_SOURCE_DIR}/lib/osi-cpp DEFINITION VERSION_MAJOR)
get_directory_property(osi_version_minor DIRECTORY ${PROJECT_SOURCE_DIR}/lib/osi-cpp DEFINITION VERSION_MINOR)
get_directory_property(osi_version_patch DIRECTORY ${PROJECT_SOURCE_DIR}/lib/osi-cpp DEFINITION VERSION_PATCH)
set(OSIVERSION "${osi_version_major}.${osi_version_minor}.${osi_version_patch}")

# The examples use the FMI 2.0 headers of their repository; as system headers, so that warnings stay on our own code.
include_directories(SYSTEM ${VECOSIM_OSMP_EXAMPLES_DIR}/includes)
# The examples are not our code: no warnings from them, whatever the compiler's defaults are.
if(MSVC)
    add_compile_options(/w)
else()
    add_compile_options(-w)
endif()

# Each example packs its FMU itself, as <binary dir>/<name>/<name>.fmu.
foreach(example IN ITEMS OSMPDummySource OSMPDummySensor)
    add_subdirectory(${VECOSIM_OSMP_EXAMPLES_DIR}/${example} ${CMAKE_CURRENT_BINARY_DIR}/${example})
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Protobuf allocates its internal tables on first use and frees them only in ShutdownProtobufLibrary(), which
        # an FMU never calls. When such an FMU is unloaded, the tables become unreachable, and LeakSanitizer reports them
        # at the end of a sanitized test run. Marked "nodelete", the library stays mapped after dlclose, as the
        # memory of the FMU would stay allocated anyway.
        target_link_options(${example} PRIVATE -Wl,-z,nodelete)
    endif()
endforeach()
# The examples' build options (FMI logging, private log files, debugger traps) stay off.
mark_as_advanced(PUBLIC_LOGGING PRIVATE_LOGGING PRIVATE_LOG_PATH PRIVATE_LOG_PATH_SOURCE VERBOSE_FMI_LOGGING DEBUG_BREAKS)
