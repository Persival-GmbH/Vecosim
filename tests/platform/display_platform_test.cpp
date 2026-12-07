// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "platform/display_platform.h"

#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::platform {
namespace {

using Environment = std::map<std::string, std::string>;

/// The environment of a GNOME Wayland session on Ubuntu 24.04, with XWayland.
Environment GnomeWaylandSession() { return {{"XDG_SESSION_TYPE", "wayland"}, {"WAYLAND_DISPLAY", "wayland-0"}, {"DISPLAY", ":0"}, {"XDG_CURRENT_DESKTOP", "ubuntu:GNOME"}}; }

/// Chooses the platform for the environment and the GNOME Shell version; counts the version queries.
DisplayPlatformChoice Choose(const Environment& environment, const std::optional<GnomeShellVersion> version, int* queries = nullptr,
                             const OperatingSystem system = OperatingSystem::kLinux) {
    const auto read = [&environment](const char* name) -> const char* {
        const auto it = environment.find(name);
        return it != environment.end() ? it->second.c_str() : nullptr;
    };
    const auto query = [version, queries] {
        if (queries != nullptr) {
            ++*queries;
        }
        return version;
    };
    return ChooseDisplayPlatform(read, query, system);
}

constexpr GnomeShellVersion kUbuntu2404 {46, 0};

TEST(DisplayPlatformTest, ParsesTheGnomeShellVersion) {
    const auto version = ParseGnomeShellVersion("GNOME Shell 46.0\n");
    ASSERT_TRUE(version);
    EXPECT_EQ(version->major, 46);
    EXPECT_EQ(version->minor, 0);
    const auto later = ParseGnomeShellVersion("GNOME Shell 47.11");
    ASSERT_TRUE(later);
    EXPECT_EQ(later->major, 47);
    EXPECT_EQ(later->minor, 11);
}

TEST(DisplayPlatformTest, PreReleasesCountAsTheirFirstRelease) {
    const auto version = ParseGnomeShellVersion("GNOME Shell 46.rc\n");
    ASSERT_TRUE(version);
    EXPECT_EQ(version->major, 46);
    EXPECT_EQ(version->minor, 0);
}

TEST(DisplayPlatformTest, RejectsOtherOutput) {
    EXPECT_FALSE(ParseGnomeShellVersion(""));
    EXPECT_FALSE(ParseGnomeShellVersion("GNOME Shell"));
    EXPECT_FALSE(ParseGnomeShellVersion("GNOME Shell 46"));
    EXPECT_FALSE(ParseGnomeShellVersion("GNOME Shell .0"));
    EXPECT_FALSE(ParseGnomeShellVersion("gnome-shell: command not found"));
    EXPECT_FALSE(ParseGnomeShellVersion("GNOME Shell 99999999999.0"));
}

TEST(DisplayPlatformTest, OnlyGnome46Before46Point3HasThePopupCrash) {
    EXPECT_FALSE(HasPopupCrashBug({45, 5}));
    EXPECT_TRUE(HasPopupCrashBug({46, 0}));
    EXPECT_TRUE(HasPopupCrashBug({46, 2}));
    EXPECT_FALSE(HasPopupCrashBug({46, 3}));
    EXPECT_FALSE(HasPopupCrashBug({47, 0}));
}

TEST(DisplayPlatformTest, Gnome46OnWaylandUsesXWayland) {
    const DisplayPlatformChoice choice = Choose(GnomeWaylandSession(), kUbuntu2404);
    EXPECT_EQ(choice.platform, "xcb");
    EXPECT_NE(choice.reason.find("GNOME Shell 46.0"), std::string::npos);
    EXPECT_NE(choice.reason.find("mutter#3552"), std::string::npos);
    EXPECT_NE(choice.hint.find("QT_QPA_PLATFORM=wayland"), std::string::npos);
}

TEST(DisplayPlatformTest, TheDesktopMayBeAnyEntryOfTheList) {
    Environment environment = GnomeWaylandSession();
    environment["XDG_CURRENT_DESKTOP"] = "GNOME";
    EXPECT_EQ(Choose(environment, kUbuntu2404).platform, "xcb");
    environment["XDG_CURRENT_DESKTOP"] = "GNOME-Classic:GNOME";
    EXPECT_EQ(Choose(environment, kUbuntu2404).platform, "xcb");
}

TEST(DisplayPlatformTest, ASessionWithoutSessionTypeIsWaylandByItsDisplay) {
    Environment environment = GnomeWaylandSession();
    environment.erase("XDG_SESSION_TYPE");
    EXPECT_EQ(Choose(environment, kUbuntu2404).platform, "xcb");
}

TEST(DisplayPlatformTest, ThePlatformOfTheUserWins) {
    Environment environment = GnomeWaylandSession();
    environment["QT_QPA_PLATFORM"] = "wayland";
    int queries = 0;
    EXPECT_TRUE(Choose(environment, kUbuntu2404, &queries).platform.empty());
    EXPECT_EQ(queries, 0);
}

TEST(DisplayPlatformTest, AnEmptyPlatformOfTheUserCountsAsUnset) {
    Environment environment = GnomeWaylandSession();
    environment["QT_QPA_PLATFORM"] = "";
    EXPECT_EQ(Choose(environment, kUbuntu2404).platform, "xcb");
}

TEST(DisplayPlatformTest, FixedAndOlderGnomeVersionsKeepWayland) {
    EXPECT_TRUE(Choose(GnomeWaylandSession(), GnomeShellVersion {46, 3}).platform.empty());
    EXPECT_TRUE(Choose(GnomeWaylandSession(), GnomeShellVersion {47, 0}).platform.empty());
    EXPECT_TRUE(Choose(GnomeWaylandSession(), GnomeShellVersion {45, 5}).platform.empty());
}

TEST(DisplayPlatformTest, AnUnknownGnomeVersionKeepsWayland) { EXPECT_TRUE(Choose(GnomeWaylandSession(), std::nullopt).platform.empty()); }

TEST(DisplayPlatformTest, OtherDesktopsAreNotAskedForTheGnomeVersion) {
    Environment environment = GnomeWaylandSession();
    environment["XDG_CURRENT_DESKTOP"] = "KDE";
    int queries = 0;
    EXPECT_TRUE(Choose(environment, kUbuntu2404, &queries).platform.empty());
    environment.erase("XDG_CURRENT_DESKTOP");
    EXPECT_TRUE(Choose(environment, kUbuntu2404, &queries).platform.empty());
    // A desktop whose name only contains GNOME is another desktop.
    environment["XDG_CURRENT_DESKTOP"] = "GNOME-Flashback";
    EXPECT_TRUE(Choose(environment, kUbuntu2404, &queries).platform.empty());
    EXPECT_EQ(queries, 0);
}

TEST(DisplayPlatformTest, X11SessionsAreLeftAlone) {
    const Environment environment {{"XDG_SESSION_TYPE", "x11"}, {"DISPLAY", ":0"}, {"XDG_CURRENT_DESKTOP", "ubuntu:GNOME"}};
    int queries = 0;
    EXPECT_TRUE(Choose(environment, kUbuntu2404, &queries).platform.empty());
    EXPECT_EQ(queries, 0);
}

TEST(DisplayPlatformTest, WithoutXWaylandWaylandStays) {
    Environment environment = GnomeWaylandSession();
    environment.erase("DISPLAY");
    EXPECT_TRUE(Choose(environment, kUbuntu2404).platform.empty());
}

TEST(DisplayPlatformTest, WindowsKeepsQtsChoice) {
    int queries = 0;
    EXPECT_TRUE(Choose(GnomeWaylandSession(), kUbuntu2404, &queries, OperatingSystem::kWindows).platform.empty());
    EXPECT_EQ(queries, 0);
}

}  // namespace
}  // namespace vecosim::platform
