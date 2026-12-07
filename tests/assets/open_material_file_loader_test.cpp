// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/open_material_file_loader.h"

#include <fstream>
#include <functional>
#include <string>

#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "support/temp_directory.h"

namespace vecosim::assets {
namespace {

using nlohmann::json;

class OpenMaterialFileLoaderTest : public ::testing::Test {
   protected:
    [[nodiscard]] std::filesystem::path WriteAssetFile(const json& content) const { return test::WriteTextFile(directory_.Path() / "output.xoma", content.dump()); }

    static std::filesystem::path DataFile(const std::string& relative_path) { return test::AssetTestDataDirectory() / "xoma" / relative_path; }

    test::TempDirectory directory_;
};

void ExpectError(const std::function<void()>& load, const OpenMaterialError::Code code, const std::filesystem::path& path) {
    try {
        load();
        FAIL() << "No error for " << path;
    } catch (const OpenMaterialError& error) {
        EXPECT_EQ(error.ErrorCode(), code) << error.what();
        EXPECT_EQ(error.Path(), path);
    }
}

TEST_F(OpenMaterialFileLoaderTest, LoadsAssetFile) {
    auto content = test::ValidAssetJson();
    test::AddVehicleClassData(content);

    const AssetFile asset = LoadAssetFile(WriteAssetFile(content));

    EXPECT_EQ(asset.metadata.base.name, "example_asset");
    EXPECT_EQ(asset.metadata.base.uuid, "87769375-a510-9c68-9af8-cc3ad3dd8349");
    EXPECT_EQ(asset.metadata.base.open_material_version, "1.0.0");
    EXPECT_EQ(asset.metadata.base.creation_date, "20240703T101728Z");
    EXPECT_FALSE(asset.metadata.base.description.has_value());
    EXPECT_EQ(asset.metadata.bounding_box.x.first, -1);
    EXPECT_EQ(asset.metadata.bounding_box.x.second, 1);
    EXPECT_EQ(asset.metadata.bounding_box.z.second, 3);
    EXPECT_EQ(asset.metadata.triangle_count, 100000);
    ASSERT_TRUE(asset.metadata.vehicle_class_data.has_value());
    EXPECT_EQ(asset.metadata.vehicle_class_data->vehicle_category, "car");
    EXPECT_EQ(asset.metadata.vehicle_class_data->performance.max_speed, 200);
    EXPECT_EQ(asset.metadata.vehicle_class_data->performance.max_acceleration, 300);
    EXPECT_EQ(asset.metadata.vehicle_class_data->performance.max_deceleration, 100);
    EXPECT_EQ(asset.metadata.vehicle_class_data->axles.front_axle.max_steering, 0.175);
    EXPECT_EQ(asset.metadata.vehicle_class_data->axles.rear_axle.wheel_diameter, 0.661);
    ASSERT_EQ(asset.metadata.vehicle_class_data->axles.additional_axles.size(), 1U);
    EXPECT_EQ(asset.metadata.vehicle_class_data->axles.additional_axles[0].track_width, 1.318);
    ASSERT_EQ(asset.material_texture_assignments.size(), 1U);
    EXPECT_EQ(asset.material_texture_assignments[0].material_name, "Material_Cube");
    EXPECT_EQ(asset.material_texture_assignments[0].texture_file_path, "checker_xom.png");
    EXPECT_EQ(asset.material_mapping_uri, "example_mapping.xomm");
}

TEST_F(OpenMaterialFileLoaderTest, KeepsTheValidatedDocument) {
    const AssetFile asset = LoadAssetFile(WriteAssetFile(test::ValidAssetJson()));

    EXPECT_EQ(asset.document["metadata"]["name"], "example_asset");
    EXPECT_EQ(asset.document["materialMappingUri"], "example_mapping.xomm");
}

TEST_F(OpenMaterialFileLoaderTest, AssetWithoutVehicleClassData) {
    const AssetFile asset = LoadAssetFile(WriteAssetFile(test::ValidAssetJson()));

    EXPECT_FALSE(asset.metadata.vehicle_class_data.has_value());
}

TEST_F(OpenMaterialFileLoaderTest, AssetFileErrors) {
    const auto missing = directory_.Path() / "nonexistent.xoma";
    ExpectError([&] { LoadAssetFile(missing); }, OpenMaterialError::Code::kOpenFailed, missing);
    for (const auto& [file, code] : {
             std::pair {"invalid_parsed.xoma", OpenMaterialError::Code::kParseFailed},
             std::pair {"invalid_schema.xoma", OpenMaterialError::Code::kInvalidSchema},
         }) {
        const auto path = DataFile(std::string("asset_files/") + file);
        ExpectError([&] { LoadAssetFile(path); }, code, path);
    }
}

TEST_F(OpenMaterialFileLoaderTest, SchemaErrorNamesTheVersionAndTheViolation) {
    auto content = test::ValidAssetJson();
    content["metadata"].erase("boundingBox");
    const auto path = WriteAssetFile(content);

    try {
        LoadAssetFile(path);
        FAIL() << "No schema error";
    } catch (const OpenMaterialError& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("OpenMATERIAL 3D 1.0.0 schema"), std::string::npos) << message;
        EXPECT_NE(message.find("/metadata"), std::string::npos) << message;
        EXPECT_NE(message.find("boundingBox"), std::string::npos) << message;
    }
}

TEST_F(OpenMaterialFileLoaderTest, LoadsVersion110AssetWithoutAssetType) {
    // OpenMATERIAL 3D 1.1 no longer requires assetType.
    auto content = test::ValidAssetJson();
    content["metadata"]["openMaterial3dVersion"] = "1.1.0";
    content["metadata"].erase("assetType");

    const AssetFile asset = LoadAssetFile(WriteAssetFile(content));

    EXPECT_EQ(asset.metadata.base.open_material_version, "1.1.0");
    EXPECT_EQ(asset.metadata.asset_type, "");
    EXPECT_FALSE(asset.unknown_version.has_value());
}

TEST_F(OpenMaterialFileLoaderTest, LoadsTheOfficialVersion110Examples) {
    // Lights, emissive light mapping and external asset references are new in 1.1.
    for (const char* file : {"vehicle_example.xoma", "traffic_light_example.xoma", "external_reference_example.xoma"}) {
        const AssetFile asset = LoadAssetFile(DataFile(std::string("v1_1_0/") + file));
        EXPECT_EQ(asset.metadata.base.open_material_version, "1.1.0") << file;
        EXPECT_FALSE(asset.unknown_version.has_value()) << file;
    }
    // The release's mapping example still states version 1.0.0.
    const MaterialMappingFile mapping = LoadMaterialMappingFile(DataFile("v1_1_0/example_mapping.xomm"));
    EXPECT_EQ(mapping.metadata.base.open_material_version, "1.0.0");
    EXPECT_FALSE(mapping.material_mapping.empty());
}

TEST_F(OpenMaterialFileLoaderTest, FilePathsAreAcceptedAsUriReferences) {
    // OpenMATERIAL 3D 1.1 declares its file paths as uri-reference, but only recommends Unix-style paths.
    json content = json::parse(std::ifstream(DataFile("v1_1_0/external_reference_example.xoma")));
    auto& uri = content["externalAssetReferences"][0]["externalAssetUri"];
    for (const char* path : {"../environments/german highway.xoma", R"(C:\Models\highway.xoma)", "/opt/models/highway.xoma"}) {
        uri = path;
        EXPECT_NO_THROW(LoadAssetFile(WriteAssetFile(content))) << path;
    }

    uri = "line\nbreak.xoma";
    const auto path = WriteAssetFile(content);
    ExpectError([&] { LoadAssetFile(path); }, OpenMaterialError::Code::kInvalidSchema, path);
}

TEST_F(OpenMaterialFileLoaderTest, KnownVersionIsValidatedAgainstItsOwnSchema) {
    // Without assetType, a 1.0.0 file violates its schema, although the 1.1.0 schema would accept it.
    auto content = test::ValidAssetJson();
    content["metadata"].erase("assetType");
    const auto path = WriteAssetFile(content);

    try {
        LoadAssetFile(path);
        FAIL() << "No schema error";
    } catch (const OpenMaterialError& error) {
        EXPECT_EQ(error.ErrorCode(), OpenMaterialError::Code::kInvalidSchema);
        const std::string message = error.what();
        EXPECT_NE(message.find("OpenMATERIAL 3D 1.0.0 schema"), std::string::npos) << message;
        EXPECT_NE(message.find("assetType"), std::string::npos) << message;
    }
}

TEST_F(OpenMaterialFileLoaderTest, Version110SchemaErrorNamesThatVersion) {
    auto content = test::ValidAssetJson();
    content["metadata"]["openMaterial3dVersion"] = "1.1.0";
    content["metadata"]["triangleCount"] = "many";
    const auto path = WriteAssetFile(content);

    try {
        LoadAssetFile(path);
        FAIL() << "No schema error";
    } catch (const OpenMaterialError& error) {
        EXPECT_NE(std::string(error.what()).find("OpenMATERIAL 3D 1.1.0 schema"), std::string::npos) << error.what();
    }
}

TEST_F(OpenMaterialFileLoaderTest, AssetOfAnUnknownVersionIsRead) {
    const AssetFile asset = LoadAssetFile(DataFile("asset_files/unknown_openmaterial_version.xoma"));

    ASSERT_TRUE(asset.unknown_version.has_value());
    EXPECT_EQ(asset.unknown_version->version, "15.0.0");
    EXPECT_EQ(asset.metadata.base.open_material_version, "15.0.0");
}

TEST_F(OpenMaterialFileLoaderTest, UnknownVersionThatTheNewestSchemaAcceptsHasNoSchemaProblems) {
    auto content = test::ValidAssetJson();
    content["metadata"]["openMaterial3dVersion"] = "1.2.0";
    content["lightingFeatureOfAFutureVersion"] = json::object();

    const AssetFile asset = LoadAssetFile(WriteAssetFile(content));

    ASSERT_TRUE(asset.unknown_version.has_value());
    EXPECT_EQ(asset.unknown_version->version, "1.2.0");
    EXPECT_EQ(asset.unknown_version->schema_problems, "");
    EXPECT_EQ(asset.metadata.bounding_box.z.second, 3);
}

TEST_F(OpenMaterialFileLoaderTest, UnknownVersionKeepsTheViolationOfTheNewestSchema) {
    // A future version may drop a field the newest known schema requires; Vecosim does not need it.
    auto content = test::ValidAssetJson();
    content["metadata"]["openMaterial3dVersion"] = "2.0.0";
    content["metadata"].erase("objectClass");

    const AssetFile asset = LoadAssetFile(WriteAssetFile(content));

    ASSERT_TRUE(asset.unknown_version.has_value());
    EXPECT_NE(asset.unknown_version->schema_problems.find("objectClass"), std::string::npos) << asset.unknown_version->schema_problems;
    EXPECT_EQ(asset.metadata.object_class, "");
}

TEST_F(OpenMaterialFileLoaderTest, UnknownVersionWithoutWhatVecosimNeedsIsRejected) {
    auto content = test::ValidAssetJson();
    content["metadata"]["openMaterial3dVersion"] = "2.0.0";
    content["metadata"].erase("boundingBox");
    const auto path = WriteAssetFile(content);

    ExpectError([&] { LoadAssetFile(path); }, OpenMaterialError::Code::kInvalidVersion, path);
    try {
        LoadAssetFile(path);
    } catch (const OpenMaterialError& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("OpenMATERIAL 3D 2.0.0 is a version Vecosim does not know"), std::string::npos) << message;
        EXPECT_NE(message.find("boundingBox"), std::string::npos) << message;
    }
}

