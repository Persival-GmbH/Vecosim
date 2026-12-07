# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The bundled lidar sensor model: Persival's free, closed-source lidar_32layer.fmu, stored unchanged
# in this folder (Git LFS) with its license (README.md). It is copied, never rebuilt or rewritten, into
# <build>/fmus next to the other bundled FMUs, the license as lidar_32layer_LICENSE.md next to it.

set(lidar_fmu_source ${CMAKE_CURRENT_SOURCE_DIR}/lidar_32layer.fmu)
set(lidar_license_source ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.md)
set(VECOSIM_LIDAR_FMU ${VECOSIM_BUNDLED_FMU_DIR}/lidar_32layer.fmu)
set(VECOSIM_LIDAR_LICENSE ${VECOSIM_BUNDLED_FMU_DIR}/lidar_32layer_LICENSE.md)

# The model has binaries for 64-bit Linux and Windows (linux64, win64): elsewhere the library would list an FMU that
# cannot run.
if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32) OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(STATUS "The bundled lidar model has no binary for ${CMAKE_SYSTEM_NAME}; it and its tests are skipped.")
    set(VECOSIM_LIDAR_FMU "" PARENT_SCOPE)
    return()
endif()
# Without Git LFS, the checkout holds a small pointer file instead of the FMU (a ZIP archive starts with "PK"); it is
# not staged, so that the library never lists a broken FMU.
if(EXISTS ${lidar_fmu_source})
    file(READ ${lidar_fmu_source} lidar_fmu_head LIMIT 2 HEX)
endif()
if(NOT lidar_fmu_head STREQUAL "504b")
    message(WARNING "bundled/lidar_32layer/lidar_32layer.fmu is missing or a Git LFS pointer; run 'git lfs pull'. The "
        "bundled lidar model and its tests are skipped.")
    set(VECOSIM_LIDAR_FMU "" PARENT_SCOPE)
    return()
endif()

add_custom_command(OUTPUT ${VECOSIM_LIDAR_FMU} ${VECOSIM_LIDAR_LICENSE}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${lidar_fmu_source} ${VECOSIM_LIDAR_FMU}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${lidar_license_source} ${VECOSIM_LIDAR_LICENSE}
    DEPENDS ${lidar_fmu_source} ${lidar_license_source}
    COMMENT "Staging the bundled lidar model"
    VERBATIM)
add_custom_target(vecosim_bundled_lidar ALL DEPENDS ${VECOSIM_LIDAR_FMU} ${VECOSIM_LIDAR_LICENSE})

# For the tests (tests/bundled).
set(VECOSIM_LIDAR_FMU ${VECOSIM_LIDAR_FMU} PARENT_SCOPE)
