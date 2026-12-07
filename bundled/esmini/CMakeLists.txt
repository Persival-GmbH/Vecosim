# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The bundled esmini OSMP FMU: esmini (MPL-2.0, git submodule lib/esmini at commit cb19608d of
# esmini's dev branch, 3.12.1 with the OSMP FMU fixes of esmini PR #861, not yet in a release) and its OSMP FMU, built
# from source into <build>/fmus/esmini.fmu. Option VECOSIM_BUILD_ESMINI (root CMakeLists.txt) turns it
# off.
#
# 1. esmini's prebuilt OSI package (OSI 3.8.0 with protobuf 29.3, abseil, upb, utf8_range and zlib, all static; release
#    osi-v3.8.0_1 of esmini-dependencies) is downloaded at configure time, pinned by its SHA-256, once per build folder
#    (or taken from VECOSIM_ESMINI_OSI_PACKAGE for offline builds). It is unpacked where esmini's CMake looks for it,
#    lib/esmini/externals/osi/v3.8.0_1/<linux|v10>, a folder esmini's .gitignore ignores, so the submodule stays clean.
#    Nothing else is downloaded: no OpenSceneGraph, SUMO, implot, PROJ, googletest or 3D models (DOWNLOAD_EXTERNALS=OFF).
# 2. ExternalProject vecosim_esmini_libs builds esmini's static libraries with esmini's own CMake, always as Release:
#    the FMU is a shipped artifact, not code under test, so it is built the same way in the debug and sanitize builds.
# 3. ExternalProject vecosim_esmini_fmu (fmu/CMakeLists.txt) compiles the unchanged upstream wrapper
#    lib/esmini/OSMP_FMU/esmini.cpp against those libraries and packs the FMU. esmini's own OSMP_FMU/CMakeLists.txt is not used: it links OpenSceneGraph, SUMO
#    and implot unconditionally, finds the libraries through fixed ../build paths and leaves the OSI version of the
#    model description empty.
#
# The FMU is a separate project for the same reason as the Reference FMUs in tests/fmus: Vecosim's global compile
# options (sanitizers, coverage) must not reach it.

include(ExternalProject)

# Versions of what goes into the FMU; keep them in sync with src/about/third_party_components.cpp.
# esmini is a commit of its dev branch after the release preparation of 3.12.1, which is not tagged yet: its release
# notes name 3.12.1 and 'git describe' gives v3.12.0-3-gcb19608d (esmini's own version info, CommonMini/version.cmake).
# The stated version is therefore 3.12.1-dev+<commit>. Once a release contains the commit, set VECOSIM_ESMINI_COMMIT to
# that release's commit and the label to the plain version.
set(VECOSIM_ESMINI_VERSION 3.12.1)
set(VECOSIM_ESMINI_COMMIT cb19608de243fc601949ac2e1a77039b57e75f74)
string(SUBSTRING ${VECOSIM_ESMINI_COMMIT} 0 8 esmini_short_commit)
set(VECOSIM_ESMINI_VERSION_LABEL ${VECOSIM_ESMINI_VERSION}-dev+${esmini_short_commit})
set(VECOSIM_ESMINI_OSI_VERSION 3.8.0)
set(VECOSIM_ESMINI_OSI_RELEASE_TAG v3.8.0_1)
# OSMP version the upstream FMU declares (OSMP_FMU/CMakeLists.txt sets it, but does not fill it into the template).
set(VECOSIM_ESMINI_OSMP_VERSION 1.4.0)

set(esmini_source_dir ${PROJECT_SOURCE_DIR}/lib/esmini)
if(NOT EXISTS ${esmini_source_dir}/CMakeLists.txt OR NOT EXISTS ${esmini_source_dir}/externals/fmt/CMakeLists.txt)
    message(FATAL_ERROR "esmini or its submodule externals/fmt is missing; run 'git submodule update --init --recursive', "
        "or configure with -DVECOSIM_BUILD_ESMINI=OFF to build without the bundled esmini FMU.")
