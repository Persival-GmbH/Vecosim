# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The co-simulation engine without Qt: builds the nodes of a system (FMU nodes with OSMP, trace writers), loads
# and checks the system before running it, runs it with the scheduler and shuts it down cleanly, and
# reports crashes inside FMU calls in the log. The visualizer node forwards its streams through a sink that the
# caller provides. Used by vecosim-cli, for headless runs and as the GUI's engine process.
add_library(vecosim_engine STATIC
    crash_handler.cpp
    fmu_node.cpp
    run_directory.cpp
    system_runner.cpp
    trace_writer_node.cpp
    visualizer_node.cpp
)
target_link_libraries(vecosim_engine PUBLIC vecosim_core vecosim_cosim vecosim_fmi vecosim_ssp)
