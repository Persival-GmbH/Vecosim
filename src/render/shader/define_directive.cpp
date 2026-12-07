// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/define_directive.h"

#include <sstream>
#include <vector>

namespace vecosim::render {

namespace {

/// @return True if the line holds a `#version` directive that is not commented out by `//`.
bool IsVersionDirective(const std::string& line) {
    const std::size_t version_position = line.find("#version");
    if (version_position == std::string::npos) {
        return false;
    }
    const std::size_t comment_position = line.find("//");
    return comment_position == std::string::npos || version_position < comment_position;
}

}  // namespace

std::string DefineDirective::Process(const char* shader_code, const std::map<std::string, std::string>& defines) {
    if (shader_code == nullptr) {
        return {};
    }

    std::vector<std::string> lines;
    std::istringstream source(shader_code);
    for (std::string line; std::getline(source, line);) {
        lines.push_back(line);
    }

    // The defines follow the #version directive, which must stay the first directive of a GLSL source. Without
    // one they go first.
    std::size_t insert_position = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (IsVersionDirective(lines[i])) {
            insert_position = i + 1;
            break;
        }
    }

    std::ostringstream processed;
    for (std::size_t i = 0; i <= lines.size(); ++i) {
        if (i == insert_position) {
            for (const auto& [name, value] : defines) {
                processed << "#define " << name << ' ' << value << '\n';
            }
        }
        if (i < lines.size()) {
            processed << lines[i] << '\n';
        }
    }
    return processed.str();
}

}  // namespace vecosim::render
