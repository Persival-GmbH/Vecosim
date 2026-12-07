// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_MODEL_GLTF_BUFFERS_GENERATOR_H_
#define VECOSIM_RENDER_MODEL_GLTF_BUFFERS_GENERATOR_H_

#include <string>
#include <vector>

#include <glad/glad.h>
#include <tiny_gltf.h>

#include "render/gl/unique_gl_name.h"
#include "render/model/primitive_layout.h"

namespace vecosim::render {

/**
 * @brief The OpenGL objects of one glTF primitive.
 */
struct GpuPrimitive {
    UniqueVertexArray vertex_array;  ///< Vertex array with attributes and index buffer; empty if the primitive is invalid.
    PrimitiveDrawCall draw_call;     ///< Draw call parameters.
    PrimitiveAttributeFlags flags;   ///< Optional attributes present.
    int material = -1;               ///< Material index, -1 for the default material.
};

/**
 * @brief Range of the primitives of one mesh in GltfBuffers::primitives.
 */
struct VaoRange {
    std::size_t begin = 0;  ///< Index of the first primitive.
    std::size_t count = 0;  ///< Number of primitives.
};

/**
 * @brief The OpenGL buffers and vertex arrays of a glTF model. Move-only; deleted on destruction.
 */
struct GltfBuffers {
    std::vector<UniqueBuffer> buffer_objects;  ///< One buffer object per glTF buffer.
    std::vector<GpuPrimitive> primitives;      ///< One entry per primitive of all meshes.
    std::vector<VaoRange> mesh_to_primitives;  ///< Primitive range of each mesh.
};

/**
 * @brief Creates the buffer and vertex array objects of a glTF model.
 */
class GltfBuffersGenerator {
   public:
    /**
     * @brief Uploads all buffers of a model and creates one vertex array per valid primitive. Requires a current
     * OpenGL context.
     * @param model The model.
     * @param warnings Receives one message per skipped (invalid) primitive; may be nullptr.
     * @return The OpenGL objects.
     */
    static GltfBuffers BuildBufferAndArrayObjects(const tinygltf::Model& model, std::vector<std::string>* warnings);
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_MODEL_GLTF_BUFFERS_GENERATOR_H_
