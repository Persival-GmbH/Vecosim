// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/model_directory.h"

#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "support/temp_directory.h"

namespace vecosim::ssp {
namespace {

SsdParameter PathParameter(const std::string& name, const std::filesystem::path& value) { return SsdParameter {name, ParameterType::kString, value.generic_u8string(), true}; }

SsdDocument DocumentWith(std::vector<SsdParameter> parameters) {
    SsdDocument document;
    SsdComponent component;
    component.name = "scenario";
    component.parameters = std::move(parameters);
    document.components.push_back(component);
    return document;
}

TEST(ModelDirectoryTest, UsesTheFolderOfTheProducersOnlyPathParameter) {
    const test::TempDirectory folder;
    const std::filesystem::path scenario = folder.Path() / "scenarios" / "highway.xosc";
    const SsdDocument document = DocumentWith({SsdParameter {"speed", ParameterType::kReal, "3", false}, PathParameter("scenario_file", scenario)});

    EXPECT_EQ(ModelBaseDirectory(document, "scenario", "/systems"), scenario.parent_path());
}

TEST(ModelDirectoryTest, UsesAPathParameterThatNamesAFolderItself) {
    const test::TempDirectory folder;
    const SsdDocument document = DocumentWith({PathParameter("asset_folder", folder.Path())});

    EXPECT_EQ(ModelBaseDirectory(document, "scenario", "/systems"), folder.Path());
}

TEST(ModelDirectoryTest, FallsBackToTheSsdFolder) {
    const std::filesystem::path ssd_directory("/systems");
    EXPECT_EQ(ModelBaseDirectory(DocumentWith({}), "scenario", ssd_directory), ssd_directory);
    EXPECT_EQ(ModelBaseDirectory(DocumentWith({PathParameter("a", "/x/a.xosc"), PathParameter("b", "/y/b.xosc")}), "scenario", ssd_directory), ssd_directory);
    EXPECT_EQ(ModelBaseDirectory(DocumentWith({PathParameter("a", "/x/a.xosc")}), "other", ssd_directory), ssd_directory);
    EXPECT_EQ(ModelBaseDirectory(DocumentWith({SsdParameter {"name", ParameterType::kString, "/x/a.xosc", false}}), "scenario", ssd_directory), ssd_directory);
}

}  // namespace
}  // namespace vecosim::ssp