TEST_F(OpenMaterialFileLoaderTest, MalformedOrMissingVersionIsASchemaError) {
    auto malformed = test::ValidAssetJson();
    malformed["metadata"]["openMaterial3dVersion"] = "1.2";
    const auto malformed_path = WriteAssetFile(malformed);
    ExpectError([&] { LoadAssetFile(malformed_path); }, OpenMaterialError::Code::kInvalidSchema, malformed_path);

    auto missing = test::ValidAssetJson();
    missing["metadata"].erase("openMaterial3dVersion");
    const auto missing_path = test::WriteTextFile(directory_.Path() / "missing.xoma", missing.dump());
    ExpectError([&] { LoadAssetFile(missing_path); }, OpenMaterialError::Code::kInvalidSchema, missing_path);

    const auto no_object = test::WriteTextFile(directory_.Path() / "array.xoma", "[1, 2]");
    ExpectError([&] { LoadAssetFile(no_object); }, OpenMaterialError::Code::kInvalidSchema, no_object);
}

TEST_F(OpenMaterialFileLoaderTest, LoadsMaterialMappingFile) {
    const MaterialMappingFile mapping = LoadMaterialMappingFile(DataFile("material_mapping_files/example_mapping.xomm"));

    EXPECT_EQ(mapping.metadata.base.name, "example_mapping");
    EXPECT_EQ(mapping.metadata.base.description, "This is an example for a material mapping table. This file can be shared between multiple assets.");
    EXPECT_EQ(mapping.metadata.base.uuid, "c492bda2-7c84-43e6-be19-03115545e844");
    EXPECT_EQ(mapping.metadata.mapping_version, "1.0.0");
    EXPECT_EQ(mapping.metadata.base.open_material_version, "1.0.0");
    ASSERT_EQ(mapping.material_mapping.size(), 3U);
    EXPECT_EQ(mapping.material_mapping[0].material_name_or_rgb, "Material_Sphere");
    EXPECT_EQ(mapping.material_mapping[0].material_file_path, "example_material.xomp");
    EXPECT_EQ(mapping.material_mapping[0].description, "white aluminum");
    EXPECT_EQ(mapping.material_mapping[2].material_name_or_rgb, "rgb:0;11;255");
    EXPECT_EQ(mapping.document["metadata"]["name"], "example_mapping");
}

