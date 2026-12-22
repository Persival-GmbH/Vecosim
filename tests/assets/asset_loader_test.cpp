// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_loader.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "asset_test_files.h"
#include "support/temp_directory.h"

namespace vecosim::assets {
namespace {

using namespace std::chrono_literals;

/// Collects all reports forwarded by the reporter.
class CollectingSink final : public report::ReportSink {
   public:
    void OnReport(const report::Report& report, std::size_t /*occurrences*/) override {
        const std::lock_guard lock(mutex_);
        reports_.push_back(report);
    }

    std::vector<report::Report> Reports() const {
        const std::lock_guard lock(mutex_);
        return reports_;
    }

   private:
    mutable std::mutex mutex_;
    std::vector<report::Report> reports_;
};

class AssetLoaderTest : public ::testing::Test {
   protected:
    AssetLoaderTest() { reporter_->AddSink(sink_); }

    /// Polls like the scene does on every frame until the model is no longer pending.
    static ModelLookup WaitFor(AssetLoader& loader, const ModelRequest& request) {
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        ModelLookup lookup = loader.TryGet(request);
        while (lookup.status == ModelStatus::kPending && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(1ms);
            lookup = loader.TryGet(request);
        }
        return lookup;
    }

    /// Waits until the loader has finished all jobs, e.g. before taking the OpenMATERIAL 3D summaries.
    static void WaitUntilIdle(const AssetLoader& loader) {
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (!loader.IsIdle() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(1ms);
        }
    }

    [[nodiscard]] ModelRequest Request(const std::string& model_reference) const { return ModelRequest {model_reference, directory_.Path(), {}, 1.0F}; }

    static nlohmann::json AssetWithoutMaterialMapping() {
        auto asset = test::ValidAssetJson();
        asset.erase("materialMappingUri");
        return asset;
    }

    test::TempDirectory directory_;
    std::shared_ptr<report::Reporter> reporter_ = std::make_shared<report::Reporter>();
    std::shared_ptr<CollectingSink> sink_ = std::make_shared<CollectingSink>();
};

const std::vector<glm::vec2> kSquare {{-1.0F, -1.0F}, {1.0F, -1.0F}, {1.0F, 1.0F}, {-1.0F, 1.0F}};

TEST_F(AssetLoaderTest, LoadsAssetFromRelativeReference) {
    test::WriteAsset(directory_.Path() / "models" / "car.xoma", AssetWithoutMaterialMapping(), true);
    AssetLoader loader(reporter_);

    const auto first = loader.TryGet(Request("models/car.xoma"));
    const auto lookup = WaitFor(loader, Request("models/car.xoma"));

    EXPECT_NE(first.status, ModelStatus::kNone);
    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    ASSERT_NE(lookup.model, nullptr);
    const auto& model = *lookup.model;
    EXPECT_EQ(model.geometry, ObjectGeometry::kAsset);
    EXPECT_EQ(model.origin, ModelOrigin::kGroundCenter);
    EXPECT_EQ(model.asset_file, std::filesystem::canonical(directory_.Path() / "models" / "car.xoma"));
    EXPECT_EQ(model.geometry_file.extension(), ".gltf");
    ASSERT_TRUE(model.asset.has_value());
    EXPECT_EQ(model.asset->metadata.base.name, "example_asset");
    EXPECT_FALSE(model.material_mapping.has_value());
    // Bounds come from the asset file, in OSI axes.
    EXPECT_EQ(model.bounds.min, glm::vec3(-1.0F, -1.0F, 0.0F));
    EXPECT_EQ(model.bounds.max, glm::vec3(1.0F, 1.0F, 3.0F));
    EXPECT_EQ(model.gltf.meshes.size(), 1U);
    ASSERT_EQ(model.gltf.images.size(), 1U);
    ASSERT_EQ(model.compressed_images.size(), 1U);  // decoded and compressed on the loading thread
    EXPECT_TRUE(model.compressed_images[0].has_value());
    EXPECT_TRUE(sink_->Reports().empty());
}

TEST_F(AssetLoaderTest, FindsWheelNodesAndSkinsOfTheModel) {
    const auto xoma = test::WriteTextFile(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping().dump());
    auto gltf = test::TriangleGltfJson(true, false);
    gltf["nodes"] = {{{"mesh", 0}, {"children", {1, 2}}}, {{"name", "Grp_Wheel_1_0"}}, {{"name", "Bone"}}};
    gltf["skins"] = {{{"joints", {2}}}};
    test::WriteTextFile(directory_.Path() / "car.gltf", gltf.dump());
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request(xoma.u8string()));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    ASSERT_EQ(lookup.model->wheel_nodes.size(), 1U);
    EXPECT_EQ(lookup.model->wheel_nodes[0].node, 1);
    EXPECT_EQ(lookup.model->wheel_nodes[0].slot, WheelSlot::kRearRight);
    ASSERT_EQ(lookup.model->skins.size(), 1U);
    EXPECT_EQ(lookup.model->skins[0].joint_names, std::vector<std::string> {"Bone"});
    EXPECT_TRUE(sink_->Reports().empty());
}

TEST_F(AssetLoaderTest, LoadsGlbGeometry) {
    const auto xoma = test::WriteTextFile(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping().dump());
    test::WriteTriangleGlb(directory_.Path() / "car.glb");
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request(xoma.u8string()));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_EQ(lookup.model->geometry_file.extension(), ".glb");
}

