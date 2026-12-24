// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_loader.h"

#include <chrono>
#include <condition_variable>
#include <map>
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

TEST_F(AssetLoaderTest, RequiresAFileStampReader) { EXPECT_THROW(AssetLoader(reporter_, 1, FileStampReader {}), std::invalid_argument); }

/// File stamps the tests control, keyed by file name (the test files have unique names). Unknown files exist with
/// size 1 and time 0. Reads of one file can be held up to catch a model in the middle of loading. Thread-safe.
class FakeFileStamps {
   public:
    [[nodiscard]] FileStampReader Reader() {
        return [this](const std::filesystem::path& file) {
            std::unique_lock lock(mutex_);
            const std::string name = file.filename().u8string();
            ++reads_[name];
            if (name == held_) {
                holding_ = true;
                held_changed_.wait(lock, [this] { return held_.empty(); });
            }
            return StampOf(name);
        };
    }

    /// Gives a file a new modification time, as an edit would.
    void Change(const std::string& name) {
        const std::lock_guard lock(mutex_);
        FileStamp stamp = StampOf(name);
        ++stamp.modified;
        stamps_[name] = stamp;
    }

    /// Sets the stamp of a file.
    void Set(const std::string& name, const FileStamp& stamp) {
        const std::lock_guard lock(mutex_);
        stamps_[name] = stamp;
    }

    /// The number of times the stamp of a file was read.
    int Reads(const std::string& name) {
        const std::lock_guard lock(mutex_);
        return reads_[name];
    }

    /// Holds up the next reads of a file until Release().
    void Hold(const std::string& name) {
        const std::lock_guard lock(mutex_);
        held_ = name;
        holding_ = false;
    }

    /// Waits until a worker is held up; false after the timeout.
    bool WaitUntilHolding() {
        // Polls instead of a timed condition variable wait, which ThreadSanitizer of GCC 11 misreads.
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (std::chrono::steady_clock::now() < deadline) {
            {
                const std::lock_guard lock(mutex_);
                if (holding_) {
                    return true;
                }
            }
            std::this_thread::sleep_for(1ms);
        }
        return false;
    }

    void Release() {
        const std::lock_guard lock(mutex_);
        held_.clear();
        held_changed_.notify_all();
    }

   private:
    FileStamp StampOf(const std::string& name) const {
        const auto found = stamps_.find(name);
        return found != stamps_.end() ? found->second : FileStamp {true, 1, 0};
    }

    std::mutex mutex_;
    std::condition_variable held_changed_;
    std::map<std::string, FileStamp> stamps_;
    std::map<std::string, int> reads_;
    std::string held_;
    bool holding_ = false;
};

class AssetLoaderSessionTest : public AssetLoaderTest {
   protected:
    /// Writes an asset with an external buffer whose name needs URI encoding; returns the .xoma path.
    std::filesystem::path WriteAssetWithExternalBuffer(const std::string& name) {
        auto gltf = test::TriangleGltfJson(false, false);
        gltf["buffers"][0]["uri"] = name + "%20data.bin";
        const auto bytes = test::TrianglePositionBytes();
        test::WriteTextFile(directory_.Path() / (name + " data.bin"), std::string(bytes.begin(), bytes.end()));
        test::WriteTextFile(directory_.Path() / (name + ".gltf"), gltf.dump());
        return test::WriteTextFile(directory_.Path() / (name + ".xoma"), AssetWithoutMaterialMapping().dump());
    }

    /// Writes car.xoma with a material mapping and one material file (and an unmapped glTF material).
    void WriteAssetWithMaterials(const std::string& name = "car") {
        auto asset = test::ValidAssetJson();
        asset["materialMappingUri"] = "mappings/example_mapping.xomm";
        test::WriteTextFile(directory_.Path() / (name + ".xoma"), asset.dump());
        auto gltf = test::TriangleGltfJson(true, false);
        gltf["materials"] = {{{"name", "Material_Sphere"}}, {{"name", "Unmapped"}}};
        test::WriteTextFile(directory_.Path() / (name + ".gltf"), gltf.dump());
        const auto data = test::AssetTestDataDirectory() / "xoma";
        std::filesystem::create_directories(directory_.Path() / "mappings");
        for (const auto& [from, to] :
             {std::pair {"material_mapping_files/example_mapping.xomm", "example_mapping.xomm"}, std::pair {"material_files/example_material.xomp", "example_material.xomp"}}) {
            std::filesystem::copy_file(data / from, directory_.Path() / "mappings" / to, std::filesystem::copy_options::skip_existing);
        }
    }

