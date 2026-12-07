// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_paths.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <system_error>

namespace vecosim::fmi {

namespace {

constexpr char kZipSeparator = '/';

bool IsAsciiLetter(const char character) { return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z'); }

bool IsAsciiDigit(const char character) { return character >= '0' && character <= '9'; }

bool IsControlCharacter(const char character) {
    const auto code = static_cast<unsigned char>(character);
    return code < 0x20U || code == 0x7FU;
}

// Windows device names, which address a device instead of a file in every folder and with every extension.
bool IsWindowsDeviceName(const std::string_view component) {
    std::string_view stem = component.substr(0, component.find('.'));
    // Windows drops trailing spaces, so "NUL " is NUL as well.
    while (!stem.empty() && stem.back() == ' ') {
        stem.remove_suffix(1);
    }
    std::string upper(stem);
    std::transform(upper.begin(), upper.end(), upper.begin(), [](const char character) { return static_cast<char>(std::toupper(static_cast<unsigned char>(character))); });
    static constexpr std::array<std::string_view, 6> kNames {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    if (std::find(kNames.begin(), kNames.end(), upper) != kNames.end()) {
        return true;
    }
    return upper.size() == 4 && (upper.rfind("COM", 0) == 0 || upper.rfind("LPT", 0) == 0) && IsAsciiDigit(upper[3]);
}

// Components such as "..", "..." or ". ." that Windows shortens to "..", or to nothing, by dropping trailing dots and
// spaces. A single "." is handled by the caller.
bool ConsistsOfDotsAndSpaces(const std::string_view component) {
    return std::all_of(component.begin(), component.end(), [](const char character) { return character == '.' || character == ' '; });
}

bool IsSafeComponent(const std::string_view component) { return !ConsistsOfDotsAndSpaces(component) && !IsWindowsDeviceName(component); }

}  // namespace

Platform CurrentPlatform() {
#ifdef _WIN32
    return Platform::kWin64;
#else
    return Platform::kLinux64;
#endif
}

std::string_view PlatformFolder(const Platform platform) {
    switch (platform) {
        case Platform::kLinux64:
            return "linux64";
        case Platform::kWin64:
            return "win64";
    }
    return "unknown";
}

bool IsSafeModelIdentifier(const std::string_view model_identifier) {
    const bool has_only_allowed_characters = std::all_of(model_identifier.begin(), model_identifier.end(), [](const char character) {
        return IsAsciiLetter(character) || IsAsciiDigit(character) || character == '_' || character == '-' || character == '.';
    });
    return !model_identifier.empty() && has_only_allowed_characters && IsSafeComponent(model_identifier);
}

std::filesystem::path BinaryRelativePath(const Platform platform, const std::string_view model_identifier) {
    const std::string_view extension = platform == Platform::kWin64 ? ".dll" : ".so";
    return std::filesystem::path("binaries") / std::string(PlatformFolder(platform)) / (std::string(model_identifier) + std::string(extension));
}

std::optional<std::filesystem::path> SafeEntryPath(const std::string_view entry_name) {
    if (entry_name.empty() || entry_name.front() == kZipSeparator) {
        return std::nullopt;
    }
    if (std::any_of(entry_name.begin(), entry_name.end(), [](const char character) { return character == '\\' || character == ':' || IsControlCharacter(character); })) {
        return std::nullopt;
    }
    std::filesystem::path relative;
    std::size_t begin = 0;
    while (begin <= entry_name.size()) {
        const std::size_t end = std::min(entry_name.find(kZipSeparator, begin), entry_name.size());
        const std::string_view component = entry_name.substr(begin, end - begin);
        begin = end + 1;
        if (component.empty() || component == ".") {
            continue;
        }
        // Windows drops trailing dots and spaces, so "a." and "a " would collide with "a".
        if (!IsSafeComponent(component) || component.back() == '.' || component.back() == ' ') {
            return std::nullopt;
        }
        try {
            relative /= std::filesystem::u8path(component.begin(), component.end());
        } catch (const std::system_error&) {
            // Not convertible into a native file name, e.g. invalid UTF-8 on Windows.
            return std::nullopt;
        }
    }
    return relative;
}

std::string FileUri(const std::filesystem::path& absolute_path) {
    const std::string path = absolute_path.generic_u8string();
    std::string encoded;
    encoded.reserve(path.size());
    static constexpr std::string_view kHexDigits = "0123456789ABCDEF";
    for (const char character : path) {
        if (IsAsciiLetter(character) || IsAsciiDigit(character) || character == '-' || character == '.' || character == '_' || character == '~' || character == '/' ||
            character == ':') {
            encoded += character;
        } else {
            const auto code = static_cast<unsigned char>(character);
            encoded += '%';
            encoded += kHexDigits[code >> 4U];
            encoded += kHexDigits[code & 0x0FU];
        }
    }
    // POSIX paths start with "/"; Windows paths with a drive letter get the empty authority before it, and UNC paths
    // ("//server/share") already carry the server as the authority.
    if (!encoded.empty() && encoded.front() == '/') {
        return "file://" + encoded;
    }
    return "file:///" + encoded;
}

}  // namespace vecosim::fmi
