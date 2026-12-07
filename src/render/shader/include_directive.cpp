// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/include_directive.h"

#include <sstream>
#include <stdexcept>

namespace vecosim::render {

namespace {

constexpr const char* kIncludeKeyword = "#include";

}  // namespace

std::string IncludeDirective::Process(const char* shader_code, const std::map<std::string, std::string>& files) {
    if (shader_code == nullptr) {
        return {};
    }
    std::set<std::string> included_files;
    return Resolve(shader_code, included_files, files);
}

bool IncludeDirective::IsIncludeDirective(const std::string& line) {
    const std::size_t first = line.find_first_not_of(" \t");
    return first != std::string::npos && line.compare(first, std::char_traits<char>::length(kIncludeKeyword), kIncludeKeyword) == 0;
}

std::string IncludeDirective::IncludedFileName(const std::string& line) {
    const std::size_t name_start = line.find('"');
    const std::size_t name_end = name_start == std::string::npos ? std::string::npos : line.find('"', name_start + 1);
    if (name_end == std::string::npos) {
        throw std::runtime_error("malformed include directive: " + line);
    }
    std::string file_name = line.substr(name_start + 1, name_end - name_start - 1);
    if (const std::size_t last_separator = file_name.find_last_of('/'); last_separator != std::string::npos) {
        file_name = file_name.substr(last_separator + 1);
    }
    return file_name;
}

std::string IncludeDirective::Resolve(const std::string& source, std::set<std::string>& included_files, const std::map<std::string, std::string>& files) {
    std::istringstream content(source);
    std::string processed;
    for (std::string line; std::getline(content, line);) {
        if (!IsIncludeDirective(line)) {
            processed += line + "\n";
            continue;
        }
        const std::string file_name = IncludedFileName(line);
        if (!included_files.insert(file_name).second) {
            continue;
        }
        const auto file = files.find(file_name);
        if (file == files.end()) {
            throw std::runtime_error("shader file not found: " + file_name);
        }
        processed += Resolve(file->second, included_files, files) + "\n";
    }
    return processed;
}

}  // namespace vecosim::render