endif()
# The submodule and the versions above (and the About dialog) must be updated together: the newest
# release notes entry names the version, and in a git checkout the submodule must be at the pinned commit (a source
# archive without git metadata is checked by the release notes only).
file(STRINGS ${esmini_source_dir}/release_notes.md esmini_release LIMIT_COUNT 1 REGEX "^### .* Version ")
string(REPLACE "." "\\." esmini_version_pattern "${VECOSIM_ESMINI_VERSION}")
if(NOT esmini_release MATCHES "Version ${esmini_version_pattern}$")
    message(FATAL_ERROR "lib/esmini is not esmini ${VECOSIM_ESMINI_VERSION} (release notes: '${esmini_release}'). Update VECOSIM_ESMINI_VERSION and "
        "VECOSIM_ESMINI_COMMIT in bundled/esmini/CMakeLists.txt and the esmini entries of src/about/third_party_components.cpp together with the submodule.")
endif()
find_package(Git QUIET)
if(GIT_EXECUTABLE AND EXISTS ${esmini_source_dir}/.git)
    execute_process(COMMAND ${GIT_EXECUTABLE} -C ${esmini_source_dir} rev-parse HEAD RESULT_VARIABLE esmini_rev_result OUTPUT_VARIABLE esmini_commit
        ERROR_VARIABLE esmini_rev_error OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT esmini_rev_result EQUAL 0)
        message(FATAL_ERROR "Cannot read the commit of lib/esmini: ${esmini_rev_error}")
    endif()
    if(NOT esmini_commit STREQUAL VECOSIM_ESMINI_COMMIT)
        message(FATAL_ERROR "lib/esmini is at commit ${esmini_commit}, expected ${VECOSIM_ESMINI_COMMIT} (esmini ${VECOSIM_ESMINI_VERSION_LABEL}). Run "
            "'git submodule update --init --recursive lib/esmini', or update VECOSIM_ESMINI_VERSION and VECOSIM_ESMINI_COMMIT in bundled/esmini/CMakeLists.txt "
            "and the esmini entries of src/about/third_party_components.cpp together with the submodule.")
    endif()
endif()
message(STATUS "esmini: ${VECOSIM_ESMINI_VERSION_LABEL}")

# --- 1. esmini's OSI package -----------------------------------------------------------------------------------------

if(MSVC)
    set(osi_package_file osi-windows.tar.xz)
    set(osi_package_sha256 a17cf4a4be5d980c45e5977b62a4f65cd7596f4d829b5f20e43874d10fcc9c11)
    set(osi_package_platform v10)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(osi_package_file osi-linux.tar.xz)
    set(osi_package_sha256 664b5b545e7040e7855a9898241931e0b68b7dd2bb59bf0f2c74d69da6b4dc59)
    set(osi_package_platform linux)
else()
    message(FATAL_ERROR "The bundled esmini FMU is built on Linux and with MSVC on Windows only; configure with -DVECOSIM_BUILD_ESMINI=OFF.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The bundled esmini FMU needs a 64-bit build; configure with -DVECOSIM_BUILD_ESMINI=OFF.")
