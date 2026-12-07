// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/bundled_sensor_models.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include <gtest/gtest.h>

#include "about/third_party_components.h"

namespace vecosim::about {
namespace {

const std::filesystem::path kSourceDirectory = std::filesystem::u8path(VECOSIM_SOURCE_DIR);

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

TEST(BundledSensorModelsTest, ListsTheLidarWithItsOwnLicense) {
    // The lidar's license is shipped unchanged and shown in the About dialog.
    const auto& models = BundledSensorModels();

    ASSERT_EQ(models.size(), 1U);
    const ThirdPartyComponent& lidar = models.front();
    EXPECT_EQ(lidar.name, "Lidar 32 layer");
    EXPECT_EQ(lidar.version, "0.6.0");
    EXPECT_EQ(lidar.license.rfind("LicenseRef-", 0), 0U);
    EXPECT_NE(lidar.purpose.find("NVIDIA"), std::string::npos);
    EXPECT_EQ(lidar.source_directory, "bundled/lidar_32layer");
    ASSERT_EQ(lidar.license_files.size(), 1U);
    const std::string license = ReadFile(kSourceDirectory / std::filesystem::u8path(lidar.license_files.front()));
    EXPECT_EQ(license.rfind("# License for the Lidar 32 Layer Sensor Model FMU", 0), 0U);
}

TEST(BundledSensorModelsTest, EveryModelHasItsFmuInItsSourceFolder) {
    for (const auto& model : BundledSensorModels()) {
        SCOPED_TRACE(model.name);
        const std::filesystem::path folder = kSourceDirectory / std::filesystem::u8path(model.source_directory);
        std::error_code error;
        bool has_fmu = false;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
            has_fmu = has_fmu || entry.path().extension() == ".fmu";
        }
        EXPECT_FALSE(error) << error.message();
        EXPECT_TRUE(has_fmu) << folder.u8string();
    }
}

TEST(BundledSensorModelsTest, AreNoThirdPartyComponents) {
    for (const auto& model : BundledSensorModels()) {
        for (const auto& component : ThirdPartyComponents()) {
            EXPECT_NE(component.name, model.name);
        }
    }
}

}  // namespace
}  // namespace vecosim::about
