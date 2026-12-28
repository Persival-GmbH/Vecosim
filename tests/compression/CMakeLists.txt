# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# The same tests for both builds of the MCAP decompression: the engine's, with zstd from lib/zstd, and the GUI's, with
# the zstd copy inside KTX-Software. Each test compresses with the zstd it is linked with.
vecosim_add_gtest(vecosim_mcap_decompression_tests
    SOURCES mcap_decompression_test.cpp
    LIBRARIES vecosim_mcap_decompression vecosim_zstd vecosim_lz4
)

vecosim_add_gtest(vecosim_gui_mcap_decompression_tests
    TEST_PREFIX "Gui."
    SOURCES mcap_decompression_test.cpp
    LIBRARIES vecosim_gui_mcap_decompression ktx_read vecosim_lz4
)
target_include_directories(vecosim_gui_mcap_decompression_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/lib/KTX-Software/external/basisu/zstd)