endif()
set(osi_package_url https://github.com/esmini/esmini-dependencies/releases/download/osi-${VECOSIM_ESMINI_OSI_RELEASE_TAG}/${osi_package_file})

set(VECOSIM_ESMINI_OSI_PACKAGE "" CACHE FILEPATH
    "Local copy of ${osi_package_file} of esmini-dependencies release osi-${VECOSIM_ESMINI_OSI_RELEASE_TAG} for offline builds (checked against its SHA-256); empty: download it")
if(VECOSIM_ESMINI_OSI_PACKAGE)
    set(osi_package ${VECOSIM_ESMINI_OSI_PACKAGE})
    if(NOT EXISTS ${osi_package})
        message(FATAL_ERROR "VECOSIM_ESMINI_OSI_PACKAGE does not exist: ${osi_package}")
    endif()
    file(SHA256 ${osi_package} actual_sha256)
    if(NOT actual_sha256 STREQUAL osi_package_sha256)
        message(FATAL_ERROR "VECOSIM_ESMINI_OSI_PACKAGE (${osi_package}) has the SHA-256 ${actual_sha256}, expected ${osi_package_sha256} (${osi_package_file} of "
            "release osi-${VECOSIM_ESMINI_OSI_RELEASE_TAG}).")
    endif()
else()
    # file(DOWNLOAD) skips the download when the file is there with the expected hash.
    set(osi_package ${PROJECT_BINARY_DIR}/_deps/esmini-osi/${osi_package_file})
    message(STATUS "esmini: OSI package ${osi_package_url}")
    file(DOWNLOAD ${osi_package_url} ${osi_package} EXPECTED_HASH SHA256=${osi_package_sha256} TLS_VERIFY ON INACTIVITY_TIMEOUT 60 STATUS download_status)
    list(GET download_status 0 download_code)
    if(NOT download_code EQUAL 0)
        list(GET download_status 1 download_message)
        file(REMOVE ${osi_package})
        message(FATAL_ERROR "Downloading esmini's OSI package failed (${download_message}): ${osi_package_url}. Download it by hand and set "
            "VECOSIM_ESMINI_OSI_PACKAGE to the file, or configure with -DVECOSIM_BUILD_ESMINI=OFF.")
    endif()
endif()

# Unpacked once for all build folders, under a lock (several build folders may be configured at the same time). The
# marker file names the package's hash, so a changed package is unpacked again.
set(osi_externals_dir ${esmini_source_dir}/externals/osi)
set(osi_package_dir ${osi_externals_dir}/${VECOSIM_ESMINI_OSI_RELEASE_TAG})
set(osi_package_marker ${osi_package_dir}/${osi_package_platform}/.vecosim-package-sha256)
file(MAKE_DIRECTORY ${osi_externals_dir})
file(LOCK ${osi_externals_dir}/.vecosim.lock GUARD FILE TIMEOUT 600 RESULT_VARIABLE lock_result)
if(NOT lock_result EQUAL 0)
    message(FATAL_ERROR "Cannot lock ${osi_externals_dir}/.vecosim.lock: ${lock_result}")
endif()
set(unpacked_sha256 "")
if(EXISTS ${osi_package_marker})
    file(READ ${osi_package_marker} unpacked_sha256)
    string(STRIP "${unpacked_sha256}" unpacked_sha256)
endif()
if(NOT unpacked_sha256 STREQUAL osi_package_sha256)
    message(STATUS "esmini: unpacking the OSI package into ${osi_package_dir}")
    file(REMOVE_RECURSE ${osi_package_dir}/${osi_package_platform})
    file(ARCHIVE_EXTRACT INPUT ${osi_package} DESTINATION ${osi_package_dir})
    if(NOT EXISTS ${osi_package_dir}/${osi_package_platform}/include/osi_sensorview.pb.h)
        message(FATAL_ERROR "esmini's OSI package has an unexpected layout: ${osi_package_dir}/${osi_package_platform}/include/osi_sensorview.pb.h is missing.")
    endif()
    file(WRITE ${osi_package_marker} "${osi_package_sha256}\n")
endif()
file(LOCK ${osi_externals_dir}/.vecosim.lock RELEASE)

# --- 2. esmini's libraries -------------------------------------------------------------------------------------------

set(esmini_binary_dir ${PROJECT_BINARY_DIR}/_deps/esmini-build)
# esmini's CMakeLists.txt runs 'git submodule update --init --recursive' in lib/esmini unless test/OSC-ALKS-scenarios/.git,
# test/OSC-NCAP-scenarios/.git and externals/fmt/.git exist. It checks these relative paths against the current folder.
# Its configure step therefore runs in its binary folder, where these guard files exist; the build tool re-runs CMake
# there as well when esmini's CMake files change. So esmini never runs git, never fetches its test scenarios and never
# changes the submodule. fmt itself is checked above.
foreach(guard IN ITEMS test/OSC-ALKS-scenarios test/OSC-NCAP-scenarios externals/fmt)
    file(MAKE_DIRECTORY ${esmini_binary_dir}/${guard})
    file(TOUCH ${esmini_binary_dir}/${guard}/.git)
endforeach()

set(esmini_generator_arguments -G "${CMAKE_GENERATOR}")
if(CMAKE_GENERATOR_PLATFORM)
    list(APPEND esmini_generator_arguments -A "${CMAKE_GENERATOR_PLATFORM}")
endif()
if(CMAKE_GENERATOR_TOOLSET)
    list(APPEND esmini_generator_arguments -T "${CMAKE_GENERATOR_TOOLSET}")
endif()
# The same build tool and compilers as Vecosim (Visual Studio generators choose the compiler themselves).
set(esmini_tool_arguments "")
if(CMAKE_MAKE_PROGRAM)
    list(APPEND esmini_tool_arguments "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}")
endif()
if(NOT CMAKE_GENERATOR MATCHES "^Visual Studio")
    list(APPEND esmini_tool_arguments "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}")
endif()

ExternalProject_Add(vecosim_esmini_libs
    SOURCE_DIR ${esmini_source_dir}
    BINARY_DIR ${esmini_binary_dir}
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -E chdir ${esmini_binary_dir}
        ${CMAKE_COMMAND} ${esmini_generator_arguments} -S <SOURCE_DIR> -B <BINARY_DIR> ${esmini_tool_arguments}
        -DCMAKE_BUILD_TYPE=Release
        -DDOWNLOAD_EXTERNALS=OFF
        -DUSE_OSI=ON
        -DOSI_VERSION=${VECOSIM_ESMINI_OSI_VERSION}
        -DDYN_PROTOBUF=OFF
        -DUSE_OSG=OFF
        -DUSE_SUMO=OFF
        -DUSE_IMPLOT=OFF
        -DUSE_PROJ=OFF
        -DUSE_GTEST=OFF
        -DBUILD_ODRPLOT=OFF
        -DBUILD_REPLAYER=OFF
        -DBUILD_EXAMPLES=OFF
        -DENABLE_INCLUDE_WHAT_YOU_USE=OFF
        -DENABLE_SANITIZERS=OFF
        -DENABLE_COVERAGE=OFF
        -DENABLE_CCACHE=OFF
        -DENABLE_WARNINGS_AS_ERRORS=OFF
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release --target esminiLib_static
    # Rebuilds after a submodule update; esmini's build itself is incremental.
    BUILD_ALWAYS ON
    INSTALL_COMMAND ""
)

# --- 3. The FMU ------------------------------------------------------------------------------------------------------

set(VECOSIM_ESMINI_FMU ${VECOSIM_BUNDLED_FMU_DIR}/esmini.fmu)
set(esmini_fmu_binary_dir ${PROJECT_BINARY_DIR}/_deps/esmini-fmu-build)
if(WIN32)
    set(esmini_fmu_binary binaries/win64/esmini.dll)
else()
    set(esmini_fmu_binary binaries/linux64/esmini.so)
endif()
# Multi-configuration generators put esmini's libraries into a Release subfolder.
get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi_config)
    set(esmini_library_subdir Release)
