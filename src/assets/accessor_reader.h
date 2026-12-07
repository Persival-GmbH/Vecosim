// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_ACCESSOR_READER_H_
#define VECOSIM_ASSETS_ACCESSOR_READER_H_

#include <cstddef>
#include <optional>
#include <vector>

#include <glm/vec3.hpp>

#include "assets/gltf_model.h"

/**
 * @brief Reads glTF vertex attributes on the CPU, independent of the component type they are stored with.
 *
 * glTF stores positions as floats, but KHR_mesh_quantization also allows signed and unsigned 8 and 16 bit integers,
 * plain or normalized to [0, 1] or [-1, 1]. The GPU converts them when the attribute is bound; code that reads the
 * buffers on the CPU, e.g. to compute bounding boxes, has to do the same conversion.
 *
 * See https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_mesh_quantization/README.md
 */
namespace vecosim::assets::accessor_reader {

/**
 * @brief Converts a stored component value to the value the attribute represents.
 *
 * Normalized unsigned integers map to [0, 1] and normalized signed integers to [-1, 1]; other values are converted
 * without scaling.
 *
 * @param stored_value The value as stored in the buffer (or in accessor.minValues / maxValues).
 * @param component_type The tinygltf component type of the accessor.
 * @param normalized True if the accessor is normalized.
 * @return The represented value.
 */
float DequantizeComponent(double stored_value, int component_type, bool normalized);

/**
 * @brief Reads one component of an accessor element from raw buffer data.
 * @param data First byte of the component; must point to at least as many bytes as the component type has.
 * @param component_type The tinygltf component type of the accessor.
 * @param normalized True if the accessor is normalized.
 * @return The represented value; 0 for unsupported component types.
 */
float ReadComponent(const unsigned char* data, int component_type, bool normalized);

/**
 * @brief Reads a three-component element (e.g. a vertex position) of an accessor.
 *
 * The element is looked up through the accessor's buffer view, honoring byte offsets and byte stride.
 *
 * @param model The glTF model that owns the accessor.
 * @param accessor A VEC3 accessor.
 * @param element_index Index of the element.
 * @return The element, or no value if the accessor has no buffer view or the element lies outside the buffer.
 */
std::optional<glm::vec3> ReadVec3(const tinygltf::Model& model, const tinygltf::Accessor& accessor, std::size_t element_index);

/**
 * @brief Returns accessor.minValues or accessor.maxValues of a VEC3 accessor as vector.
 *
 * The bounds are stored as raw values ("normalized" does not apply to them), so they are normalized here the same way
 * as the attribute values.
 *
 * @param accessor A VEC3 accessor.
 * @param bounds accessor.minValues or accessor.maxValues with at least three values.
 * @return The bounds.
 * @throws std::out_of_range if @p bounds has fewer than three values.
 */
glm::vec3 BoundsAsVec3(const tinygltf::Accessor& accessor, const std::vector<double>& bounds);

}  // namespace vecosim::assets::accessor_reader

#endif  // VECOSIM_ASSETS_ACCESSOR_READER_H_
