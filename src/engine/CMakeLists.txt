# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The co-simulation engine without Qt: builds the nodes of a system (FMU nodes with OSMP, trace writers), loads
# and checks the system before running it, runs it with the scheduler and shuts it down cleanly, and
# reports crashes inside FMU calls in the log. The visualizer node forwards its streams through a sink that the
# caller provides. The trace player node plays OSI trace files (.osi and .mcap). Used by vecosim-cli, for headless runs
# and as the GUI's engine process.
#
# Third-party libraries (git submodules under lib/), for the compressed chunks of MCAP trace files:
# - zstd v1.5.7 (BSD-3-Clause, dual-licensed with GPL-2.0, used under BSD): Zstandard compression.
# - lz4 v1.10.0 (BSD-2-Clause for its library): LZ4 frame compression.
# Their C sources are compiled into static libraries here instead of using their own CMake projects. They are linked
# into the engine only, never into the GUI: KTX-Software compiles its own copy of zstd into the GUI, and two copies of
# the same symbols in one executable would clash. The tests also use their compression to write MCAP fixtures.

set(VECOSIM_LIB_DIR ${PROJECT_SOURCE_DIR}/lib)

if(NOT TARGET vecosim_zstd)
    file(GLOB VECOSIM_ZSTD_SOURCES CONFIGURE_DEPENDS
        ${VECOSIM_LIB_DIR}/zstd/lib/common/*.c
        ${VECOSIM_LIB_DIR}/zstd/lib/compress/*.c
        ${VECOSIM_LIB_DIR}/zstd/lib/decompress/*.c
    )
    add_library(vecosim_zstd STATIC ${VECOSIM_ZSTD_SOURCES})
    # Third-party headers as system headers, so that compiler warnings and clang-tidy stay on our own code.
    target_include_directories(vecosim_zstd SYSTEM PUBLIC ${VECOSIM_LIB_DIR}/zstd/lib)
    # Without the hand-written x86-64 assembly of the Huffman decoder, which would need an assembler setup for every
    # compiler; without legacy formats. Single-threaded, the default without ZSTD_MULTITHREAD.
    target_compile_definitions(vecosim_zstd PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0)
    set_target_properties(vecosim_zstd PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

if(NOT TARGET vecosim_lz4)
    add_library(vecosim_lz4 STATIC
        ${VECOSIM_LIB_DIR}/lz4/lib/lz4.c
        ${VECOSIM_LIB_DIR}/lz4/lib/lz4frame.c
        ${VECOSIM_LIB_DIR}/lz4/lib/lz4hc.c
        ${VECOSIM_LIB_DIR}/lz4/lib/xxhash.c
    )
    target_include_directories(vecosim_lz4 SYSTEM PUBLIC ${VECOSIM_LIB_DIR}/lz4/lib)
    # lz4 and zstd both contain xxHash; lz4's copy gets its own prefix so that the symbols do not clash.
    target_compile_definitions(vecosim_lz4 PUBLIC XXH_NAMESPACE=LZ4_)
    set_target_properties(vecosim_lz4 PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

add_library(vecosim_engine STATIC
    crash_handler.cpp
    fmu_node.cpp
    run_directory.cpp
    mcap_decompression.cpp
    system_runner.cpp
    trace_player_node.cpp
    trace_source.cpp
    trace_writer_node.cpp
    visualizer_node.cpp
)
target_link_libraries(vecosim_engine PUBLIC vecosim_core vecosim_cosim vecosim_fmi vecosim_ssp PRIVATE vecosim_zstd vecosim_lz4)