    FakeFileStamps stamps_;
};

TEST_F(AssetLoaderSessionTest, KeepsAnUnchangedModelInANewSession) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("car.xoma"));
    ASSERT_EQ(first.status, ModelStatus::kReady);

    loader.BeginSession();
    const auto checking = loader.TryGet(Request("car.xoma"));
    const auto second = WaitFor(loader, Request("car.xoma"));

    EXPECT_EQ(checking.status, ModelStatus::kPending) << "the reference is resolved and the files are checked again";
    ASSERT_EQ(second.status, ModelStatus::kReady);
    EXPECT_EQ(second.model, first.model);
    EXPECT_GE(stamps_.Reads("car.gltf"), 2) << "stamped when loaded and checked in the new session";
}

TEST_F(AssetLoaderSessionTest, LoadsAModelAgainWhenItsAssetOrGeometryFileChanged) {
    for (const std::string changed : {"car.xoma", "car.gltf"}) {
        SCOPED_TRACE(changed);
        test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
        AssetLoader loader(reporter_, 2, stamps_.Reader());
        const auto first = WaitFor(loader, Request("car.xoma"));

        stamps_.Change(changed);
        loader.BeginSession();
        const auto second = WaitFor(loader, Request("car.xoma"));

        ASSERT_EQ(second.status, ModelStatus::kReady);
        EXPECT_NE(second.model, first.model);
        EXPECT_EQ(WaitFor(loader, Request("car.xoma")).model, second.model) << "loaded once per session";
    }
}

TEST_F(AssetLoaderSessionTest, KeptAndReloadedModelsCarryTheirCompressedTextures) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping(), true);
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("car.xoma"));
    ASSERT_EQ(first.status, ModelStatus::kReady);

    loader.BeginSession();
    const auto kept = WaitFor(loader, Request("car.xoma"));
    stamps_.Change("car.gltf");
    loader.BeginSession();
    const auto reloaded = WaitFor(loader, Request("car.xoma"));

    ASSERT_EQ(kept.model, first.model);
    ASSERT_EQ(reloaded.status, ModelStatus::kReady);
    ASSERT_NE(reloaded.model, first.model);
    for (const auto& model : {kept.model, reloaded.model}) {
        ASSERT_EQ(model->compressed_images.size(), 1U);
        EXPECT_TRUE(model->compressed_images[0].has_value()) << "the renderer has no decoded pixels to fall back to";
        EXPECT_TRUE(model->gltf.images[0].image.empty());
    }
}

TEST_F(AssetLoaderSessionTest, LoadsAModelAgainWhenItsMaterialMappingOrMaterialFileChanged) {
    WriteAssetWithMaterials();
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    auto previous = WaitFor(loader, Request("car.xoma"));
    ASSERT_EQ(previous.status, ModelStatus::kReady);
    ASSERT_EQ(previous.model->open_materials.materials[0].existence, OpenMaterialExistence::kValid);
    loader.BeginSession();
    ASSERT_EQ(WaitFor(loader, Request("car.xoma")).model, previous.model) << "an unmapped material is no problem of a file";

    for (const std::string changed : {"example_mapping.xomm", "example_material.xomp"}) {
        SCOPED_TRACE(changed);
        stamps_.Change(changed);
        loader.BeginSession();
        const auto next = WaitFor(loader, Request("car.xoma"));

        ASSERT_EQ(next.status, ModelStatus::kReady);
        EXPECT_NE(next.model, previous.model);
        EXPECT_EQ(next.model->open_materials.materials[0].existence, OpenMaterialExistence::kValid);
        previous = next;
    }
}