TEST_F(OpenMaterialFileLoaderTest, MaterialMappingFileErrors) {
    const auto missing = directory_.Path() / "nonexistent.xomm";
    ExpectError([&] { LoadMaterialMappingFile(missing); }, OpenMaterialError::Code::kOpenFailed, missing);
    for (const auto& [file, code] :
         {std::pair {"invalid_parsed.xomm", OpenMaterialError::Code::kParseFailed}, std::pair {"invalid_schema.xomm", OpenMaterialError::Code::kInvalidSchema}}) {
        const auto path = DataFile(std::string("material_mapping_files/") + file);
        ExpectError([&] { LoadMaterialMappingFile(path); }, code, path);
    }
}

TEST_F(OpenMaterialFileLoaderTest, MaterialMappingOfAnUnknownVersionIsRead) {
    const MaterialMappingFile mapping = LoadMaterialMappingFile(DataFile("material_mapping_files/unknown_openmaterial_version.xomm"));

    ASSERT_TRUE(mapping.unknown_version.has_value());
    EXPECT_EQ(mapping.unknown_version->version, "15.0.0");
    EXPECT_FALSE(mapping.material_mapping.empty());
}

TEST_F(OpenMaterialFileLoaderTest, MaterialMappingOfAnUnknownVersionNeedsItsTable) {
    json content = json::parse(std::ifstream(DataFile("material_mapping_files/example_mapping.xomm")));
    content["metadata"]["openMaterial3dVersion"] = "2.0.0";
    content.erase("materialMapping");
    const auto path = test::WriteTextFile(directory_.Path() / "no_table.xomm", content.dump());

    ExpectError([&] { LoadMaterialMappingFile(path); }, OpenMaterialError::Code::kInvalidVersion, path);
}

