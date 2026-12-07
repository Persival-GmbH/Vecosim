# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The orchestration editor's model without Qt: the interfaces of FMU files, read on a worker thread without
# unpacking them, the synthesized interfaces of the built-in nodes, and what the system view shows:
# node positions from the SSD or an automatic layout, port rows, parameter rows and problems,
# and the editing model: edits as pure functions, the undo history, connection and system checks and the facade
# SystemEditor.
# It reads FMUs but never loads their code, so it links vecosim_fmu_description and never vecosim_fmi.
find_package(Threads REQUIRED)
add_library(vecosim_editor STATIC
    built_in_interfaces.cpp
    example_copy.cpp
    edit_history.cpp
    fmu_interface_cache.cpp
    parameter_table.cpp
    property_values.cpp
    system_checks.cpp
    system_editor.cpp
    system_edits.cpp
    system_layout.cpp
    system_problems.cpp
    system_view.cpp
)
target_link_libraries(vecosim_editor PUBLIC vecosim_core vecosim_cosim vecosim_ssp vecosim_fmu_description Threads::Threads)
