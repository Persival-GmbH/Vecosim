// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/model/gltf_buffers_generator.h"

#include <cstdint>
#include <utility>

namespace vecosim::render {

namespace {

std::vector<UniqueBuffer> CreateBufferObjects(const tinygltf::Model& model) {
    std::vector<UniqueBuffer> buffer_objects;
    buffer_objects.reserve(model.buffers.size());
    for (const auto& buffer : model.buffers) {
        UniqueBuffer buffer_object = CreateBuffer();
        glBindBuffer(GL_ARRAY_BUFFER, buffer_object.Get());
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(buffer.data.size()), buffer.data.data(), GL_STATIC_DRAW);
        buffer_objects.push_back(std::move(buffer_object));
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return buffer_objects;
}

GpuPrimitive CreatePrimitive(const tinygltf::Model& model, const tinygltf::Primitive& primitive, const std::vector<UniqueBuffer>& buffer_objects) {
    GpuPrimitive gpu_primitive;
    gpu_primitive.material = primitive.material;
    gpu_primitive.flags = AttributeFlagsOf(model, primitive);
    gpu_primitive.draw_call = DrawCallOf(model, primitive);
    gpu_primitive.vertex_array = CreateVertexArray();

    glBindVertexArray(gpu_primitive.vertex_array.Get());
    for (const auto& binding : VertexAttributeBindings(model, primitive)) {
        glBindBuffer(GL_ARRAY_BUFFER, buffer_objects[static_cast<std::size_t>(binding.buffer)].Get());
        glEnableVertexAttribArray(binding.location);
        glVertexAttribPointer(binding.location, binding.size, binding.type, binding.normalized ? GL_TRUE : GL_FALSE, binding.stride,
                              reinterpret_cast<const void*>(static_cast<std::uintptr_t>(binding.offset)));  // NOLINT(performance-no-int-to-ptr): buffer offset
    }
    if (gpu_primitive.draw_call.indexed) {
        // Binding the index buffer while the vertex array is bound stores it in the vertex array.
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer_objects[static_cast<std::size_t>(gpu_primitive.draw_call.index_buffer)].Get());
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return gpu_primitive;
}

}  // namespace

GltfBuffers GltfBuffersGenerator::BuildBufferAndArrayObjects(const tinygltf::Model& model, std::vector<std::string>* warnings) {
    GltfBuffers buffers;
    buffers.buffer_objects = CreateBufferObjects(model);
    buffers.mesh_to_primitives.reserve(model.meshes.size());
    for (std::size_t mesh_index = 0; mesh_index < model.meshes.size(); ++mesh_index) {
        const auto& mesh = model.meshes[mesh_index];
        buffers.mesh_to_primitives.push_back({buffers.primitives.size(), mesh.primitives.size()});
        for (std::size_t primitive_index = 0; primitive_index < mesh.primitives.size(); ++primitive_index) {
            const auto& primitive = mesh.primitives[primitive_index];
            if (const std::string error = ValidatePrimitive(model, primitive); !error.empty()) {
                if (warnings != nullptr) {
                    warnings->push_back("mesh " + std::to_string(mesh_index) + ", primitive " + std::to_string(primitive_index) + " is not drawn: " + error);
                }
                buffers.primitives.emplace_back();  // keeps the ranges aligned; an empty vertex array is skipped when drawing
                continue;
            }
            buffers.primitives.push_back(CreatePrimitive(model, primitive, buffers.buffer_objects));
        }
    }
    return buffers;
}

}  // namespace vecosim::render