TEST_F(OpenMaterialFileLoaderTest, LoadsMaterialFileAsRawJson) {
    // Materials stay raw JSON, so that fields of newer versions and custom properties are preserved.
    const MaterialFile loaded = LoadMaterialFile(DataFile("material_files/example_material.xomp"));
    const json& material = loaded.document;

    EXPECT_FALSE(loaded.unknown_version.has_value());
    EXPECT_EQ(material["metadata"]["name"], "aluminum");
    EXPECT_EQ(material["metadata"]["description"], "aluminum material");
    EXPECT_EQ(material["metadata"]["uuid"], "fe7d7070-50e5-45f1-9f26-58ecacb6ac5e");
    EXPECT_EQ(material["metadata"]["materialVersion"], "1.0.0");
    EXPECT_EQ(material["materialProperties"]["surfaceRoughness"]["surfaceHeightRms"], 0.8);
    EXPECT_EQ(material["materialProperties"]["emissivityData"]["emissivityCoefficient"], 0.07);
    EXPECT_EQ(material["materialProperties"]["elasticityData"]["youngsModulus"], 70e9);
    EXPECT_EQ(material["materialProperties"]["densityData"]["density"], 2699.0);
    EXPECT_EQ(material["materialProperties"]["electromagneticPropertiesUri"], "example_material_emp.xompt");
    ASSERT_EQ(material["materialProperties"]["brdfUris"].size(), 2U);
    EXPECT_EQ(material["materialProperties"]["brdfUris"][1], "example_material_lidar_brdf.xompt");
    EXPECT_EQ(material["materialProperties"]["retroreflectivityData"]["coefficientOfRetroreflection"], 300.0);
}

