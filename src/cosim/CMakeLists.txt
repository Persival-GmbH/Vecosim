# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Co-simulation scheduler without Qt and without FMI: exact rational times, the execution plan, the master
# loop with hold-last-value and event-driven built-ins, end conditions and pacing. It drives nodes only
# through the Node interface, so it is tested with fake nodes; the engine plugs in FMU and trace writer nodes.
# The parallel execution mode steps nodes on worker threads.
find_package(Threads REQUIRED)
add_library(vecosim_cosim STATIC
    clock.cpp
    execution_plan.cpp
    osi_buffer.cpp
    pacer.cpp
    rational.cpp
    run_control.cpp
    simulation.cpp
    system_model.cpp
    worker_thread.cpp
)
target_link_libraries(vecosim_cosim PUBLIC vecosim_core Threads::Threads)
