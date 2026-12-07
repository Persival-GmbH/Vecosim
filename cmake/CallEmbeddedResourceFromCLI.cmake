# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Script interface to embed_resources() for use in a custom command:
#   cmake -DHEADER_PATH=<header> -DNAMESPACE=<namespace> -DRESOURCES=<file>|<file>|... -P CallEmbeddedResourceFromCLI.cmake
cmake_minimum_required(VERSION 3.22)  # script mode starts without policies; IN_LIST needs CMP0057
include(${CMAKE_CURRENT_LIST_DIR}/EmbeddedResource.cmake)

foreach(REQUIRED_ARGUMENT HEADER_PATH NAMESPACE RESOURCES)
    if(NOT DEFINED ${REQUIRED_ARGUMENT})
        message(FATAL_ERROR "CallEmbeddedResourceFromCLI.cmake: ${REQUIRED_ARGUMENT} is not set.")
    endif()
endforeach()

string(REPLACE "|" ";" RESOURCE_FILES "${RESOURCES}")
embed_resources(${HEADER_PATH} ${NAMESPACE} ${RESOURCE_FILES})
