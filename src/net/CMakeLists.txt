# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Network input: receives OSI messages over TCP via ZeroMQ, and the sockets of the engine link. No Qt.
#
# Third-party libraries (git submodules under lib/):
# - libzmq v4.3.5 (MPL-2.0): ZeroMQ messaging library. Built as a static library, so packages do not depend on the
#   system's ZeroMQ version, with the standard socket types only: no draft API, no CURVE security (libsodium),
#   no WebSocket transport, no tests, tools or documentation.
# - cppzmq v4.11.0 (MIT): header-only C++ binding for libzmq.

set(VECOSIM_LIB_DIR ${PROJECT_SOURCE_DIR}/lib)

if(NOT TARGET libzmq-static)
    # libzmq 4.3.5 declares a minimum CMake version that CMake 4 no longer accepts without this.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    set(BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(BUILD_STATIC ON CACHE BOOL "" FORCE)
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ZMQ_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    # libzmq enables its draft API by default when the top-level source folder is a git checkout.
    set(ENABLE_DRAFTS OFF CACHE BOOL "" FORCE)
    set(ENABLE_WS OFF CACHE BOOL "" FORCE)
    set(ENABLE_CURVE OFF CACHE BOOL "" FORCE)
    set(WITH_LIBSODIUM OFF CACHE BOOL "" FORCE)
    set(WITH_TLS OFF CACHE BOOL "" FORCE)
    set(WITH_NSS OFF CACHE BOOL "" FORCE)
    # Builtin strlcpy instead of a dynamic dependency on the system's libbsd.
    set(WITH_LIBBSD OFF CACHE BOOL "" FORCE)
    set(WITH_DOC OFF CACHE BOOL "" FORCE)
    set(WITH_DOCS OFF CACHE BOOL "" FORCE)
    set(WITH_PERF_TOOL OFF CACHE BOOL "" FORCE)
    set(ENABLE_CPACK OFF CACHE BOOL "" FORCE)
    if(WIN32)
        # Without the IPC transport (Vecosim uses TCP only): with it, libzmq's internal signaler uses AF_UNIX socket
        # pairs on Windows, which fail on current Windows 11 builds ("Bad file descriptor" in epoll.cpp, i.e. wepoll),
        # so no ZeroMQ socket works. Without it, the signaler uses a loopback TCP pair. Set before libzmq's own check.
        set(ZMQ_HAVE_IPC OFF CACHE INTERNAL "" FORCE)
    endif()
    add_subdirectory(${VECOSIM_LIB_DIR}/libzmq ${CMAKE_BINARY_DIR}/lib/libzmq EXCLUDE_FROM_ALL)
    # Third-party headers as system headers, so that compiler warnings and clang-tidy stay on our own code. libzmq-static
    # also defines ZMQ_STATIC publicly, which Windows needs to link the static library.
    get_target_property(VECOSIM_ZMQ_INCLUDES libzmq-static INTERFACE_INCLUDE_DIRECTORIES)
    set_target_properties(libzmq-static PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${VECOSIM_ZMQ_INCLUDES}")
endif()

# cppzmq on top of the static libzmq; its own CMake project would look for an installed libzmq.
add_library(vecosim_cppzmq INTERFACE)
target_include_directories(vecosim_cppzmq SYSTEM INTERFACE ${VECOSIM_LIB_DIR}/cppzmq)
target_link_libraries(vecosim_cppzmq INTERFACE libzmq-static)

add_library(vecosim_net STATIC
    osi_decoding.cpp
    osi_stream_receiver.cpp
    tcp_connection_settings.cpp
    zmq_message_socket.cpp
)
target_link_libraries(vecosim_net PUBLIC vecosim_core PRIVATE vecosim_cppzmq)