TEST_F(AssetLoaderTest, LoadsMaterialMapping) {
    auto asset = test::ValidAssetJson();
    asset["materialMappingUri"] = "../mappings/example_mapping.xomm";
    test::WriteAsset(directory_.Path() / "models" / "car.xoma", asset);
    std::filesystem::create_directories(directory_.Path() / "mappings");
    std::filesystem::copy_file(test::AssetTestDataDirectory() / "xoma" / "material_mapping_files" / "example_mapping.xomm",
                               directory_.Path() / "mappings" / "example_mapping.xomm");
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request("models/car.xoma"));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    ASSERT_TRUE(lookup.model->material_mapping.has_value());
    EXPECT_EQ(lookup.model->material_mapping->material_mapping.size(), 3U);
}

TEST_F(AssetLoaderTest, ResolvesTheOpenMaterialOfEachGltfMaterial) {
    auto asset = test::ValidAssetJson();
    asset["materialMappingUri"] = "mappings/example_mapping.xomm";
    test::WriteTextFile(directory_.Path() / "car.xoma", asset.dump());
    auto gltf = test::TriangleGltfJson(true, false);
    gltf["materials"] = {{{"name", "Material_Sphere"}}, {{"name", "Unmapped"}}};
    test::WriteTextFile(directory_.Path() / "car.gltf", gltf.dump());
    const auto data = test::AssetTestDataDirectory() / "xoma";
    std::filesystem::create_directories(directory_.Path() / "mappings");
    for (const auto& [from, to] :
         {std::pair {"material_mapping_files/example_mapping.xomm", "example_mapping.xomm"}, std::pair {"material_files/example_material.xomp", "example_material.xomp"}}) {
        std::filesystem::copy_file(data / from, directory_.Path() / "mappings" / to);
    }
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request("car.xoma"));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    const auto& materials = lookup.model->open_materials;
    ASSERT_EQ(materials.materials.size(), 2U);
    EXPECT_EQ(materials.materials[0].existence, OpenMaterialExistence::kValid);
    EXPECT_EQ(materials.materials[0].id_color, HashUuidToColor("fe7d7070-50e5-45f1-9f26-58ecacb6ac5e"));
    EXPECT_EQ(materials.materials[1].existence, OpenMaterialExistence::kMissing);
    EXPECT_TRUE(materials.incomplete);
    EXPECT_TRUE(loader.TakeOpenMaterialReports({}).empty());
    EXPECT_TRUE(sink_->Reports().empty());
}

