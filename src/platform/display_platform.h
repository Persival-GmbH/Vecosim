// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_PLATFORM_DISPLAY_PLATFORM_H_
#define VECOSIM_PLATFORM_DISPLAY_PLATFORM_H_

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "platform/engine_gpu.h"

namespace vecosim::platform {

/// Reads an environment variable; returns nullptr if it is not set (like std::getenv).
using EnvironmentReader = std::function<const char*(const char*)>;

/// A GNOME Shell version, e.g. 46.0.
struct GnomeShellVersion {
    int major = 0;  ///< Major version, e.g. 46.
    int minor = 0;  ///< Minor version, e.g. 0; 0 for pre-releases such as 46.rc.
};

/// Finds out the GNOME Shell version of the system; std::nullopt if it is unknown.
using GnomeShellVersionQuery = std::function<std::optional<GnomeShellVersion>()>;

/**
 * @brief Reads the output of `gnome-shell --version`.
 *
 * @param text The output, e.g. "GNOME Shell 46.0\n".
 * @return The version; std::nullopt if the text is not a GNOME Shell version.
 */
std::optional<GnomeShellVersion> ParseGnomeShellVersion(std::string_view text);

/**
 * @brief Whether this GNOME Shell version can crash when a Wayland application closes a popup.
 *
 * GNOME Shell 46.0 to 46.2 (with Mutter 46.0 to 46.2, as on Ubuntu 24.04) crash with a segmentation fault when an
 * application destroys a popup, such as a tooltip, while the compositor still waits for the GPU to finish the parent
 * window's last frame. The crash ends the whole desktop session. Mutter 46.3 fixed it (GNOME bug mutter#3552).
 *
 * @param version The GNOME Shell version.
 * @return True for 46.0 to 46.2.
 */
bool HasPopupCrashBug(const GnomeShellVersion& version);

/// The Qt platform plugin the GUI should use, and why.
struct DisplayPlatformChoice {
    std::string platform;  ///< The Qt platform plugin to use, e.g. "xcb"; empty to keep Qt's choice.
    std::string reason;    ///< Why the platform was chosen, for the log; empty if platform is empty.
    std::string hint;      ///< How to use another platform; empty if platform is empty.
};

/**
 * @brief Chooses the Qt platform plugin of the GUI before the QApplication is created.
 *
 * On a GNOME Wayland session whose GNOME Shell has the popup crash (see HasPopupCrashBug()), the GUI runs on XWayland
 * ("xcb"): there, the compositor never sets up Wayland popups for Vecosim, so it cannot crash on them. Everywhere else,
 * and whenever the user chose a platform with QT_QPA_PLATFORM, Qt's own choice is kept. XWayland is only chosen if it
 * is available (DISPLAY is set).
 *
 * @param environment Reads the environment (QT_QPA_PLATFORM, XDG_SESSION_TYPE, WAYLAND_DISPLAY, DISPLAY,
 * XDG_CURRENT_DESKTOP).
 * @param gnome_shell_version Finds out the GNOME Shell version; only called on a GNOME Wayland session.
 * @param system The operating system; the current one by default. Only Linux has Wayland sessions.
 * @return The platform; an empty platform keeps Qt's choice.
 */
DisplayPlatformChoice ChooseDisplayPlatform(const EnvironmentReader& environment, const GnomeShellVersionQuery& gnome_shell_version,
                                            OperatingSystem system = CurrentOperatingSystem());

/**
 * @brief The GNOME Shell version of this system, from `/usr/bin/gnome-shell --version`.
 *
 * Takes a few tens of milliseconds. The fixed path keeps a program of the same name in the PATH from being run.
 *
 * @return The version; std::nullopt on Windows, without GNOME Shell, or if its output cannot be read.
 */
std::optional<GnomeShellVersion> QueryGnomeShellVersion();

}  // namespace vecosim::platform

#endif  // VECOSIM_PLATFORM_DISPLAY_PLATFORM_H_
