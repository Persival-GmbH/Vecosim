// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/third_party_notices.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "about/bundled_sensor_models.h"
#include "about/third_party_components.h"

namespace vecosim::about {
namespace {

const std::vector<ThirdPartyComponent> kComponents {
    {"Library A", "1.2.3", "MIT", "Doing A.", "https://a.example", {"licenses/a.txt"}, "lib/a"},
    {"Asset B", "2024", "CC0-1.0", "Showing B.", "", {"licenses/b.txt", "LICENSE"}, ""},
};

TEST(ThirdPartyNoticesTest, NamesVecosimVersionAndLicense) {
    const std::string text = FormatThirdPartyNotices(kComponents, "0.5.0", "6.12.0");
    EXPECT_EQ(text.rfind("Vecosim 0.5.0: third-party notices\n", 0), 0U);
    EXPECT_NE(text.find("Mozilla Public License 2.0 (LICENSE)"), std::string::npos);
}

TEST(ThirdPartyNoticesTest, ListsEveryComponentWithItsDetails) {
    const std::string text = FormatThirdPartyNotices(kComponents, "0.5.0", "6.12.0");
    EXPECT_NE(text.find("Library A 1.2.3\n  License: MIT\n  Purpose: Doing A.\n  Homepage: https://a.example\n  License text: licenses/a.txt\n"), std::string::npos);
    EXPECT_NE(text.find("Asset B 2024\n  License: CC0-1.0\n  Purpose: Showing B.\n  License text: licenses/b.txt LICENSE\n"), std::string::npos);
}

TEST(ThirdPartyNoticesTest, OffersTheQtSourceCode) {
    const std::string text = FormatThirdPartyNotices(kComponents, "0.5.0", "6.12.0");
    EXPECT_NE(text.find("Qt 6.12.0 is used under the GNU Lesser General Public License v3"), std::string::npos);
    EXPECT_NE(text.find("The complete source code of Qt 6.12.0 is available at https://download.qt.io/archive/qt/6.12/6.12.0/single/"), std::string::npos);
    EXPECT_NE(text.find(kQtThirdPartyNoticesFile), std::string::npos);
    EXPECT_NE(text.find(kQtSbomDirectory), std::string::npos);
}

TEST(ThirdPartyNoticesTest, OmitsTheSourceAddressForAMalformedQtVersion) {
    const std::string text = FormatThirdPartyNotices(kComponents, "0.5.0", "unknown");
    EXPECT_EQ(text.find("source code of Qt"), std::string::npos);
}

TEST(ThirdPartyNoticesTest, ListsAllShippedComponents) {
    const std::string text = FormatThirdPartyNotices(ThirdPartyComponents(), "0.5.0", "6.12.0");
    for (const auto& component : ThirdPartyComponents()) {
        EXPECT_NE(text.find(component.name + ' ' + component.version + '\n'), std::string::npos) << component.name;
    }
}

TEST(ThirdPartyNoticesTest, ListsTheBundledSensorModelsWithTheirInstalledLicenses) {
    const std::string text = FormatBundledSensorModelNotices(BundledSensorModels());

    EXPECT_NE(text.find("Bundled sensor models"), std::string::npos);
    EXPECT_NE(text.find("Lidar 32 layer "), std::string::npos);
    EXPECT_NE(text.find("  License: LicenseRef-Persival-lidar-32layer\n"), std::string::npos);
    EXPECT_NE(text.find("  License text: licenses/lidar_32layer_LICENSE.md\n"), std::string::npos);
}

TEST(ThirdPartyNoticesTest, HasNoSensorModelSectionWithoutModels) { EXPECT_TRUE(FormatBundledSensorModelNotices({}).empty()); }

TEST(ThirdPartyNoticesTest, NamesTheInstalledLicenseAfterTheModelsFolder) {
    const ThirdPartyComponent model {"Radar", "1.0", "LicenseRef-x", "Radar.", "", {"bundled/radar_4d/LICENSE.md"}, "bundled/radar_4d"};

    EXPECT_EQ(InstalledSensorModelLicenseFile(model), "licenses/radar_4d_LICENSE.md");
}

}  // namespace
}  // namespace vecosim::about
