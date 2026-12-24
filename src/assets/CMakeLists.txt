# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# 3D assets: OpenMATERIAL 3D files, glTF loading, base polygon extrusion and the asynchronous model loader.
# No Qt and no OpenGL, so the render side only uploads ready models.
#
# Third-party libraries (git submodules under lib/):
# - tinygltf v3.0.0 (MIT): glTF 2.0 loader (.gltf/.glb) including stb_image (public domain / MIT) for image decoding.
#   Header only; the implementation is compiled in tiny_gltf_implementation.cpp.
# - nlohmann/json v3.12.0 (MIT): JSON parser for OpenMATERIAL 3D files; tinygltf uses the same copy.
# - pboettch/json-schema-validator 2.4.0 (MIT): validates OpenMATERIAL 3D files against the official schemas.
# - mapbox/earcut.hpp commit f36ced7 (v2.2.4 plus later fixes, ISC): polygon triangulation for extruded base polygons.
#   Header only.

set(VECOSIM_LIB_DIR ${PROJECT_SOURCE_DIR}/lib)

if(NOT TARGET nlohmann_json)
    add_subdirectory(${VECOSIM_LIB_DIR}/json ${CMAKE_BINARY_DIR}/lib/json EXCLUDE_FROM_ALL)
endif()
if(NOT TARGET nlohmann_json_schema_validator)
    set(JSON_VALIDATOR_INSTALL OFF CACHE BOOL "" FORCE)
    set(JSON_VALIDATOR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(JSON_VALIDATOR_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(JSON_VALIDATOR_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    add_subdirectory(${VECOSIM_LIB_DIR}/json-schema-validator ${CMAKE_BINARY_DIR}/lib/json-schema-validator EXCLUDE_FROM_ALL)
endif()
# Treat third-party headers as system headers, so that compiler warnings and clang-tidy stay on our own code.
foreach(third_party_target nlohmann_json nlohmann_json_schema_validator)
    get_target_property(third_party_includes ${third_party_target} INTERFACE_INCLUDE_DIRECTORIES)
    set_target_properties(${third_party_target} PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${third_party_includes}")
endforeach()

# Embedded OpenMATERIAL 3D schemas
file(GLOB VECOSIM_OPEN_MATERIAL_SCHEMAS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/schemas/*.json)
list(SORT VECOSIM_OPEN_MATERIAL_SCHEMAS)
set(VECOSIM_EMBEDDED_SCHEMAS_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/assets/embedded_schemas.h)
add_custom_command(
    OUTPUT ${VECOSIM_EMBEDDED_SCHEMAS_HEADER}
    COMMAND ${CMAKE_COMMAND} "-DOUTPUT=${VECOSIM_EMBEDDED_SCHEMAS_HEADER}" "-DSCHEMAS=${VECOSIM_OPEN_MATERIAL_SCHEMAS}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_schemas.cmake
    DEPENDS ${VECOSIM_OPEN_MATERIAL_SCHEMAS} ${CMAKE_CURRENT_SOURCE_DIR}/embed_schemas.cmake
    COMMENT "Embedding OpenMATERIAL 3D schemas"
    VERBATIM
)

add_library(vecosim_assets STATIC
    accessor_reader.cpp
    asset_loader.cpp
    file_stamp.cpp
    gltf_bounds.cpp
    gltf_file_loader.cpp
    model_reference.cpp
    object_geometry_choice.cpp
    open_material_file_loader.cpp
    open_material_problems.cpp
    open_material_registry.cpp
    polygon_extractor.cpp
    polygon_gltf_generator.cpp
    skin_rig.cpp
    tiny_gltf_implementation.cpp
    wheel_nodes.cpp
    ${VECOSIM_EMBEDDED_SCHEMAS_HEADER}
)
target_include_directories(vecosim_assets PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_include_directories(vecosim_assets SYSTEM PUBLIC
    ${VECOSIM_LIB_DIR}/tinygltf
    ${VECOSIM_LIB_DIR}/earcut/include
)
# tinygltf uses the nlohmann/json of lib/json (included by assets/gltf_model.h) and only reads files. The definitions
# are public so that every translation unit sees the same tinygltf declarations.
target_compile_definitions(vecosim_assets PUBLIC
    TINYGLTF_NO_INCLUDE_JSON
    TINYGLTF_NO_STB_IMAGE_WRITE
)
target_link_libraries(vecosim_assets
    PUBLIC
        vecosim_core
        nlohmann_json::nlohmann_json
    PRIVATE
        nlohmann_json_schema_validator
)
