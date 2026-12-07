# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# vecosim-cli, the headless runner and the GUI's engine process (`serve`),
# without Qt. The library holds everything but main(), so the tests can run it in-process: the command
# line parser, the console sink, the Ctrl+C handler, the headless run and the engine server with its link to the GUI.
add_library(vecosim_cli STATIC
    cli_app.cpp
    command_line.cpp
    console_sink.cpp
    data_channel_sink.cpp
    engine_server.cpp
    interrupt.cpp
    link_outbox.cpp
    parent_process.cpp
    run_common.cpp
    status_forwarder.cpp
)
target_link_libraries(vecosim_cli PUBLIC vecosim_engine vecosim_link vecosim_net)

add_executable(vecosim-cli main.cpp)
target_link_libraries(vecosim-cli PRIVATE vecosim_cli)
# The FMUs run in this process: their narrow strings and file names are UTF-8 on Windows too.
vecosim_use_utf8_code_page(vecosim-cli)
if(WIN32)
    # CommandLineToArgvW: the arguments in UTF-16.
    target_link_libraries(vecosim-cli PRIVATE shell32)
endif()
# No ENABLE_EXPORTS (-rdynamic): the executable exports no symbols, so the OSI and protobuf copies inside FMUs never bind
# to the engine's.
