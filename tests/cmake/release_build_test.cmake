# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Tests vecosim_detect_release_build() of cmake/VecosimReleaseBuild.cmake on scratch Git repositories:
#   cmake -DSOURCE_DIR=<source tree> -DWORK_DIR=<empty scratch folder> -P release_build_test.cmake
include("${SOURCE_DIR}/cmake/VecosimReleaseBuild.cmake")
find_package(Git REQUIRED)

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/archive" "${WORK_DIR}/repository")

function(run_git)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -c user.name=test -c user.email=test@example.invalid -c commit.gpgsign=false -c tag.gpgsign=false ${ARGN}
                    WORKING_DIRECTORY "${WORK_DIR}/repository" RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE error)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "git ${ARGN} failed: ${error}")
    endif()
endfunction()

function(expect source_dir version expected description)
    vecosim_detect_release_build("${source_dir}" "${version}" actual)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "${description}: expected ${expected}, got ${actual}")
    endif()
endfunction()

# A source folder without .git, e.g. a release archive.
expect("${WORK_DIR}/archive" 1.2.3 ON "A source archive")

run_git(init --quiet)
run_git(commit --quiet --allow-empty -m first)
expect("${WORK_DIR}/repository" 1.2.3 OFF "A checkout without the tag")
run_git(tag --annotate v1.2.3 -m release)
expect("${WORK_DIR}/repository" 1.2.3 ON "The checkout of the annotated tag")
expect("${WORK_DIR}/repository" 1.2.4 OFF "The checkout of the tag of another version")
run_git(commit --quiet --allow-empty -m second)
expect("${WORK_DIR}/repository" 1.2.3 OFF "A commit after the tag")
run_git(tag v1.2.4)
expect("${WORK_DIR}/repository" 1.2.4 ON "The checkout of a lightweight tag, as a shallow CI checkout has")

# A .git that Git cannot read is a checkout all the same, so a development build.
file(MAKE_DIRECTORY "${WORK_DIR}/broken")
file(WRITE "${WORK_DIR}/broken/.git" "gitdir: ${WORK_DIR}/missing\n")
expect("${WORK_DIR}/broken" 1.2.3 OFF "A checkout Git cannot read")

file(REMOVE_RECURSE "${WORK_DIR}")