TEST_F(OpenMaterialFileLoaderTest, MaterialFileErrors) {
    const auto missing = directory_.Path() / "nonexistent.xomp";
    ExpectError([&] { LoadMaterialFile(missing); }, OpenMaterialError::Code::kOpenFailed, missing);
    const auto parse = DataFile("material_files/invalid_parsed.xomp");
    ExpectError([&] { LoadMaterialFile(parse); }, OpenMaterialError::Code::kParseFailed, parse);
    const auto schema = DataFile("material_files/invalid_schema.xomp");
    ExpectError([&] { LoadMaterialFile(schema); }, OpenMaterialError::Code::kInvalidSchema, schema);
}

TEST_F(OpenMaterialFileLoaderTest, MaterialFileWithUnknownVersionStillLoads) {
    const MaterialFile material = LoadMaterialFile(DataFile("material_files/unknown_openmaterial_version.xomp"));

    EXPECT_EQ(material.document["metadata"]["openMaterial3dVersion"], "15.0.0");
    ASSERT_TRUE(material.unknown_version.has_value());
    EXPECT_EQ(material.unknown_version->version, "15.0.0");
}

TEST_F(OpenMaterialFileLoaderTest, MaterialFileWithUnknownVersionLoadsDespiteSchemaViolations) {
    json content = json::parse(std::ifstream(DataFile("material_files/example_material.xomp")));
    content["metadata"]["openMaterial3dVersion"] = "1.2.0";
    content["metadata"].erase("uuid");
    const auto path = test::WriteTextFile(directory_.Path() / "future.xomp", content.dump());

    const MaterialFile material = LoadMaterialFile(path);

    ASSERT_TRUE(material.unknown_version.has_value());
    EXPECT_NE(material.unknown_version->schema_problems.find("uuid"), std::string::npos) << material.unknown_version->schema_problems;
}

TEST_F(OpenMaterialFileLoaderTest, SupportsVersions100And110) {
    const auto versions = SupportedOpenMaterialVersions();

    ASSERT_EQ(versions.size(), 2U);
    EXPECT_EQ(versions[0], "1.0.0");
    EXPECT_EQ(versions[1], "1.1.0");
}

}  // namespace
}  // namespace vecosim::assets