TEST_F(AssetLoaderSessionTest, LoadsAModelAgainWhenAnExternalBufferChanged) {
    WriteAssetWithExternalBuffer("road");
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("road.xoma"));
    ASSERT_EQ(first.status, ModelStatus::kReady);

    stamps_.Change("road data.bin");  // the decoded name of the URI "road%20data.bin"
    loader.BeginSession();
    const auto second = WaitFor(loader, Request("road.xoma"));

    ASSERT_EQ(second.status, ModelStatus::kReady);
    EXPECT_NE(second.model, first.model);
}

TEST_F(AssetLoaderSessionTest, SharesTheModelOfOneFileAcrossFolders) {
    test::WriteAsset(directory_.Path() / "models" / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("models/car.xoma"));

    loader.BeginSession();
    const auto second = WaitFor(loader, ModelRequest {"car.xoma", directory_.Path() / "models", {}, 1.0F});

    ASSERT_EQ(second.status, ModelStatus::kReady);
    EXPECT_EQ(second.model, first.model);
}

TEST_F(AssetLoaderSessionTest, ResolvesTheSameReferenceAgainInEachSession) {
    test::WriteAsset(directory_.Path() / "a" / "car.xoma", AssetWithoutMaterialMapping());
    test::WriteAsset(directory_.Path() / "b" / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto in_a = WaitFor(loader, ModelRequest {"car.xoma", directory_.Path() / "a", {}, 1.0F});

    loader.BeginSession();
    const auto in_b = WaitFor(loader, ModelRequest {"car.xoma", directory_.Path() / "b", {}, 1.0F});

    ASSERT_EQ(in_b.status, ModelStatus::kReady);
    EXPECT_NE(in_b.model, in_a.model);
    EXPECT_EQ(in_b.model->asset_file.parent_path().filename(), std::filesystem::path("b"));
}

TEST_F(AssetLoaderSessionTest, RetriesFailedModelsInANewSession) {
    test::WriteTextFile(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping().dump());
    test::WriteTextFile(directory_.Path() / "car.gltf", "{ not json");
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    ASSERT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kNone);

    test::WriteTriangleGltf(directory_.Path() / "car.gltf");  // fixed; the stamps are not even consulted
    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kNone) << "failures are kept within a session";
    loader.BeginSession();

    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kReady);
}

TEST_F(AssetLoaderSessionTest, RetriesUnresolvableReferencesInANewSession) {
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    ASSERT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kNone);

    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kNone);
    loader.BeginSession();

    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).status, ModelStatus::kReady);
    EXPECT_EQ(sink_->Reports().size(), 1U) << "the missing file was reported in the first session only";
}

TEST_F(AssetLoaderSessionTest, ReportsProblemsAgainInANewSession) {
    test::WriteAsset(directory_.Path() / "car.xoma");  // references example_mapping.xomm, which does not exist
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("car.xoma"));
    WaitUntilIdle(loader);
    const auto first_reports = loader.TakeOpenMaterialReports({});
    ASSERT_EQ(first_reports.size(), 1U);

    loader.BeginSession();
    const auto second = WaitFor(loader, Request("car.xoma"));
    WaitUntilIdle(loader);
    const auto second_reports = loader.TakeOpenMaterialReports({});

    ASSERT_EQ(second.status, ModelStatus::kReady);
    EXPECT_NE(second.model, first.model) << "a model with problems is loaded again, so its problems are found again";
    ASSERT_EQ(second_reports.size(), 1U);
    EXPECT_EQ(second_reports[0].message, first_reports[0].message) << "a first summary again, not a follow-up";
}

