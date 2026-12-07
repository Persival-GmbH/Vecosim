// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADER_DEFINE_DIRECTIVE_H_
#define VECOSIM_RENDER_SHADER_DEFINE_DIRECTIVE_H_

#include <map>
#include <string>

namespace vecosim::render {

/**
 * @brief Injects `#define` directives into GLSL source code.
 */
class DefineDirective {
   public:
    /**
     * @brief Inserts one `#define <name> <value>` line per entry directly after the `#version` directive.
     *
     * A `#version` that only appears inside a `//` comment is skipped. Without a `#version` directive the defines
     * are appended at the end of the source.
     *
     * @param shader_code GLSL source; nullptr yields an empty string.
     * @param defines Macro names and values.
     * @return The source with the defines.
     */
    static std::string Process(const char* shader_code, const std::map<std::string, std::string>& defines);
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADER_DEFINE_DIRECTIVE_H_