TEST_F(AssetLoaderTest, InvalidMaterialMappingIsSummarizedButTheAssetIsUsed) {
    test::WriteAsset(directory_.Path() / "car.xoma");  // references example_mapping.xomm, which does not exist
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request("car.xoma"));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_FALSE(lookup.model->material_mapping.has_value());
    EXPECT_TRUE(lookup.model->open_materials.incomplete);
    EXPECT_TRUE(sink_->Reports().empty()) << "summarized instead of reported one by one";
    WaitUntilIdle(loader);
    const auto reports = loader.TakeOpenMaterialReports({});
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kWarning);
    EXPECT_NE(reports[0].message.find("example_mapping.xomm"), std::string::npos) << reports[0].message;
    EXPECT_TRUE(loader.TakeOpenMaterialReports({}).empty()) << "each file once per loader";
}

TEST_F(AssetLoaderTest, DisabledOpenMaterialSummariesWaitUntilEnabled) {
    test::WriteAsset(directory_.Path() / "car.xoma");
    AssetLoader loader(reporter_);
    WaitFor(loader, Request("car.xoma"));
    WaitUntilIdle(loader);
    OpenMaterialReportFilter filter;
    filter.material_mapping_files = false;

    EXPECT_TRUE(loader.TakeOpenMaterialReports(filter).empty());
    EXPECT_EQ(loader.TakeOpenMaterialReports({}).size(), 1U);
}

TEST_F(AssetLoaderTest, LoadsEachAssetOnceForAllReferences) {
    const auto xoma = test::WriteAsset(directory_.Path() / "models" / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_);

    const auto relative = WaitFor(loader, Request("models/car.xoma"));
    const auto dotted = WaitFor(loader, Request("./models/../models/car.xoma"));
    const auto absolute = WaitFor(loader, ModelRequest {xoma.u8string(), "/other/base", {}, 1.0F});
    const auto again = loader.TryGet(Request("models/car.xoma"));

    ASSERT_EQ(relative.status, ModelStatus::kReady);
    EXPECT_EQ(dotted.model, relative.model);
    EXPECT_EQ(absolute.model, relative.model);
    EXPECT_EQ(again.status, ModelStatus::kReady);
    EXPECT_EQ(again.model, relative.model);
}

TEST_F(AssetLoaderTest, ConcurrentRequestsShareOneModel) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 4);

    // Different spellings are resolved by different workers at the same time.
    const std::vector<std::string> references {"car.xoma", "./car.xoma", "x/../car.xoma", "././car.xoma"};
    for (const auto& reference : references) {
        loader.TryGet(Request(reference));
    }
    std::vector<std::shared_ptr<const ModelData>> models;
    models.reserve(references.size());
    for (const auto& reference : references) {
        models.push_back(WaitFor(loader, Request(reference)).model);
    }

    ASSERT_NE(models[0], nullptr);
    for (const auto& model : models) {
        EXPECT_EQ(model, models[0]);
    }
}