else()
    set(esmini_library_subdir "")
endif()

ExternalProject_Add(vecosim_esmini_fmu
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/fmu
    BINARY_DIR ${esmini_fmu_binary_dir}
    CMAKE_ARGS
        ${esmini_tool_arguments}
        -DCMAKE_BUILD_TYPE=Release
        -DESMINI_SOURCE_DIR=${esmini_source_dir}
        -DESMINI_BINARY_DIR=${esmini_binary_dir}
        -DESMINI_LIBRARY_SUBDIR=${esmini_library_subdir}
        -DESMINI_VERSION=${VECOSIM_ESMINI_VERSION_LABEL}
        -DESMINI_COMMIT=${VECOSIM_ESMINI_COMMIT}
        -DOSI_PACKAGE_DIR=${osi_package_dir}/${osi_package_platform}
        -DOSI_VERSION=${VECOSIM_ESMINI_OSI_VERSION}
        -DOSMP_VERSION=${VECOSIM_ESMINI_OSMP_VERSION}
        -DFMI2_HEADERS_DIR=${PROJECT_SOURCE_DIR}/lib/fmi/2.0
        -DLICENSE_DIR=${PROJECT_SOURCE_DIR}/licenses
        -DFMU_FILE=${VECOSIM_ESMINI_FMU}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release
    # Relinks and repacks when esmini's libraries, the wrapper, the template or a license text changed.
    BUILD_ALWAYS ON
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS ${VECOSIM_ESMINI_FMU} ${esmini_fmu_binary_dir}/fmu/${esmini_fmu_binary}
    DEPENDS vecosim_esmini_libs
)
# Part of every build (the library of the orchestration editor lists it).
add_custom_target(vecosim_bundled_esmini ALL DEPENDS vecosim_esmini_fmu)

# For the tests (tests/bundled).
set(VECOSIM_ESMINI_FMU ${VECOSIM_ESMINI_FMU} PARENT_SCOPE)
set(VECOSIM_ESMINI_FMU_BINARY ${esmini_fmu_binary_dir}/fmu/${esmini_fmu_binary} PARENT_SCOPE)
