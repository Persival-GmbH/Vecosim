# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the SSD library, with SSD fixtures in tests/data/ssp. The corpus test reads the SSD
# files of a local folder named by the environment variable VECOSIM_SSD_CORPUS and is skipped without it.
vecosim_add_gtest(vecosim_ssp_tests
    SOURCES
        model_directory_test.cpp
        ssd_corpus_test.cpp
        ssd_foreign_test.cpp
        ssd_paths_test.cpp
        ssd_reader_test.cpp
        ssd_system_test.cpp
        ssd_validation_test.cpp
        ssd_writer_test.cpp
    LIBRARIES vecosim_ssp vecosim_pugixml
)
target_include_directories(vecosim_ssp_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_ssp_tests PRIVATE VECOSIM_SSP_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data/ssp")
