// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/shader_library.h"

#include "render/embedded_shaders.h"

namespace vecosim::render {

const std::map<std::string, std::string>& EmbeddedShaderFiles() { return embedded_shaders::EmbeddedFiles(); }

const char* EmbeddedShaderSource(const std::string& file_name) {
    const auto& files = EmbeddedShaderFiles();
    const auto file = files.find(file_name);
    return file == files.end() ? nullptr : file->second.c_str();
}

}  // namespace vecosim::render
