// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/third_party_components.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::about {
namespace {

const std::filesystem::path kSourceDirectory = std::filesystem::u8path(VECOSIM_SOURCE_DIR);

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

TEST(ThirdPartyComponentsTest, EveryComponentIsDescribed) {
    for (const auto& component : ThirdPartyComponents()) {
        SCOPED_TRACE(component.name);
        EXPECT_FALSE(component.name.empty());
        EXPECT_FALSE(component.version.empty());
        EXPECT_FALSE(component.license.empty());
        EXPECT_FALSE(component.purpose.empty());
        EXPECT_FALSE(component.license_files.empty());
    }
}

TEST(ThirdPartyComponentsTest, NamesAreUnique) {
    std::set<std::string> names;
    for (const auto& component : ThirdPartyComponents()) {
        EXPECT_TRUE(names.insert(component.name).second) << component.name;
    }
}

TEST(ThirdPartyComponentsTest, EveryLicenseTextExistsAndIsNotEmpty) {
    for (const auto& component : ThirdPartyComponents()) {
        for (const auto& file : component.license_files) {
            SCOPED_TRACE(component.name + ": " + file);
            EXPECT_FALSE(ReadFile(kSourceDirectory / std::filesystem::u8path(file)).empty());
        }
    }
}

TEST(ThirdPartyComponentsTest, EveryLicenseFileIsUsed) {
    std::set<std::string> used;
    for (const auto& component : ThirdPartyComponents()) {
        used.insert(component.license_files.begin(), component.license_files.end());
    }
    for (const auto& entry : std::filesystem::directory_iterator(kSourceDirectory / "licenses")) {
        if (entry.path().extension() == ".txt") {
            EXPECT_EQ(used.count("licenses/" + entry.path().filename().u8string()), 1U) << entry.path().filename().u8string();
        }
    }
}

// A new library under lib/ (submodule or vendored) must be listed, so that the About dialog stays complete.
TEST(ThirdPartyComponentsTest, EveryLibraryOfTheSourceTreeIsListed) {
    const auto& components = ThirdPartyComponents();
    for (const auto& entry : std::filesystem::directory_iterator(kSourceDirectory / "lib")) {
        if (!entry.is_directory()) {
            continue;
        }
        const std::string directory = "lib/" + entry.path().filename().u8string();
        EXPECT_TRUE(std::any_of(components.begin(), components.end(), [&directory](const auto& component) { return component.source_directory == directory; }))
            << directory << " is not listed in ThirdPartyComponents()";
    }
}

TEST(ThirdPartyComponentsTest, ListsQtAndProtobufWithTheirBuildVersions) {
    const auto& components = ThirdPartyComponents();
    const auto qt = std::find_if(components.begin(), components.end(), [](const auto& component) { return component.name == "Qt"; });
    ASSERT_NE(qt, components.end());
    EXPECT_EQ(qt->license, "LGPL-3.0-only");
    EXPECT_FALSE(QtSourceArchiveUrl(qt->version).empty()) << qt->version;
    EXPECT_TRUE(std::any_of(components.begin(), components.end(), [](const auto& component) { return component.name == "Protocol Buffers"; }));
}

TEST(QtSourceArchiveUrlTest, PointsToTheArchiveOfTheRelease) {
    EXPECT_EQ(QtSourceArchiveUrl("6.12.0"), "https://download.qt.io/archive/qt/6.12/6.12.0/single/");
    EXPECT_EQ(QtSourceArchiveUrl("6.8.10"), "https://download.qt.io/archive/qt/6.8/6.8.10/single/");
}

TEST(QtSourceArchiveUrlTest, RejectsMalformedVersions) {
    EXPECT_EQ(QtSourceArchiveUrl(""), "");
    EXPECT_EQ(QtSourceArchiveUrl("6.12"), "");
    EXPECT_EQ(QtSourceArchiveUrl("6..0"), "");
    EXPECT_EQ(QtSourceArchiveUrl("6.12.0-beta1"), "");
    EXPECT_EQ(QtSourceArchiveUrl("6.12.0.1"), "");
    EXPECT_EQ(QtSourceArchiveUrl("../6.12.0"), "");
}

}  // namespace
}  // namespace vecosim::about
