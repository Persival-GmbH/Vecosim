# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Decompression of the chunks of MCAP trace files (zstd and lz4), without Qt, in two libraries with the same code:
# - vecosim_mcap_decompression for the engine (the trace player) and the tests, with zstd from lib/zstd;
# - vecosim_gui_mcap_decompression for the GUI (opening .mcap traces in the Visualization tab), with the copy of zstd
#   that KTX-Software already compiles into the GUI. Two copies of zstd in one executable would clash, since they
#   define the same symbols; the engine does not link KTX-Software.
#
# Third-party libraries (git submodules under lib/):
# - zstd v1.5.7 (BSD-3-Clause, dual-licensed with GPL-2.0, used under BSD): Zstandard compression; engine and tests.
# - lz4 v1.10.0 (BSD-2-Clause for its library): LZ4 frame compression; engine, GUI and tests.
# Their C sources are compiled into static libraries here instead of using their own CMake projects. The tests also use
# their compression to write MCAP fixtures.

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

add_library(vecosim_mcap_decompression STATIC mcap_decompression.cpp)
target_include_directories(vecosim_mcap_decompression PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(vecosim_mcap_decompression PUBLIC vecosim_core PRIVATE vecosim_zstd vecosim_lz4)

add_library(vecosim_gui_mcap_decompression STATIC mcap_decompression.cpp)
target_include_directories(vecosim_gui_mcap_decompression PUBLIC ${PROJECT_SOURCE_DIR}/src)
# zstd.h of the zstd copy inside KTX-Software (v1.5.5); its code comes with ktx_read, which the renderer links.
target_include_directories(vecosim_gui_mcap_decompression SYSTEM PRIVATE ${VECOSIM_LIB_DIR}/KTX-Software/external/basisu/zstd)
target_link_libraries(vecosim_gui_mcap_decompression PUBLIC vecosim_core PRIVATE ktx_read vecosim_lz4)
