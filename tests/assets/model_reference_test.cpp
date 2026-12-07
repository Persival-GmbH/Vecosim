// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/model_reference.h"

#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "support/temp_directory.h"

namespace vecosim::assets {
namespace {

class ModelReferenceTest : public ::testing::Test {
   protected:
    std::filesystem::path Touch(const std::string& relative_path) const { return test::WriteTextFile(directory_.Path() / relative_path, "test data"); }

    [[nodiscard]] std::filesystem::path Canonical(const std::string& relative_path) const { return std::filesystem::canonical(directory_.Path() / relative_path); }

    test::TempDirectory directory_;
};

TEST_F(ModelReferenceTest, ClassifiesAssetReferences) {
    EXPECT_FALSE(IsAssetModelReference(""));
    EXPECT_FALSE(IsAssetModelReference("/path/to/model.gltf"));
    EXPECT_FALSE(IsAssetModelReference("/path/to/model.glb"));
    EXPECT_TRUE(IsAssetModelReference("/path/to/model.xoma"));
    EXPECT_TRUE(IsAssetModelReference("relative/MODEL.XOMA"));  // case-insensitive
}

TEST_F(ModelReferenceTest, FindsGltfNextToTheAsset) {
    const auto gltf = Touch("model.gltf");

    const auto lookup = FindGeometryFile(directory_.Path() / "model.xoma");

    ASSERT_TRUE(lookup.file.has_value());
    EXPECT_EQ(*lookup.file, gltf);
    EXPECT_FALSE(lookup.ambiguous);
}

TEST_F(ModelReferenceTest, FindsGlbNextToTheAsset) {
    const auto glb = Touch("model.glb");

    const auto lookup = FindGeometryFile(directory_.Path() / "model.xoma");

    ASSERT_TRUE(lookup.file.has_value());
    EXPECT_EQ(*lookup.file, glb);
}

TEST_F(ModelReferenceTest, PrefersGltfOverGlb) {
    const auto gltf = Touch("model.gltf");
    Touch("model.glb");

    const auto lookup = FindGeometryFile(directory_.Path() / "model.xoma");

    ASSERT_TRUE(lookup.file.has_value());
    EXPECT_EQ(*lookup.file, gltf);
    EXPECT_TRUE(lookup.ambiguous);
}

TEST_F(ModelReferenceTest, FindsNoGeometryWithoutFile) { EXPECT_FALSE(FindGeometryFile(directory_.Path() / "model.xoma").file.has_value()); }

TEST_F(ModelReferenceTest, ResolvesRelativeReferenceAgainstTheBaseDirectory) {
    Touch("assets/car.xoma");
    Touch("assets/car.gltf");

    const auto resolution = ResolveModelReference("assets/car.xoma", directory_.Path());

    ASSERT_TRUE(resolution.resolved.has_value());
    EXPECT_EQ(resolution.resolved->asset_file, Canonical("assets/car.xoma"));
    EXPECT_EQ(resolution.resolved->geometry_file, Canonical("assets/car.gltf"));
    EXPECT_TRUE(resolution.reports.empty());
}

TEST_F(ModelReferenceTest, NormalizesRelativeReferences) {
    Touch("assets/car.xoma");
    Touch("assets/car.glb");

    const auto resolution = ResolveModelReference("./other/../assets/car.xoma", directory_.Path());

    ASSERT_TRUE(resolution.resolved.has_value());
    EXPECT_EQ(resolution.resolved->asset_file, Canonical("assets/car.xoma"));
    EXPECT_EQ(resolution.resolved->geometry_file, Canonical("assets/car.glb"));
}

TEST_F(ModelReferenceTest, ResolvesAbsoluteReferenceIndependentOfTheBaseDirectory) {
    const auto asset = Touch("assets/car.xoma");
    Touch("assets/car.glb");

    const auto resolution = ResolveModelReference(asset.u8string(), "/does/not/matter");

    ASSERT_TRUE(resolution.resolved.has_value());
    EXPECT_EQ(resolution.resolved->asset_file, Canonical("assets/car.xoma"));
    EXPECT_TRUE(resolution.reports.empty());
}

TEST_F(ModelReferenceTest, ReportsRelativeReferenceWithoutBaseDirectory) {
    const auto resolution = ResolveModelReference("assets/car.xoma", {});

    EXPECT_FALSE(resolution.resolved.has_value());
    ASSERT_EQ(resolution.reports.size(), 1U);
    EXPECT_NE(resolution.reports.at(0).message.find("relative model reference"), std::string::npos);
}

TEST_F(ModelReferenceTest, ResolvesAbsoluteReferenceWithoutBaseDirectory) {
    const auto asset = Touch("assets/car.xoma");
    Touch("assets/car.glb");

    const auto resolution = ResolveModelReference(asset.u8string(), {});

    ASSERT_TRUE(resolution.resolved.has_value());
}

TEST_F(ModelReferenceTest, WarnsIfBothGltfAndGlbExist) {
    Touch("car.xoma");
    Touch("car.gltf");
    Touch("car.glb");

    const auto resolution = ResolveModelReference("car.xoma", directory_.Path());

    ASSERT_TRUE(resolution.resolved.has_value());
    EXPECT_EQ(resolution.resolved->geometry_file, Canonical("car.gltf"));
    ASSERT_EQ(resolution.reports.size(), 1U);
    EXPECT_EQ(resolution.reports[0].severity, report::Severity::kWarning);
    EXPECT_EQ(resolution.reports[0].source, "car.xoma");
    EXPECT_NE(resolution.reports[0].message.find(".gltf file is used"), std::string::npos);
}

TEST_F(ModelReferenceTest, ReportsMissingAssetFile) {
    const auto resolution = ResolveModelReference("missing/car.xoma", directory_.Path());

    EXPECT_FALSE(resolution.resolved.has_value());
    ASSERT_EQ(resolution.reports.size(), 1U);
    EXPECT_EQ(resolution.reports[0].severity, report::Severity::kWarning);
    EXPECT_EQ(resolution.reports[0].source, "car.xoma");
    EXPECT_NE(resolution.reports[0].message.find("cannot be resolved"), std::string::npos);
    EXPECT_FALSE(resolution.reports[0].hint.empty());
}

TEST_F(ModelReferenceTest, ReportsMissingGeometryFile) {
    Touch("car.xoma");

    const auto resolution = ResolveModelReference("car.xoma", directory_.Path());

    EXPECT_FALSE(resolution.resolved.has_value());
    ASSERT_EQ(resolution.reports.size(), 1U);
    EXPECT_NE(resolution.reports[0].message.find("no geometry file"), std::string::npos);
}

TEST_F(ModelReferenceTest, ReportsReferenceThatIsNoAssetFile) {
    Touch("car.gltf");

    const auto resolution = ResolveModelReference("car.gltf", directory_.Path());

    EXPECT_FALSE(resolution.resolved.has_value());
    ASSERT_EQ(resolution.reports.size(), 1U);
    EXPECT_EQ(resolution.reports[0].source, "car.gltf");
}

TEST_F(ModelReferenceTest, EmptyReferenceResolvesToNothingWithoutReport) {
    const auto resolution = ResolveModelReference("", directory_.Path());

    EXPECT_FALSE(resolution.resolved.has_value());
    EXPECT_TRUE(resolution.reports.empty());
}

TEST_F(ModelReferenceTest, ReportsAreIdenticalForRepeatedResolution) {
    // The reporter deduplicates identical reports; messages must not contain changing data.
    const auto first = ResolveModelReference("missing.xoma", directory_.Path());
    const auto second = ResolveModelReference("missing.xoma", directory_.Path());

    ASSERT_EQ(first.reports.size(), 1U);
    ASSERT_EQ(second.reports.size(), 1U);
    EXPECT_EQ(first.reports[0].message, second.reports[0].message);
    EXPECT_EQ(first.reports[0].source, second.reports[0].source);
}

}  // namespace
}  // namespace vecosim::assets
