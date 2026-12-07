// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/display_platform.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <memory>

namespace vecosim::platform {

namespace {

constexpr std::string_view kGnomeShellPrefix = "GNOME Shell ";
constexpr int kDecimalBase = 10;
/// The first GNOME Shell (and Mutter) version with the popup crash, and the first one without it again.
constexpr GnomeShellVersion kFirstWithPopupCrash {46, 0};
constexpr GnomeShellVersion kFirstFixed {46, 3};

bool IsSet(const char* value) { return value != nullptr && *value != '\0'; }

bool IsDigit(const char character) { return std::isdigit(static_cast<unsigned char>(character)) != 0; }

/// Reads the digits at the start of text into number and removes them from text; false if there are none.
bool ConsumeNumber(std::string_view& text, int& number) {
    if (text.empty() || !IsDigit(text.front())) {
        return false;
    }
    number = 0;
    // Versions have a few digits; more would overflow and are not a version.
    constexpr std::size_t kMaximumDigits = 6;
    std::size_t digits = 0;
    while (!text.empty() && IsDigit(text.front())) {
        if (++digits > kMaximumDigits) {
            return false;
        }
        number = number * kDecimalBase + (text.front() - '0');
        text.remove_prefix(1);
    }
    return true;
}

bool IsBefore(const GnomeShellVersion& version, const GnomeShellVersion& other) {
    return version.major < other.major || (version.major == other.major && version.minor < other.minor);
}

/// Whether the colon-separated desktop list (XDG_CURRENT_DESKTOP, e.g. "ubuntu:GNOME") names GNOME.
bool IsGnomeDesktop(std::string_view desktops) {
    while (!desktops.empty()) {
        const std::size_t end = desktops.find(':');
        if (desktops.substr(0, end) == "GNOME") {
            return true;
        }
        if (end == std::string_view::npos) {
            break;
        }
        desktops.remove_prefix(end + 1);
    }
    return false;
}

}  // namespace

std::optional<GnomeShellVersion> ParseGnomeShellVersion(std::string_view text) {
    if (text.substr(0, kGnomeShellPrefix.size()) != kGnomeShellPrefix) {
        return std::nullopt;
    }
    text.remove_prefix(kGnomeShellPrefix.size());
    GnomeShellVersion version;
    if (!ConsumeNumber(text, version.major) || text.empty() || text.front() != '.') {
        return std::nullopt;
    }
    text.remove_prefix(1);
    // Pre-releases ("46.alpha", "46.rc") come before x.0 and count as x.0.
    if (!ConsumeNumber(text, version.minor)) {
        version.minor = 0;
    }
    return version;
}

bool HasPopupCrashBug(const GnomeShellVersion& version) { return !IsBefore(version, kFirstWithPopupCrash) && IsBefore(version, kFirstFixed); }

DisplayPlatformChoice ChooseDisplayPlatform(const EnvironmentReader& environment, const GnomeShellVersionQuery& gnome_shell_version, const OperatingSystem system) {
    if (system != OperatingSystem::kLinux || IsSet(environment("QT_QPA_PLATFORM"))) {
        return {};
    }
    const char* session_type = environment("XDG_SESSION_TYPE");
    const bool wayland_session = (session_type != nullptr && std::string_view(session_type) == "wayland") || IsSet(environment("WAYLAND_DISPLAY"));
    const char* desktops = environment("XDG_CURRENT_DESKTOP");
    // XWayland must be running for the xcb platform; without it, Wayland is the only choice.
    if (!wayland_session || !IsSet(environment("DISPLAY")) || desktops == nullptr || !IsGnomeDesktop(desktops)) {
        return {};
    }
    const std::optional<GnomeShellVersion> version = gnome_shell_version();
    if (!version || !HasPopupCrashBug(*version)) {
        return {};
    }
    const std::string version_text = std::to_string(version->major) + "." + std::to_string(version->minor);
    return {"xcb",
            "Vecosim runs on XWayland instead of Wayland: GNOME Shell " + version_text +
                " can crash and end the desktop session when an application closes a popup, such as a tooltip, while the GPU is busy (GNOME bug mutter#3552, "
                "fixed in GNOME 46.3).",
            "To use Wayland anyway, start Vecosim with the environment variable QT_QPA_PLATFORM=wayland."};
}

std::optional<GnomeShellVersion> QueryGnomeShellVersion() {
#ifdef _WIN32
    return std::nullopt;
#else
    struct PipeCloser {
        void operator()(FILE* pipe) const { pclose(pipe); }
    };

    const std::unique_ptr<FILE, PipeCloser> pipe(popen("/usr/bin/gnome-shell --version 2>/dev/null", "r"));
    if (!pipe) {
        return std::nullopt;
    }
    constexpr std::size_t kBufferSize = 256;
    std::array<char, kBufferSize> buffer {};
    const std::size_t length = std::fread(buffer.data(), 1, buffer.size(), pipe.get());
    return ParseGnomeShellVersion(std::string_view(buffer.data(), length));
#endif
}

}  // namespace vecosim::platform
