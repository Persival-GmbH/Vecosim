# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Checks that a shared library exports only fmi2* functions, and all FMI 2.0 Co-Simulation functions an importer needs.
# Usage: cmake -DNM=<nm> -DLIBRARY=<library.so> -P check_exports.cmake

cmake_minimum_required(VERSION 3.22)

foreach(variable IN ITEMS NM LIBRARY)
    if(NOT ${variable})
        message(FATAL_ERROR "${variable} is not set")
    endif()
endforeach()
if(NOT EXISTS ${LIBRARY})
    message(FATAL_ERROR "The library does not exist: ${LIBRARY}")
endif()

execute_process(COMMAND ${NM} -D --defined-only ${LIBRARY} OUTPUT_VARIABLE symbols RESULT_VARIABLE result ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "nm failed (${result}): ${errors}")
endif()

string(REGEX REPLACE "\n$" "" symbols "${symbols}")
string(REPLACE "\n" ";" lines "${symbols}")
set(exported "")
set(unexpected "")
foreach(line IN LISTS lines)
    # "<address> <type> <name>"
    string(REGEX MATCH "[^ ]+$" name "${line}")
    list(APPEND exported ${name})
    if(NOT name MATCHES "^fmi2[A-Za-z]+$")
        list(APPEND unexpected ${name})
    endif()
endforeach()
if(unexpected)
    list(LENGTH unexpected count)
    list(SUBLIST unexpected 0 20 first)
    message(FATAL_ERROR "${LIBRARY} exports ${count} symbols that are not fmi2* functions, e.g.: ${first}")
endif()

foreach(required IN ITEMS fmi2GetTypesPlatform fmi2GetVersion fmi2Instantiate fmi2FreeInstance fmi2SetupExperiment fmi2EnterInitializationMode
                         fmi2ExitInitializationMode fmi2Terminate fmi2Reset fmi2GetReal fmi2GetInteger fmi2GetBoolean fmi2GetString fmi2SetReal fmi2SetInteger
                         fmi2SetBoolean fmi2SetString fmi2DoStep fmi2CancelStep fmi2GetStatus fmi2GetBooleanStatus fmi2SetDebugLogging)
    if(NOT required IN_LIST exported)
        message(FATAL_ERROR "${LIBRARY} does not export ${required}")
    endif()
endforeach()
list(LENGTH exported count)
message(STATUS "${LIBRARY} exports ${count} symbols, all fmi2* functions")