TEST_F(AssetLoaderSessionTest, DropsTheModelsTheEndedSessionDidNotUse) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    test::WriteAsset(directory_.Path() / "bus.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto car = WaitFor(loader, Request("car.xoma"));
    const auto bus = WaitFor(loader, Request("bus.xoma"));

    loader.BeginSession();  // the second session uses the car only
    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).model, car.model);
    loader.BeginSession();

    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).model, car.model);
    const auto bus_again = WaitFor(loader, Request("bus.xoma"));
    ASSERT_EQ(bus_again.status, ModelStatus::kReady);
    EXPECT_NE(bus_again.model, bus.model) << "dropped, though unchanged, since the second session did not use it";
}

TEST_F(AssetLoaderSessionTest, ANewSessionWaitsForAModelThatIsStillLoadingInsteadOfLoadingItAgain) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    // Released also when an assertion returns early, before the loader joins the held worker.
    const std::unique_ptr<FakeFileStamps, void (*)(FakeFileStamps*)> release(&stamps_, [](FakeFileStamps* stamps) { stamps->Release(); });
    stamps_.Hold("car.xoma");
    ASSERT_EQ(loader.TryGet(Request("car.xoma")).status, ModelStatus::kPending);
    ASSERT_TRUE(stamps_.WaitUntilHolding());  // the first session's worker has started loading the asset

    loader.BeginSession();
    EXPECT_EQ(loader.TryGet(Request("car.xoma")).status, ModelStatus::kPending);
    std::this_thread::sleep_for(50ms);  // usually lets the other worker wait for the entry while it is still loading
    stamps_.Release();
    const auto lookup = WaitFor(loader, Request("car.xoma"));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    WaitUntilIdle(loader);
    // A load reads the stamp twice (before reading and after). The other worker checks the loaded model, whether it
    // waited for it or came after it was done (one more read). A second load would make it 4.
    EXPECT_LE(stamps_.Reads("car.xoma"), 3) << "the asset is loaded only once";
}

TEST_F(AssetLoaderSessionTest, AnAssetFileEditedWhileAnEndedSessionLoadsItTakesEffectInTheNewSession) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const std::unique_ptr<FakeFileStamps, void (*)(FakeFileStamps*)> release(&stamps_, [](FakeFileStamps* stamps) { stamps->Release(); });
    // Held at the glTF file: the asset file has been stamped and read already, and is edited now.
    stamps_.Hold("car.gltf");
    ASSERT_EQ(loader.TryGet(Request("car.xoma")).status, ModelStatus::kPending);
    ASSERT_TRUE(stamps_.WaitUntilHolding());
    auto edited = AssetWithoutMaterialMapping();
    edited["metadata"]["boundingBox"]["z"] = {0.0, 5};
    test::WriteTextFile(directory_.Path() / "car.xoma", edited.dump());
    stamps_.Change("car.xoma");

    loader.BeginSession();
    EXPECT_EQ(loader.TryGet(Request("car.xoma")).status, ModelStatus::kPending);
    stamps_.Release();
    const auto lookup = WaitFor(loader, Request("car.xoma"));

    ASSERT_EQ(lookup.status, ModelStatus::kReady);
    EXPECT_EQ(lookup.model->bounds.max.z, 5.0F) << "loaded again, since the asset file changed after it was read";
}

