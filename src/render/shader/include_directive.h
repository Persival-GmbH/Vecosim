// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SHADER_INCLUDE_DIRECTIVE_H_
#define VECOSIM_RENDER_SHADER_INCLUDE_DIRECTIVE_H_

#include <map>
#include <set>
#include <string>

namespace vecosim::render {

/**
 * @brief Resolves `#include "<path>"` directives in GLSL source code, which GLSL itself does not support.
 *
 * Included files are looked up by their file name without directories (so `#include "utils/pbr.glsl"` and
 * `#include "../utils/pbr.glsl"` both resolve to `pbr.glsl`). Every file is included at most once per processed
 * source, like with include guards; later directives for the same file are dropped.
 */
class IncludeDirective {
   public:
    /**
     * @brief Replaces all include directives (recursively) by the content of the included files.
     * @param shader_code GLSL source; nullptr yields an empty string.
     * @param files Available files, keyed by file name without directories.
     * @return The source without include directives.
     * @throws std::runtime_error If an included file is not in @p files or a directive is malformed.
     */
    static std::string Process(const char* shader_code, const std::map<std::string, std::string>& files);

    /**
     * @brief Extracts the file name from an include directive line.
     * @param line E.g. `#include "math/math.glsl"`.
     * @return The file name without directories, e.g. `math.glsl`.
     * @throws std::runtime_error If the line does not contain a quoted file name.
     */
    static std::string IncludedFileName(const std::string& line);

    /**
     * @param line A source line.
     * @return True if the line is an include directive (possibly indented).
     */
    static bool IsIncludeDirective(const std::string& line);

   private:
    static std::string Resolve(const std::string& source, std::set<std::string>& included_files, const std::map<std::string, std::string>& files);
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SHADER_INCLUDE_DIRECTIVE_H_
