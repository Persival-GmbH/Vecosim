// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/open_material_registry.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "support/temp_directory.h"

namespace vecosim::assets {
namespace {

using nlohmann::json;

/// A material of the test models: glTF material name, UUID and the state of its material file.
struct TestMaterial {
    std::string name;
    std::string uuid;
    std::string status = "valid";  ///< "valid", "invalid" (file does not exist) or "unknown_version".
};

tinygltf::Model GltfWithMaterials(const std::vector<std::string>& names) {
    tinygltf::Model model;
    for (const auto& name : names) {
        tinygltf::Material material;
        material.name = name;
        model.materials.push_back(material);
    }
    return model;
}

float FloatFromBits(const std::uint32_t bits) {
    float value = 0.0F;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

class OpenMaterialRegistryTest : public ::testing::Test {
   protected:
    /// The material files of a model without their stamps.
    static std::vector<std::filesystem::path> Files(const OpenMaterialAssignments& model) {
        std::vector<std::filesystem::path> files;
        files.reserve(model.material_files.size());
        for (const auto& stamped : model.material_files) {
            files.push_back(stamped.file);
        }
        return files;
    }

    /// Writes one material file per valid material and returns the mapping that maps all materials.
    MaterialMappingFile WriteMapping(const std::vector<TestMaterial>& materials) const {
        const json example = json::parse(std::ifstream(test::AssetTestDataDirectory() / "xoma" / "material_files" / "example_material.xomp"));
        MaterialMappingFile mapping;
        for (const auto& material : materials) {
            if (material.status == "invalid") {
                mapping.material_mapping.push_back({material.name, "invalid_material_file.xomp", ""});
                continue;
            }
            json content = example;
            content["metadata"]["uuid"] = material.uuid;
            if (material.status == "unknown_version") {
                content["metadata"]["openMaterial3dVersion"] = "99.0.0";
            }
            const std::string file = "materials/" + material.name + "_material_file.xomp";
            test::WriteTextFile(directory_.Path() / file, content.dump());
            mapping.material_mapping.push_back({material.name, file, ""});
        }
        return mapping;
    }

    [[nodiscard]] std::filesystem::path MappingFile() const { return directory_.Path() / "mapping.xomm"; }

    test::TempDirectory directory_;
    std::shared_ptr<OpenMaterialProblemCollector> problems_ = std::make_shared<OpenMaterialProblemCollector>();
    OpenMaterialRegistry registry_ {problems_};
};

const TestMaterial kPlastic {"Plastic", "c1f4b4a3-9e81-47d7-a69e-05fbddee3281"};
const TestMaterial kPlastic2 {"Plastic_2", "c1f4b4a3-9e81-47d7-a69e-05fbddee3281"};  // same UUID as plastic
const TestMaterial kMetal {"Metal", "c1f4b4a3-9e81-47d7-a69e-05fbddee3282"};
const TestMaterial kWood {"Wood", "c1f4b4a3-9e81-47d7-a69e-05fbddee3283"};
const TestMaterial kGlass {"Glass", "c1f4b4a3-9e81-47d7-a69e-05fbddee3284", "invalid"};

TEST_F(OpenMaterialRegistryTest, DeterminesTheExistenceOfEveryMaterial) {
    const auto mapping = WriteMapping({kPlastic, kPlastic2, kMetal, kWood, kGlass});

    const auto model_1 = registry_.Resolve(GltfWithMaterials({kPlastic.name, kMetal.name}), mapping, MappingFile());
    const auto model_2 = registry_.Resolve(GltfWithMaterials({kMetal.name, kWood.name, "Paper"}), mapping, MappingFile());
    const auto model_3 = registry_.Resolve(GltfWithMaterials({kPlastic.name, kWood.name, "Paper", kGlass.name, kPlastic2.name}), mapping, MappingFile());

    ASSERT_EQ(model_1.materials.size(), 2U);
    EXPECT_EQ(model_1.materials[0].existence, OpenMaterialExistence::kValid);  // plastic
    EXPECT_EQ(model_1.materials[1].existence, OpenMaterialExistence::kValid);  // metal
    EXPECT_FALSE(model_1.incomplete);
    ASSERT_EQ(model_2.materials.size(), 3U);
    EXPECT_EQ(model_2.materials[0].existence, OpenMaterialExistence::kValid);    // metal
    EXPECT_EQ(model_2.materials[1].existence, OpenMaterialExistence::kValid);    // wood
    EXPECT_EQ(model_2.materials[2].existence, OpenMaterialExistence::kMissing);  // paper
    EXPECT_TRUE(model_2.incomplete);
    ASSERT_EQ(model_3.materials.size(), 5U);
    EXPECT_EQ(model_3.materials[0].existence, OpenMaterialExistence::kValid);    // plastic
    EXPECT_EQ(model_3.materials[2].existence, OpenMaterialExistence::kMissing);  // paper
    EXPECT_EQ(model_3.materials[3].existence, OpenMaterialExistence::kInvalid);  // glass
    EXPECT_EQ(model_3.materials[4].existence, OpenMaterialExistence::kValid);    // plastic 2
    EXPECT_TRUE(model_3.incomplete);
}

TEST_F(OpenMaterialRegistryTest, WithoutMappingAllMaterialsAreMissing) {
    const auto model = registry_.Resolve(GltfWithMaterials({"Stone", "Leather"}), std::nullopt, {});

    ASSERT_EQ(model.materials.size(), 2U);
    for (const auto& material : model.materials) {
        EXPECT_EQ(material.existence, OpenMaterialExistence::kMissing);
        EXPECT_EQ(material.id_color, kMissingOpenMaterialIdColor);
        EXPECT_EQ(material.material, nullptr);
    }
    EXPECT_TRUE(model.incomplete);
}

TEST_F(OpenMaterialRegistryTest, WithoutMappingAModelWithoutMaterialsIsIncomplete) {
    EXPECT_TRUE(registry_.Resolve(tinygltf::Model {}, std::nullopt, {}).incomplete);
    EXPECT_FALSE(registry_.Resolve(tinygltf::Model {}, MaterialMappingFile {}, MappingFile()).incomplete);
}

TEST_F(OpenMaterialRegistryTest, IdColorsFollowTheUuid) {
    const auto mapping = WriteMapping({kPlastic, kPlastic2, kMetal, kGlass});

    const auto model = registry_.Resolve(GltfWithMaterials({kPlastic.name, kPlastic2.name, kMetal.name, "Paper", kGlass.name}), mapping, MappingFile());

    // Plastic and plastic 2 have the same UUID, hence the same color and the same material document.
    EXPECT_EQ(model.materials[0].id_color, model.materials[1].id_color);
    EXPECT_EQ(model.materials[0].material, model.materials[1].material);
    EXPECT_EQ(model.materials[0].id_color, HashUuidToColor(kPlastic.uuid));
    EXPECT_NE(model.materials[0].id_color, model.materials[2].id_color);
    // Paper has no material file: red; glass has an invalid one: green.
    EXPECT_EQ(model.materials[3].id_color, kMissingOpenMaterialIdColor);
    EXPECT_EQ(model.materials[4].id_color, kInvalidOpenMaterialIdColor);
}

TEST_F(OpenMaterialRegistryTest, InvalidMaterialFilesAreCollectedOnce) {
    const auto mapping = WriteMapping({kGlass});

    registry_.Resolve(GltfWithMaterials({kGlass.name}), mapping, MappingFile());
    registry_.Resolve(GltfWithMaterials({kGlass.name}), mapping, MappingFile());

    const auto summaries = problems_->TakeSummaries({});
    ASSERT_EQ(summaries.size(), 1U);
    EXPECT_EQ(summaries[0].severity, report::Severity::kWarning);
    const std::string file = (directory_.Path() / "invalid_material_file.xomp").lexically_normal().u8string();
    EXPECT_NE(summaries[0].message.find(file), std::string::npos) << summaries[0].message;
    EXPECT_EQ(summaries[0].message.find(file), summaries[0].message.rfind(file)) << "listed once";
}

TEST_F(OpenMaterialRegistryTest, MaterialWithUnknownVersionIsValidAndNoticed) {
    const TestMaterial unknown_version {"UnknownVersionMaterial", "c1f4b4a3-9e81-47d7-a69e-05fbddee3299", "unknown_version"};
    const auto mapping = WriteMapping({unknown_version});

    const auto model = registry_.Resolve(GltfWithMaterials({unknown_version.name}), mapping, MappingFile());

    ASSERT_EQ(model.materials.size(), 1U);
    EXPECT_EQ(model.materials[0].existence, OpenMaterialExistence::kValid);
    ASSERT_NE(model.materials[0].material, nullptr);
    EXPECT_EQ(ExtractMetadataString(*model.materials[0].material, "uuid"), unknown_version.uuid);
    const auto summaries = problems_->TakeSummaries({});
    ASSERT_EQ(summaries.size(), 1U);
    EXPECT_EQ(summaries[0].severity, report::Severity::kInfo);
    EXPECT_NE(summaries[0].message.find("99.0.0"), std::string::npos) << summaries[0].message;
}

TEST_F(OpenMaterialRegistryTest, AbsoluteMaterialPathsAreKept) {
    auto mapping = WriteMapping({kMetal});
    mapping.material_mapping[0].material_file_path = (directory_.Path() / mapping.material_mapping[0].material_file_path).u8string();

    const auto model = registry_.Resolve(GltfWithMaterials({kMetal.name}), mapping, std::filesystem::path("/elsewhere/mapping.xomm"));

    EXPECT_EQ(model.materials[0].existence, OpenMaterialExistence::kValid);
}

TEST_F(OpenMaterialRegistryTest, ConcurrentResolvesShareTheMaterials) {
    const auto mapping = WriteMapping({kPlastic, kMetal, kGlass});
    const auto gltf = GltfWithMaterials({kPlastic.name, kMetal.name, kGlass.name});
    std::vector<OpenMaterialAssignments> results(8);
    std::vector<std::thread> threads;
    threads.reserve(results.size());
    for (auto& result : results) {
        threads.emplace_back([&] { result = registry_.Resolve(gltf, mapping, MappingFile()); });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    for (const auto& result : results) {
        ASSERT_EQ(result.materials.size(), 3U);
        EXPECT_EQ(result.materials[0].material, results[0].materials[0].material);
        EXPECT_EQ(result.materials[2].existence, OpenMaterialExistence::kInvalid);
    }
    EXPECT_EQ(problems_->TakeSummaries({}).size(), 1U);
}

TEST_F(OpenMaterialRegistryTest, RequiresAProblemCollector) { EXPECT_THROW(OpenMaterialRegistry(nullptr), std::invalid_argument); }

TEST(OpenMaterialStatusTest, ExtractsMetadataStrings) {
    EXPECT_EQ(ExtractMetadataString(std::nullopt, "uuid"), "");
    const json material = {{"metadata", {{"uuid", "some-uuid"}, {"name", "some-name"}}}};
    EXPECT_EQ(ExtractMetadataString(material, "uuid"), "some-uuid");
    EXPECT_EQ(ExtractMetadataString(material, "name"), "some-name");
    EXPECT_EQ(ExtractMetadataString(material, "missing_field"), "");
    // An empty object (the "exists but invalid" sentinel) has no metadata at all.
    EXPECT_EQ(ExtractMetadataString(json::object(), "uuid"), "");
}

TEST(OpenMaterialStatusTest, DeterminesTheExistenceStatus) {
    EXPECT_EQ(DetermineExistenceStatus(std::nullopt), OpenMaterialExistence::kMissing);
    EXPECT_EQ(DetermineExistenceStatus(json {{"metadata", {{"uuid", "some-uuid"}}}}), OpenMaterialExistence::kValid);
    EXPECT_EQ(DetermineExistenceStatus(json::object()), OpenMaterialExistence::kInvalid);
    EXPECT_EQ(DetermineExistenceStatus(json {{"metadata", {{"uuid", ""}}}}), OpenMaterialExistence::kInvalid);
}

TEST(OpenMaterialStatusTest, ExistenceValuesMatchTheShader) {
    EXPECT_EQ(static_cast<int>(OpenMaterialExistence::kMissing), 0);
    EXPECT_EQ(static_cast<int>(OpenMaterialExistence::kValid), 1);
    EXPECT_EQ(static_cast<int>(OpenMaterialExistence::kInvalid), 2);
}

TEST(OpenMaterialStatusTest, IdColorOfMissingInvalidAndValidMaterials) {
    EXPECT_EQ(OpenMaterialIdColor(std::nullopt), glm::vec3(1.0F, 0.0F, 0.0F));
    EXPECT_EQ(OpenMaterialIdColor(json::object()), glm::vec3(0.0F, 1.0F, 0.0F));
    EXPECT_EQ(OpenMaterialIdColor(json {{"metadata", {{"uuid", "some-uuid"}}}}), HashUuidToColor("some-uuid"));
}

TEST(OpenMaterialStatusTest, HashUuidToColorIsBitExact) {
    // Reference values of the hash, as IEEE-754 bit patterns of 1 + color.
    EXPECT_EQ(HashUuidToColor("c1f4b4a3-9e81-47d7-a69e-05fbddee3281"),
              glm::vec3(FloatFromBits(0x3feee567U) - 1.0F, FloatFromBits(0x3fbae3f6U) - 1.0F, FloatFromBits(0x3f90aa06U) - 1.0F));
    EXPECT_EQ(HashUuidToColor("fe7d7070-50e5-45f1-9f26-58ecacb6ac5e"),
              glm::vec3(FloatFromBits(0x3ff6630bU) - 1.0F, FloatFromBits(0x3febb1c0U) - 1.0F, FloatFromBits(0x3f9bdc7aU) - 1.0F));
    EXPECT_EQ(HashUuidToColor(""), glm::vec3(FloatFromBits(0x3fbe33a6U) - 1.0F, FloatFromBits(0x3ffdc1d7U) - 1.0F, FloatFromBits(0x3f96c5e5U) - 1.0F));
}

TEST(OpenMaterialStatusTest, HashColorsAreInTheUnitRange) {
    for (const std::string uuid : {"a", "b", "c1f4b4a3-9e81-47d7-a69e-05fbddee3282", "807db46a-3965-4e5d-83d4-3ddebad07dc3"}) {
        const glm::vec3 color = HashUuidToColor(uuid);
        for (int channel = 0; channel < 3; ++channel) {
            EXPECT_GE(color[channel], 0.0F);
            EXPECT_LT(color[channel], 1.0F);
        }
    }
}

TEST_F(OpenMaterialRegistryTest, ListsTheMaterialFilesOfAModelAndWhetherOneHasProblems) {
    const auto mapping = WriteMapping({kPlastic, kPlastic2, kMetal});

    const auto model = registry_.Resolve(GltfWithMaterials({kPlastic.name, kMetal.name, kPlastic.name, "Unmapped"}), mapping, MappingFile());

    const std::vector<std::filesystem::path> expected {(directory_.Path() / "materials" / "Plastic_material_file.xomp").lexically_normal(),
                                                       (directory_.Path() / "materials" / "Metal_material_file.xomp").lexically_normal()};
    EXPECT_EQ(Files(model), expected);
    EXPECT_TRUE(model.material_files[0].stamp.exists);
    EXPECT_FALSE(model.file_problems) << "an unmapped material is not a problem of a file";
}

TEST_F(OpenMaterialRegistryTest, AMaterialSharedByUuidListsTheFileItsDocumentCameFrom) {
    const auto mapping = WriteMapping({kPlastic, kPlastic2});
    registry_.Resolve(GltfWithMaterials({kPlastic.name}), mapping, MappingFile());

    const auto model = registry_.Resolve(GltfWithMaterials({kPlastic2.name}), mapping, MappingFile());

    const std::vector<std::filesystem::path> expected {(directory_.Path() / "materials" / "Plastic_2_material_file.xomp").lexically_normal(),
                                                       (directory_.Path() / "materials" / "Plastic_material_file.xomp").lexically_normal()};
    EXPECT_EQ(Files(model), expected);
}

TEST_F(OpenMaterialRegistryTest, StampsMaterialFilesBeforeReadingThem) {
    const auto mapping = WriteMapping({kMetal});
    int reads = 0;
    OpenMaterialRegistry registry(problems_, [&reads](const std::filesystem::path& /*file*/) { return FileStamp {true, 7, ++reads}; });

    const auto first = registry.Resolve(GltfWithMaterials({kMetal.name}), mapping, MappingFile());
    const auto cached = registry.Resolve(GltfWithMaterials({kMetal.name}), mapping, MappingFile());

    ASSERT_EQ(cached.material_files.size(), 1U);
    EXPECT_EQ(cached.material_files[0].stamp, (FileStamp {true, 7, 1})) << "the stamp of the content that was read, not a new one";
    EXPECT_EQ(reads, 1);
    EXPECT_THROW(OpenMaterialRegistry(problems_, FileStampReader {}), std::invalid_argument);
}

TEST_F(OpenMaterialRegistryTest, InvalidOrUnknownVersionMaterialFilesAreProblems) {
    const TestMaterial unknown_version {"UnknownVersionMaterial", "c1f4b4a3-9e81-47d7-a69e-05fbddee3299", "unknown_version"};
    const auto mapping = WriteMapping({kGlass, unknown_version, kMetal});

    EXPECT_TRUE(registry_.Resolve(GltfWithMaterials({kGlass.name}), mapping, MappingFile()).file_problems);
    EXPECT_TRUE(registry_.Resolve(GltfWithMaterials({kGlass.name}), mapping, MappingFile()).file_problems) << "also when the file is cached";
    EXPECT_TRUE(registry_.Resolve(GltfWithMaterials({unknown_version.name}), mapping, MappingFile()).file_problems);
    EXPECT_FALSE(registry_.Resolve(GltfWithMaterials({kMetal.name}), mapping, MappingFile()).file_problems);
}

TEST_F(OpenMaterialRegistryTest, ClearedMaterialFilesAreLoadedAgain) {
    auto mapping = WriteMapping({kMetal});
    const auto before = registry_.Resolve(GltfWithMaterials({kMetal.name}), mapping, MappingFile());
    // The file becomes invalid on disk; the cached material is used until the registry is cleared.
    test::WriteTextFile(directory_.Path() / mapping.material_mapping[0].material_file_path, "{ not json");
    EXPECT_EQ(registry_.Resolve(GltfWithMaterials({kMetal.name}), mapping, MappingFile()).materials[0].existence, OpenMaterialExistence::kValid);

    registry_.Clear();
    const auto after = registry_.Resolve(GltfWithMaterials({kMetal.name}), mapping, MappingFile());

    EXPECT_EQ(after.materials[0].existence, OpenMaterialExistence::kInvalid);
    EXPECT_EQ(before.materials[0].existence, OpenMaterialExistence::kValid) << "resolved assignments keep their materials";
    EXPECT_EQ(problems_->TakeSummaries({}).size(), 1U);
}

}  // namespace
}  // namespace vecosim::assets
