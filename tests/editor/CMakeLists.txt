# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the editor library, with Vecosim's test FMUs (tests/fmus). The test executable links
# vecosim_editor without vecosim_fmi, as the GUI will.
vecosim_add_gtest(vecosim_editor_tests
    SOURCES
        built_in_interfaces_test.cpp
        example_copy_test.cpp
        edit_history_test.cpp
        fmu_interface_cache_test.cpp
        parameter_table_test.cpp
        property_values_test.cpp
        system_checks_test.cpp
        system_editor_test.cpp
        system_edits_test.cpp
        system_layout_test.cpp
        system_problems_test.cpp
        system_view_test.cpp
        trace_player_editing_test.cpp
    LIBRARIES vecosim_editor
)
target_include_directories(vecosim_editor_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_editor_tests PRIVATE VECOSIM_TEST_FMU_DIR="${VECOSIM_TEST_FMU_DIR}" VECOSIM_SSP_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data/ssp")
add_dependencies(vecosim_editor_tests vecosim_test_fmus)

# the editor reads FMUs but never loads them; checked over all its direct and indirect link dependencies.
function(vecosim_collect_link_targets target result)
    set(found ${${result}})
    get_target_property(libraries ${target} LINK_LIBRARIES)
    if(NOT libraries)
        set(libraries "")
    endif()
    get_target_property(interface_libraries ${target} INTERFACE_LINK_LIBRARIES)
    if(interface_libraries)
        list(APPEND libraries ${interface_libraries})
    endif()
    foreach(library IN LISTS libraries)
        string(REGEX REPLACE "^\\$<LINK_ONLY:(.*)>$" "\\1" library "${library}")
        if(TARGET ${library} AND NOT library IN_LIST found)
            list(APPEND found ${library})
            vecosim_collect_link_targets(${library} found)
        endif()
    endforeach()
    set(${result} ${found} PARENT_SCOPE)
endfunction()
# The GUI, which links the editor, is checked the same way: every FMU runs in the engine process.
foreach(checked IN ITEMS vecosim_editor vecosim_gui)
    set(VECOSIM_CHECKED_DEPENDENCIES "")
    vecosim_collect_link_targets(${checked} VECOSIM_CHECKED_DEPENDENCIES)
    foreach(forbidden IN ITEMS vecosim_fmi vecosim_engine)
        if(forbidden IN_LIST VECOSIM_CHECKED_DEPENDENCIES)
            message(FATAL_ERROR "${checked} must not depend on ${forbidden}.")
        endif()
    endforeach()
    if(NOT vecosim_fmu_description IN_LIST VECOSIM_CHECKED_DEPENDENCIES)
        message(FATAL_ERROR "The dependency check of ${checked} found no dependencies.")
    endif()
endforeach()