TEST_F(AssetLoaderSessionTest, IsIdleOnceTheNewSessionHasItsModelsThoughAnEndedSessionStillLoads) {
    test::WriteAsset(directory_.Path() / "old.xoma", AssetWithoutMaterialMapping());
    test::WriteAsset(directory_.Path() / "new.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const std::unique_ptr<FakeFileStamps, void (*)(FakeFileStamps*)> release(&stamps_, [](FakeFileStamps* stamps) { stamps->Release(); });
    stamps_.Hold("old.gltf");
    ASSERT_EQ(loader.TryGet(Request("old.xoma")).status, ModelStatus::kPending);
    ASSERT_TRUE(stamps_.WaitUntilHolding());

    loader.BeginSession();
    ASSERT_EQ(WaitFor(loader, Request("new.xoma")).status, ModelStatus::kReady);
    WaitUntilIdle(loader);  // the worker counts as running a moment longer than its model takes to be ready

    EXPECT_TRUE(loader.IsIdle()) << "the ended session's load does not hold up the new session";
    stamps_.Release();
}

TEST_F(AssetLoaderSessionTest, AMaterialFileChangedDuringASessionReloadsEveryModelThatReadItBefore) {
    WriteAssetWithMaterials("car");
    WriteAssetWithMaterials("bus");
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto car = WaitFor(loader, Request("car.xoma"));
    // Edited after the car read it; the bus, requested later in the same session, gets the material the car read.
    stamps_.Change("example_material.xomp");
    const auto bus = WaitFor(loader, Request("bus.xoma"));
    ASSERT_EQ(bus.status, ModelStatus::kReady);

    loader.BeginSession();

    EXPECT_NE(WaitFor(loader, Request("car.xoma")).model, car.model);
    EXPECT_NE(WaitFor(loader, Request("bus.xoma")).model, bus.model) << "its material is older than the file";
}

TEST_F(AssetLoaderSessionTest, LoadsAModelAgainWhenAGltfFileAppearsNextToItsGlb) {
    test::WriteTriangleGlb(directory_.Path() / "car.glb");
    test::WriteTextFile(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping().dump());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto glb = WaitFor(loader, Request("car.xoma"));
    ASSERT_EQ(glb.model->geometry_file.extension(), std::filesystem::path(".glb"));

    test::WriteTriangleGltf(directory_.Path() / "car.gltf");  // preferred over the .glb, which is unchanged
    loader.BeginSession();
    const auto gltf = WaitFor(loader, Request("car.xoma"));

    ASSERT_EQ(gltf.status, ModelStatus::kReady);
    EXPECT_NE(gltf.model, glb.model);
    EXPECT_EQ(gltf.model->geometry_file.extension(), std::filesystem::path(".gltf"));
}

TEST_F(AssetLoaderSessionTest, DoesNotReuseAModelWhoseExternalFileWasModifiedWhileItWasRead) {
    WriteAssetWithExternalBuffer("road");
    // The buffer's time is now, i.e. it may have been written after it was read.
    stamps_.Set("road data.bin", FileStamp {true, 36, FileClockNow()});
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("road.xoma"));
    ASSERT_EQ(first.status, ModelStatus::kReady);

    loader.BeginSession();
    const auto second = WaitFor(loader, Request("road.xoma"));

    ASSERT_EQ(second.status, ModelStatus::kReady);
    EXPECT_NE(second.model, first.model);
}

TEST_F(AssetLoaderSessionTest, ASessionWithoutAssetRequestsKeepsTheCache) {
    test::WriteAsset(directory_.Path() / "car.xoma", AssetWithoutMaterialMapping());
    AssetLoader loader(reporter_, 2, stamps_.Reader());
    const auto first = WaitFor(loader, Request("car.xoma"));

    loader.BeginSession();  // e.g. a run that failed to start
    loader.BeginSession();

    EXPECT_EQ(WaitFor(loader, Request("car.xoma")).model, first.model);
}

TEST_F(AssetLoaderSessionTest, ManySessionsWhileModelsLoad) {
    for (int i = 0; i < 5; ++i) {
        test::WriteAsset(directory_.Path() / ("car" + std::to_string(i) + ".xoma"), AssetWithoutMaterialMapping(), true);
    }
    AssetLoader loader(reporter_, 3, stamps_.Reader());
    for (int session = 0; session < 20; ++session) {
        loader.BeginSession();
        for (int i = 0; i < 5; ++i) {
            loader.TryGet(Request("car" + std::to_string(i) + ".xoma"));
        }
    }

    for (int i = 0; i < 5; ++i) {
        EXPECT_EQ(WaitFor(loader, Request("car" + std::to_string(i) + ".xoma")).status, ModelStatus::kReady);
    }
}

TEST(AssetLoaderWorkersTest, DefaultWorkerCountIsBounded) {
    EXPECT_GE(AssetLoader::DefaultWorkerCount(), 1U);
    EXPECT_LE(AssetLoader::DefaultWorkerCount(), 4U);
}

}  // namespace
}  // namespace vecosim::assets
