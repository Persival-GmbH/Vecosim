// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADER_SHADER_LIBRARY_H_
#define VECOSIM_RENDER_SHADER_SHADER_LIBRARY_H_

#include <map>
#include <string>

namespace vecosim::render {

/**
 * @brief The GLSL files of src/shaders, embedded into the binary at build time.
 * @return The files, keyed by file name without directories (e.g. "forward.vs.glsl", "pbr.glsl").
 */
const std::map<std::string, std::string>& EmbeddedShaderFiles();

/**
 * @brief Looks up one embedded GLSL file.
 * @param file_name File name without directories, e.g. "forward.vs.glsl".
 * @return The content, or nullptr if no such file is embedded.
 */
const char* EmbeddedShaderSource(const std::string& file_name);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADER_SHADER_LIBRARY_H_