TEST_F(AssetLoaderTest, ManyThreadsPollingTheSameAndDifferentReferences) {
    for (int i = 0; i < 4; ++i) {
        test::WriteAsset(directory_.Path() / ("car" + std::to_string(i) + ".xoma"), AssetWithoutMaterialMapping());
    }
    AssetLoader loader(reporter_, 3);
    std::vector<std::vector<std::shared_ptr<const ModelData>>> results(8);
    std::vector<std::thread> threads;
    threads.reserve(results.size());
    for (auto& result : results) {
        threads.emplace_back([&] {
            for (int i = 0; i < 4; ++i) {
                result.push_back(WaitFor(loader, Request("car" + std::to_string(i) + ".xoma")).model);
                loader.TryGet(ModelRequest {"", {}, kSquare, 1.0F});
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    for (const auto& result : results) {
        ASSERT_EQ(result.size(), 4U);
        for (std::size_t i = 0; i < result.size(); ++i) {
            ASSERT_NE(result[i], nullptr);
            EXPECT_EQ(result[i], results[0][i]);
        }
    }
}

TEST_F(AssetLoaderTest, UnresolvableReferenceIsReportedOnceAndFallsBackToTheBasePolygon) {
    AssetLoader loader(reporter_);
    auto request = Request("missing/car.xoma");
    request.base_polygon = kSquare;
    request.height = 2.0F;

    const auto lookup = WaitFor(loader, request);
    for (int frame = 0; frame < 10; ++frame) {
        loader.TryGet(request);
    }

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_EQ(lookup.model->geometry, ObjectGeometry::kBasePolygon);
    EXPECT_EQ(lookup.model->origin, ModelOrigin::kBoundingBoxCenter);
    EXPECT_EQ(lookup.model->bounds.min, glm::vec3(-1.0F, -1.0F, -1.0F));
    EXPECT_EQ(lookup.model->bounds.max, glm::vec3(1.0F, 1.0F, 1.0F));
    const auto reports = sink_->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kWarning);
    EXPECT_EQ(reports[0].source, "car.xoma");
}

TEST_F(AssetLoaderTest, UnresolvableReferenceWithoutBasePolygonHasNoModel) {
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request("missing.xoma"));

    EXPECT_EQ(lookup.status, ModelStatus::kNone);
    EXPECT_EQ(lookup.model, nullptr);
}

TEST_F(AssetLoaderTest, InvalidGltfIsReportedAsError) {
    test::WriteTextFile(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping().dump());
    test::WriteTextFile(directory_.Path() / "car.gltf", "{ not json");
    AssetLoader loader(reporter_);

    const auto lookup = WaitFor(loader, Request("car.xoma"));

    EXPECT_EQ(lookup.status, ModelStatus::kNone);
    const auto reports = sink_->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kError);
    EXPECT_EQ(reports[0].source, "car.gltf");
    EXPECT_FALSE(reports[0].hint.empty());
}

TEST_F(AssetLoaderTest, SchemaViolationIsReportedAsError) {
    auto asset = AssetWithoutMaterialMapping();
    asset["metadata"].erase("uuid");
    test::WriteAsset(directory_.Path() / "car.xoma", asset);
    AssetLoader loader(reporter_);
    auto request = Request("car.xoma");
    request.base_polygon = kSquare;

    const auto lookup = WaitFor(loader, request);

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_EQ(lookup.model->geometry, ObjectGeometry::kBasePolygon);
    EXPECT_TRUE(sink_->Reports().empty()) << "summarized instead of reported one by one";
    WaitUntilIdle(loader);
    const auto reports = loader.TakeOpenMaterialReports({});
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kError);
    EXPECT_EQ(reports[0].source, "OpenMATERIAL 3D");
    EXPECT_NE(reports[0].message.find("car.xoma"), std::string::npos) << reports[0].message;
    EXPECT_NE(reports[0].message.find("uuid"), std::string::npos) << reports[0].message;
}

TEST_F(AssetLoaderTest, AssetOfAnUnknownVersionIsShownAndNoticed) {
    auto asset = AssetWithoutMaterialMapping();
    asset["metadata"]["openMaterial3dVersion"] = "1.2.0";
    test::WriteAsset(directory_.Path() / "car.xoma", asset);
    AssetLoader loader(reporter_);
    auto request = Request("car.xoma");
    request.base_polygon = kSquare;

    const auto lookup = WaitFor(loader, request);

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_NE(lookup.model->geometry, ObjectGeometry::kBasePolygon) << "the asset's own model is used";
    WaitUntilIdle(loader);
    const auto reports = loader.TakeOpenMaterialReports({});
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kInfo);
    EXPECT_NE(reports[0].message.find("car.xoma: OpenMATERIAL 3D 1.2.0"), std::string::npos) << reports[0].message;
}

TEST_F(AssetLoaderTest, BasePolygonWithoutReferenceIsReadyImmediately) {
    AssetLoader loader(reporter_);
    const ModelRequest request {"", directory_.Path(), kSquare, 1.0F};

    const auto lookup = loader.TryGet(request);

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_EQ(lookup.model->geometry, ObjectGeometry::kBasePolygon);
    EXPECT_FALSE(lookup.model->asset.has_value());
    EXPECT_TRUE(loader.IsIdle());
}

