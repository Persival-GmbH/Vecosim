# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the engine link: protocol codec, session token, the GUI's run state machine and the GUI's end of
# the control and data channels on real ZeroMQ sockets, and the GUI's crash report of the engine.
vecosim_add_gtest(vecosim_link_tests
    SOURCES
        crash_report_test.cpp
        engine_link_client_test.cpp
        engine_link_test.cpp
        engine_stream_receiver_test.cpp
        gui_control_channel_test.cpp
        live_controls_state_test.cpp
        run_state_machine_test.cpp
        session_token_test.cpp
    LIBRARIES vecosim_link
)
target_include_directories(vecosim_link_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
