# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Whether this build is the release of PROJECT_VERSION, written into version.h as kReleaseBuild. The Help menu links to
# the online documentation of the running version (src/about/online_help.h): a release to that of its minor version
# X.Y, any other build to the unreleased "dev" documentation. A build from main after a release still carries that
# release's version, but may already have features only "dev" describes.
#
# AUTO decides at configure time (configure again after checking out another commit):
# - a Git checkout (the source folder has its own .git, a folder or, in a worktree, a file) is a release only if Git
#   confirms that HEAD is the tag v<PROJECT_VERSION>; if Git is missing or fails, it is a development build;
# - a source folder without .git is a release: release archives are made of a tag. An archive of another commit, e.g.
#   GitHub's "Download ZIP" of main, cannot be told apart; configure it with -DVECOSIM_RELEASE_BUILD=OFF.
# ON or OFF overrides it; the package workflow sets ON for version tags.

# Sets <result_var> to ON if the source folder is a release of <version> (see above), otherwise to OFF.
function(vecosim_detect_release_build source_dir version result_var)
    if(NOT EXISTS "${source_dir}/.git")
        set(${result_var} ON PARENT_SCOPE)
        return()
    endif()
    set(${result_var} OFF PARENT_SCOPE)
    find_package(Git QUIET)
    if(NOT GIT_FOUND)
        message(WARNING "Git was not found, so this checkout counts as a development build (VECOSIM_RELEASE_BUILD)")
        return()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" tag --points-at HEAD --list "v${version}"
                    WORKING_DIRECTORY "${source_dir}"
                    RESULT_VARIABLE git_result
                    OUTPUT_VARIABLE release_tag
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET)
    if(git_result EQUAL 0 AND release_tag STREQUAL "v${version}")
        set(${result_var} ON PARENT_SCOPE)
    endif()
endfunction()

# The script test tests/cmake/release_build_test.cmake includes this file for the function only.
if(CMAKE_SCRIPT_MODE_FILE)
    return()
endif()

set(VECOSIM_RELEASE_BUILD AUTO CACHE STRING "Whether this is the release build of the project version, for the documentation links: AUTO (from the Git tag), ON or OFF")
set_property(CACHE VECOSIM_RELEASE_BUILD PROPERTY STRINGS AUTO ON OFF)

string(TOUPPER "${VECOSIM_RELEASE_BUILD}" vecosim_release_build_setting)
if(vecosim_release_build_setting STREQUAL "AUTO")
    vecosim_detect_release_build("${PROJECT_SOURCE_DIR}" "${PROJECT_VERSION}" vecosim_release_build)
elseif(vecosim_release_build_setting MATCHES "^(ON|YES|TRUE|1)$")
    set(vecosim_release_build ON)
elseif(vecosim_release_build_setting MATCHES "^(OFF|NO|FALSE|0)$")
    set(vecosim_release_build OFF)
else()
    message(FATAL_ERROR "VECOSIM_RELEASE_BUILD is '${VECOSIM_RELEASE_BUILD}'; use AUTO, ON or OFF")
endif()

if(vecosim_release_build)
    set(VECOSIM_RELEASE_BUILD_VALUE true)
    message(STATUS "Vecosim ${PROJECT_VERSION} is a release build: the Help menu links to its documentation")
else()
    set(VECOSIM_RELEASE_BUILD_VALUE false)
    message(STATUS "Vecosim ${PROJECT_VERSION} is a development build: the Help menu links to the dev documentation")
endif()
