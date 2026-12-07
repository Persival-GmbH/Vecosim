# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.22)

project(Vecosim VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(BUILD_TESTING "Build the unit and GUI tests" ON)
option(VECOSIM_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(VECOSIM_PACKAGE "Build for the installer packages: no source tree fallbacks, Qt paths of the package layout" OFF)
option(VECOSIM_COVERAGE "Build with gcov instrumentation for gcovr" OFF)
option(VECOSIM_BUILD_ESMINI "Build the bundled esmini OSMP FMU from source (lib/esmini); downloads esmini's OSI package once per build folder" ON)

# Qt version pinned for all platforms. tools/install_qt.sh and tools/install_qt.ps1 install exactly this
# version.
set(VECOSIM_QT_VERSION 6.12.0)

if(MSVC)
    # Sources are UTF-8 (/utf-8); __cplusplus reports the real standard (/Zc:__cplusplus); large generated and
    # header-only sources exceed the default object section limit (/bigobj). NOMINMAX keeps <windows.h>, wherever a
    # third-party header pulls it in, from defining min and max macros.
    add_compile_options(/utf-8 /bigobj $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>)
    add_compile_definitions(NOMINMAX)
endif()

# Lets an executable run with UTF-8 as its ANSI code page on Windows (packaging/windows/utf8.manifest), so that narrow
# strings are UTF-8 as on Linux, also in the FMUs it loads. For Vecosim's executables and every test executable, which
# then run as the product does. No effect elsewhere.
function(vecosim_use_utf8_code_page target)
    if(MSVC)
        target_sources(${target} PRIVATE ${PROJECT_SOURCE_DIR}/packaging/windows/utf8.manifest)
    endif()
endfunction()

if(VECOSIM_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

if(VECOSIM_COVERAGE)
    add_compile_options(--coverage -O0)
    add_link_options(--coverage)
endif()

# Qt: found via CMAKE_PREFIX_PATH, QT_DIR or the default locations of tools/install_qt.sh and tools/install_qt.ps1.
# Windows paths are converted to forward slashes: vcpkg's find_package wrapper re-parses the arguments, where a
# backslash starts an escape sequence.
file(TO_CMAKE_PATH "$ENV{QT_DIR}" VECOSIM_QT_DIR)
if(WIN32)
    file(TO_CMAKE_PATH "$ENV{USERPROFILE}" VECOSIM_USER_HOME)
    set(VECOSIM_QT_HINTS ${VECOSIM_USER_HOME}/Qt/${VECOSIM_QT_VERSION}/msvc2022_64 C:/Qt/${VECOSIM_QT_VERSION}/msvc2022_64)
else()
    set(VECOSIM_QT_HINTS $ENV{HOME}/Qt/${VECOSIM_QT_VERSION}/gcc_64 /opt/Qt/${VECOSIM_QT_VERSION}/gcc_64)
endif()
find_package(Qt6 ${VECOSIM_QT_VERSION} REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Test
    HINTS ${VECOSIM_QT_DIR} ${VECOSIM_QT_HINTS})
qt_standard_project_setup()

find_package(OpenGL REQUIRED)
# Linux: system packages. Windows: vcpkg (vcpkg.json, presets windows-debug and windows-release), static libraries with
# the dynamic C runtime like Qt (triplet x64-windows-static-md), so no protobuf DLL has to be shipped.
#
# On Linux, protobuf is linked statically by default: the engine loads OSMP FMUs that carry their own
# copies of OSI and protobuf, and a shared libprotobuf in the process's global scope could take the place of an FMU's
# copy. Together with dlopen(RTLD_LOCAL) and executables that export no symbols (no -rdynamic / ENABLE_EXPORTS), every
# FMU keeps its own protobuf. Ubuntu's libprotobuf-dev ships the static library. Without one, the shared library is used
# with a warning; set Protobuf_USE_STATIC_LIBS explicitly to choose.
if(NOT WIN32 AND NOT DEFINED Protobuf_USE_STATIC_LIBS)
    set(Protobuf_USE_STATIC_LIBS ON)
    set(VECOSIM_PROTOBUF_STATIC_BY_DEFAULT ON)
endif()
if(VECOSIM_PROTOBUF_STATIC_BY_DEFAULT)
    find_package(Protobuf QUIET)
    if(NOT Protobuf_FOUND)
        message(WARNING "No static protobuf library found; the shared one is used. OSMP FMUs with their own protobuf may then fail.")
        set(Protobuf_USE_STATIC_LIBS OFF)
        foreach(variable IN ITEMS Protobuf_LIBRARY_RELEASE Protobuf_LIBRARY_DEBUG Protobuf_LITE_LIBRARY_RELEASE Protobuf_LITE_LIBRARY_DEBUG Protobuf_PROTOC_LIBRARY_RELEASE
                                  Protobuf_PROTOC_LIBRARY_DEBUG)
            unset(${variable} CACHE)
        endforeach()
        find_package(Protobuf REQUIRED)
    endif()
else()
    find_package(Protobuf REQUIRED)
endif()

# Third-party libraries as git submodules
set(LINK_WITH_SHARED_OSI OFF CACHE BOOL "Link with the shared OSI library instead of the static one" FORCE)
add_subdirectory(lib/osi-cpp EXCLUDE_FROM_ALL)
add_subdirectory(lib/glm EXCLUDE_FROM_ALL)
add_subdirectory(lib/glad)

# KTX-Software v4.4.2 (lib/KTX-Software, Apache-2.0): reads the KTX2 sky cube maps. Built as a static
# library with a reduced feature set: OpenGL upload on; tests, tools, documentation, load test apps and Vulkan upload
# off. The ASTC encoder inside KTX-Software uses Clang-only warning flags and a non-standard AVX2 intrinsic that break
# older GCC versions; it is not needed for reading, so all its SIMD backends are disabled.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build KTX as static library" FORCE)
set(KTX_FEATURE_TESTS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_TOOLS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_DOC OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_VK_UPLOAD OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_GL_UPLOAD ON CACHE BOOL "" FORCE)
set(KTX_FEATURE_KTX1 ON CACHE BOOL "" FORCE)
set(KTX_FEATURE_KTX2 ON CACHE BOOL "" FORCE)
set(KTX_FEATURE_LOADTEST_APPS OFF CACHE STRING "" FORCE)
set(ASTCENC_ISA_AVX2 OFF CACHE BOOL "" FORCE)
set(ASTCENC_ISA_SSE41 OFF CACHE BOOL "" FORCE)
set(ASTCENC_ISA_SSE2 OFF CACHE BOOL "" FORCE)
set(ASTCENC_ISA_NEON OFF CACHE BOOL "" FORCE)
set(ASTCENC_ISA_NONE ON CACHE BOOL "" FORCE)
set(BASISU_SUPPORT_OPENCL OFF CACHE BOOL "" FORCE)
# Must stay OFF: the ETC decoder (external/etcdec) is under an Ericsson license that is not open source, so it must
# never be compiled into Vecosim or shipped with it. The sky cube maps do not need it. It is only
# present as a file of the KTX-Software submodule, which is never built with this option off.
set(KTX_FEATURE_ETC_UNPACK OFF CACHE BOOL "" FORCE)
add_subdirectory(lib/KTX-Software EXCLUDE_FROM_ALL)

# FMUs shipped with Vecosim are staged here in the build tree (platform/bundled_fmus.h).
set(VECOSIM_BUNDLED_FMU_DIR ${PROJECT_BINARY_DIR}/fmus)
file(MAKE_DIRECTORY ${VECOSIM_BUNDLED_FMU_DIR})
if(VECOSIM_BUILD_ESMINI)
    add_subdirectory(bundled/esmini)
else()
    message(STATUS "VECOSIM_BUILD_ESMINI is OFF: the bundled esmini FMU and its tests are skipped.")
endif()
add_subdirectory(bundled/lidar_32layer)
include(cmake/VecosimExamples.cmake)

add_subdirectory(src)
include(cmake/VecosimInstall.cmake)
include(cmake/VecosimPackaging.cmake)

if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
