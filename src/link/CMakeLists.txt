# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The link between the GUI and the engine process, without Qt, used by both processes: the
# protocol (engine_link.proto, generated with protoc at build time), its codec, the session token, the GUI's run state
# machine and the enabled live controls per state, the GUI's end of the control channel and of the data channel on
# threads of their own, and the GUI's crash report of the engine.
set(VECOSIM_LINK_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(VECOSIM_LINK_PROTO ${CMAKE_CURRENT_SOURCE_DIR}/engine_link.proto)
add_custom_command(
    OUTPUT ${VECOSIM_LINK_GENERATED_DIR}/link/engine_link.pb.h ${VECOSIM_LINK_GENERATED_DIR}/link/engine_link.pb.cc
    COMMAND ${CMAKE_COMMAND} -E make_directory ${VECOSIM_LINK_GENERATED_DIR}
    # Proto path src/, so the file is registered as "link/engine_link.proto", unique in protobuf's descriptor pool.
    COMMAND protobuf::protoc --cpp_out=${VECOSIM_LINK_GENERATED_DIR} --proto_path=${PROJECT_SOURCE_DIR}/src ${VECOSIM_LINK_PROTO}
    DEPENDS ${VECOSIM_LINK_PROTO} protobuf::protoc
    COMMENT "Generating the engine link protocol from engine_link.proto"
    VERBATIM
)

add_library(vecosim_link STATIC
    crash_report.cpp
    engine_link.cpp
    engine_link_client.cpp
    engine_stream_receiver.cpp
    gui_control_channel.cpp
    live_controls_state.cpp
    run_state_machine.cpp
    session_token.cpp
    ${VECOSIM_LINK_GENERATED_DIR}/link/engine_link.pb.cc
)
# The generated code is included as "link/engine_link.pb.h"; it is not ours, so it is neither formatted nor analyzed
# (tools/check_style.sh only checks src/ and tests/).
target_include_directories(vecosim_link PUBLIC ${VECOSIM_LINK_GENERATED_DIR})
target_link_libraries(vecosim_link PUBLIC vecosim_cosim vecosim_net vecosim_core protobuf::libprotobuf)
