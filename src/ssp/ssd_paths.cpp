// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_paths.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <vector>

namespace vecosim::ssp {

namespace {

constexpr std::string_view kFileScheme = "file:";
constexpr std::string_view kLocalHost = "localhost";
constexpr std::string_view kParent = "..";
constexpr int kHexBase = 16;

/// A path split into its root ("", "/", "C:/" or "//server/share/") and its components.
struct SplitPath {
    std::string root;
    std::vector<std::string> parts;
};

bool IsLetter(const char character) { return std::isalpha(static_cast<unsigned char>(character)) != 0; }

bool IsSlash(const char character) { return character == '/' || character == '\\'; }

bool StartsWithIgnoringCase(const std::string_view text, const std::string_view prefix) {
    return text.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), text.begin(), [](const char lhs, const char rhs) {
               return std::tolower(static_cast<unsigned char>(lhs)) == std::tolower(static_cast<unsigned char>(rhs));
           });
}

bool EqualIgnoringCase(const std::string_view lhs, const std::string_view rhs) { return lhs.size() == rhs.size() && StartsWithIgnoringCase(lhs, rhs); }

// "C:" or "C:/..." (after backslashes became slashes).
bool HasDriveLetter(const std::string_view path) { return path.size() >= 2 && IsLetter(path[0]) && path[1] == ':' && (path.size() == 2 || path[2] == '/'); }

int HexValue(const char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    const int lower = std::tolower(static_cast<unsigned char>(character));
    if (lower >= 'a' && lower <= 'f') {
        return lower - 'a' + 10;
    }
    return -1;
}

std::string PercentDecode(const std::string_view text) {
    std::string decoded;
    decoded.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        // %00 stays as written: a NUL character would cut the path short.
        if (text[i] == '%' && i + 2 < text.size() && HexValue(text[i + 1]) >= 0 && HexValue(text[i + 2]) >= 0 && (HexValue(text[i + 1]) | HexValue(text[i + 2])) != 0) {
            decoded.push_back(static_cast<char>(HexValue(text[i + 1]) * kHexBase + HexValue(text[i + 2])));
            i += 2;
        } else {
            decoded.push_back(text[i]);
        }
    }
    return decoded;
}

// The path named by a file URI: file:///C:/x -> C:/x, file:///x and file://localhost/x -> /x, file://server/x ->
// //server/x. Expects slashes only.
std::string PathOfFileUri(const std::string_view uri) {
    std::string_view rest = uri.substr(kFileScheme.size());
    if (rest.substr(0, 2) == "//") {
        rest.remove_prefix(2);
        const std::size_t host_end = rest.find('/');
        const std::string_view host = rest.substr(0, host_end);
        if (!host.empty() && !EqualIgnoringCase(host, kLocalHost)) {
            return "//" + PercentDecode(rest);
        }
        rest = host_end == std::string_view::npos ? std::string_view() : rest.substr(host_end);
    }
    std::string path = PercentDecode(rest);
    if (path.size() >= 3 && path[0] == '/' && HasDriveLetter(std::string_view(path).substr(1))) {
        path.erase(0, 1);
    }
    return path;
}

std::vector<std::string_view> Components(const std::string_view text) {
    std::vector<std::string_view> components;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = std::min(text.find('/', begin), text.size());
        components.push_back(text.substr(begin, end - begin));
        begin = end + 1;
    }
    return components;
}

SplitPath Split(const std::string_view path) {
    std::string text(path);
    std::replace(text.begin(), text.end(), '\\', '/');
    if (StartsWithIgnoringCase(text, kFileScheme)) {
        text = PathOfFileUri(text);
    }

    SplitPath split;
    std::string_view rest = text;
    if (rest.size() >= 2 && rest[0] == '/' && rest[1] == '/' && (rest.size() == 2 || rest[2] != '/')) {
        // UNC share: the server and share names belong to the root.
        rest.remove_prefix(2);
        split.root = "//";
        for (int i = 0; i < 2 && !rest.empty(); ++i) {
            const std::size_t end = std::min(rest.find('/'), rest.size());
            split.root.append(rest.substr(0, end)).push_back('/');
            rest.remove_prefix(std::min(end + 1, rest.size()));
        }
    } else if (!rest.empty() && rest[0] == '/') {
        split.root = "/";
    } else if (HasDriveLetter(rest)) {
        split.root = std::string(rest.substr(0, 2)) + "/";
        rest.remove_prefix(2);
    }

    for (const std::string_view component : Components(rest)) {
        if (component.empty() || component == ".") {
            continue;
        }
        if (component == kParent) {
            if (!split.parts.empty() && split.parts.back() != kParent) {
                split.parts.pop_back();
            } else if (split.root.empty()) {
                split.parts.emplace_back(kParent);
            }
            continue;
        }
        split.parts.emplace_back(component);
    }
    return split;
}

std::string Join(const std::string& root, const std::vector<std::string>& parts) {
    std::string joined = root;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            joined.push_back('/');
        }
        joined += parts[i];
    }
    return joined.empty() ? "." : joined;
}

}  // namespace

bool IsAbsolutePath(const std::string_view path) {
    if (path.empty()) {
        return false;
    }
    if (IsSlash(path[0]) || StartsWithIgnoringCase(path, kFileScheme)) {
        return true;
    }
    return path.size() >= 2 && IsLetter(path[0]) && path[1] == ':' && (path.size() == 2 || IsSlash(path[2]));
}

std::string NormalizePath(const std::string_view path) {
    const SplitPath split = Split(path);
    return Join(split.root, split.parts);
}

std::string ResolvePath(const std::string_view stored, const std::string_view ssd_directory) {
    if (IsAbsolutePath(stored)) {
        return NormalizePath(stored);
    }
    return NormalizePath(std::string(ssd_directory) + "/" + std::string(stored));
}

std::optional<std::string> RelativePath(const std::string_view path, const std::string_view ssd_directory) {
    const SplitPath target = Split(path);
    if (target.root.empty()) {
        return Join({}, target.parts);
    }
    const SplitPath base = Split(ssd_directory);
    if (!EqualIgnoringCase(target.root, base.root)) {
        return std::nullopt;
    }
    std::size_t common = 0;
    while (common < target.parts.size() && common < base.parts.size() && target.parts[common] == base.parts[common]) {
        ++common;
    }
    std::vector<std::string> parts(base.parts.size() - common, std::string(kParent));
    parts.insert(parts.end(), target.parts.begin() + static_cast<std::ptrdiff_t>(common), target.parts.end());
    return Join({}, parts);
}

bool IsInsideFolder(const std::string_view path, const std::string_view folder) {
    const std::optional<std::string> relative = RelativePath(path, folder);
    return relative && *relative != ".." && relative->rfind("../", 0) != 0;
}

std::filesystem::path ToFilesystemPath(const std::string_view path) { return std::filesystem::u8path(path.begin(), path.end()); }

std::string SsdDirectory(const std::filesystem::path& ssd) { return NormalizePath(std::filesystem::absolute(ssd).parent_path().generic_u8string()); }

}  // namespace vecosim::ssp