TEST_F(AssetLoaderTest, IdenticalBasePolygonsShareOneModel) {
    AssetLoader loader(reporter_);

    const auto first = loader.TryGet(ModelRequest {"", {}, kSquare, 1.0F});
    const auto second = loader.TryGet(ModelRequest {"", {}, kSquare, 1.0F});
    const auto taller = loader.TryGet(ModelRequest {"", {}, kSquare, 2.0F});

    EXPECT_EQ(first.model, second.model);
    EXPECT_NE(first.model, taller.model);
}

TEST_F(AssetLoaderTest, DegenerateBasePolygonHasNoModel) {
    AssetLoader loader(reporter_);

    EXPECT_EQ(loader.TryGet(ModelRequest {"", {}, {{0.0F, 0.0F}, {1.0F, 0.0F}}, 1.0F}).status, ModelStatus::kNone);
    EXPECT_EQ(loader.TryGet(ModelRequest {"", {}, {{0.0F, 0.0F}, {0.0F, 0.0F}, {0.0F, 0.0F}}, 1.0F}).status, ModelStatus::kNone);
    EXPECT_EQ(loader.TryGet(ModelRequest {}).status, ModelStatus::kNone);
}

TEST_F(AssetLoaderTest, BecomesIdleWhenAllAssetsAreLoaded) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_);

    ASSERT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kReady);

    // The model is published before its worker finishes the job, so idleness follows shortly after.
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!loader.IsIdle() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(1ms);
    }
    EXPECT_TRUE(loader.IsIdle());
}

TEST_F(AssetLoaderTest, DestructionWhileLoadsArePendingJoinsTheWorkers) {
    for (int i = 0; i < 20; ++i) {
        test::WriteAsset(directory_.Path() / ("car" + std::to_string(i) + ".xoma"), AssetWithoutMaterialMapping(), true);
    }
    {
        AssetLoader loader(reporter_, 2);
        for (int i = 0; i < 20; ++i) {
            EXPECT_EQ(loader.TryGet(Request("car" + std::to_string(i) + ".xoma")).status, ModelStatus::kPending);
        }
        for (int i = 0; i < 20; ++i) {
            EXPECT_EQ(loader.TryGet(Request("missing" + std::to_string(i) + ".xoma")).status, ModelStatus::kPending);
        }
    }  // destroyed with queued and running jobs; must neither crash nor leave threads behind (checked by the sanitizers)
    SUCCEED();
}

TEST_F(AssetLoaderTest, RequiresAReporter) { EXPECT_THROW(AssetLoader(nullptr), std::invalid_argument); }

TEST_F(AssetLoaderTest, MakesRequestsFromOsiObjects) {
    osi3::MovingObject moving;
    moving.set_model_reference("car.xoma");
    moving.mutable_base()->mutable_dimension()->set_height(1.5);
    for (const auto& point : kSquare) {
        auto* vertex = moving.mutable_base()->add_base_polygon();
        vertex->set_x(point.x);
        vertex->set_y(point.y);
    }
    osi3::StationaryObject stationary;
    stationary.set_model_reference("tree.xoma");

    const auto moving_request = MakeModelRequest(moving, directory_.Path());
    const auto stationary_request = MakeModelRequest(stationary, directory_.Path());

    EXPECT_EQ(moving_request.model_reference, "car.xoma");
    EXPECT_EQ(moving_request.base_directory, directory_.Path());
    EXPECT_EQ(moving_request.base_polygon, kSquare);
    EXPECT_FLOAT_EQ(moving_request.height, 1.5F);
    EXPECT_EQ(stationary_request.model_reference, "tree.xoma");
    EXPECT_TRUE(stationary_request.base_polygon.empty());
    EXPECT_FLOAT_EQ(stationary_request.height, kDefaultExtrusionHeight);
}

TEST(AssetLoaderWorkersTest, DefaultWorkerCountIsBounded) {
    EXPECT_GE(AssetLoader::DefaultWorkerCount(), 1U);
    EXPECT_LE(AssetLoader::DefaultWorkerCount(), 4U);
}

}  // namespace
}  // namespace vecosim::assets
