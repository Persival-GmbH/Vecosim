# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Unit tests of the 3D asset library
vecosim_add_gtest(vecosim_assets_tests
    SOURCES
        accessor_reader_test.cpp
        asset_loader_test.cpp
        file_stamp_test.cpp
        gltf_bounds_test.cpp
        gltf_file_loader_test.cpp
        model_reference_test.cpp
        object_geometry_choice_test.cpp
        open_material_file_loader_test.cpp
        open_material_problems_test.cpp
        open_material_registry_test.cpp
        polygon_extractor_test.cpp
        polygon_gltf_generator_test.cpp
        skin_rig_test.cpp
        wheel_nodes_test.cpp
    LIBRARIES vecosim_assets
)
target_include_directories(vecosim_assets_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
target_compile_definitions(vecosim_assets_tests PRIVATE VECOSIM_ASSETS_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data/assets")
