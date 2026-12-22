// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_loader.h"

#include <algorithm>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <utility>

#include "assets/gltf_bounds.h"
#include "assets/gltf_file_loader.h"
#include "assets/model_reference.h"
#include "assets/open_material_file_loader.h"
#include "assets/polygon_extractor.h"
#include "assets/polygon_gltf_generator.h"

namespace vecosim::assets {

namespace {

constexpr std::size_t kMaxDefaultWorkers = 4;
constexpr std::size_t kMaxCachedPolygons = 4096;

std::string ReferenceKey(const ModelRequest& request) { return request.base_directory.u8string() + '\n' + request.model_reference; }

/// Exact binary key of a polygon and its height, so identical shapes share one model.
std::string PolygonKey(const ModelRequest& request) {
    std::string key(sizeof(float) * (2 * request.base_polygon.size() + 1), '\0');
    std::memcpy(key.data(), &request.height, sizeof(float));
    std::memcpy(key.data() + sizeof(float), request.base_polygon.data(), sizeof(float) * 2 * request.base_polygon.size());
    return key;
}

template <typename Object>
ModelRequest MakeRequest(const Object& object, const std::vector<glm::vec2>& polygon, const std::filesystem::path& base_directory) {
    return ModelRequest {object.model_reference(), base_directory, polygon, ExtrusionHeight(object.base().dimension())};
}

}  // namespace

ModelRequest MakeModelRequest(const osi3::MovingObject& object, const std::filesystem::path& base_directory) {
    return MakeRequest(object, PolygonExtractor::ExtractFromBaseMoving(object.base()), base_directory);
}

ModelRequest MakeModelRequest(const osi3::StationaryObject& object, const std::filesystem::path& base_directory) {
    return MakeRequest(object, PolygonExtractor::ExtractFromBaseStationary(object.base()), base_directory);
}

AssetLoader::AssetLoader(std::shared_ptr<report::Reporter> reporter, const std::size_t worker_count)
    : reporter_(std::move(reporter)),
      open_material_problems_(std::make_shared<OpenMaterialProblemCollector>()),
      open_materials_(std::make_unique<OpenMaterialRegistry>(open_material_problems_)) {
    if (!reporter_) {
        throw std::invalid_argument("AssetLoader needs a reporter.");
    }
    const std::size_t count = std::max<std::size_t>(worker_count, 1);
    workers_.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        workers_.emplace_back([this] { WorkerLoop(); });
    }
}

AssetLoader::~AssetLoader() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
        jobs_.clear();
    }
    job_available_.notify_all();
    for (auto& worker : workers_) {
        worker.join();
    }
}

std::size_t AssetLoader::DefaultWorkerCount() { return std::clamp<std::size_t>(std::thread::hardware_concurrency() / 2, 1, kMaxDefaultWorkers); }

ModelLookup AssetLoader::TryGet(const ModelRequest& request) {
    if (!request.model_reference.empty()) {
        const std::string key = ReferenceKey(request);
        bool queued = false;
        {
            const std::lock_guard lock(mutex_);
            const auto found = references_.find(key);
            if (found == references_.end()) {
                auto placeholder = std::make_shared<Entry>();
                references_.emplace(key, placeholder);
                jobs_.push_back({key, request.model_reference, request.base_directory, std::move(placeholder)});
                queued = true;
            } else if (!found->second->done) {
                return {ModelStatus::kPending, nullptr};
            } else if (found->second->model) {
                return {ModelStatus::kReady, found->second->model};
            }
        }
        if (queued) {
            job_available_.notify_one();
            return {ModelStatus::kPending, nullptr};
        }
    }
    return BasePolygonModel(request);
}

bool AssetLoader::IsIdle() const {
    const std::lock_guard lock(mutex_);
    return jobs_.empty() && running_jobs_ == 0;
}

std::vector<report::Report> AssetLoader::TakeOpenMaterialReports(const OpenMaterialReportFilter& filter) {
    if (!IsIdle()) {
        return {};
    }
    return open_material_problems_->TakeSummaries(filter);
}

void AssetLoader::WorkerLoop() {
    while (true) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            job_available_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            if (stopping_) {
                return;
            }
            job = std::move(jobs_.front());
            jobs_.pop_front();
            ++running_jobs_;
        }
        try {
            RunJob(job);
        } catch (const std::exception& error) {
            // Unexpected failures (e.g. out of memory) must neither kill the worker nor leave the entry pending.
            ReportUnexpected(job, error.what());
        } catch (...) {
            ReportUnexpected(job, "unknown error");
        }
        const std::lock_guard lock(mutex_);
        // Ends a failed resolution (the reference keeps its placeholder without a model). A resolved reference already
        // points to the shared asset entry instead, which RunJob() completes.
        job.placeholder->done = true;
        --running_jobs_;
    }
}

void AssetLoader::ReportUnexpected(const Job& job, const std::string& what) const noexcept {
    try {
        Report(report::Severity::kError, std::filesystem::u8path(job.model_reference), "Loading the model failed unexpectedly: " + what, "Check the asset files.");
    } catch (...) {  // NOLINT(bugprone-empty-catch): reporting must not throw out of a worker thread
    }
}

void AssetLoader::RunJob(const Job& job) {
    const auto resolution = ResolveModelReference(job.model_reference, job.base_directory);
    for (const auto& problem : resolution.reports) {
        reporter_->Submit(problem);
    }
    if (!resolution.resolved) {
        return;
    }

    std::shared_ptr<Entry> asset_entry;
    {
        const std::lock_guard lock(mutex_);
        auto new_entry = std::make_shared<Entry>();  // allocated before inserting, so the cache never holds null
        const auto [found, inserted] = assets_.try_emplace(resolution.resolved->asset_file.u8string(), new_entry);
        // Either a new entry to load here, or the entry of another reference to the same asset, which another job
        // loads (or has loaded); the reference shares it in both cases.
        references_[job.reference_key] = found->second;
        if (!inserted) {
            return;
        }
        asset_entry = std::move(new_entry);
    }

    std::shared_ptr<const ModelData> model;
    try {
        model = LoadAsset(resolution.resolved->asset_file, resolution.resolved->geometry_file);
    } catch (...) {
        const std::lock_guard lock(mutex_);
        asset_entry->done = true;
        throw;
    }
    const std::lock_guard lock(mutex_);
    asset_entry->model = std::move(model);
    asset_entry->done = true;
}

std::shared_ptr<const ModelData> AssetLoader::LoadAsset(const std::filesystem::path& asset_file, const std::filesystem::path& geometry_file) const {
    auto model = std::make_shared<ModelData>();
    model->geometry = ObjectGeometry::kAsset;
    model->origin = ModelOrigin::kGroundCenter;
    model->asset_file = asset_file;
    model->geometry_file = geometry_file;

    try {
        model->asset = LoadAssetFile(asset_file);
    } catch (const OpenMaterialError& error) {
        open_material_problems_->Add(OpenMaterialProblem::kInvalidAssetFile, asset_file.u8string(), error.what());
        return nullptr;
    }
    const AssetFile& asset = *model->asset;  // NOLINT(bugprone-unchecked-optional-access): assigned above
    if (asset.unknown_version) {
        open_material_problems_->Add(OpenMaterialProblem::kUnknownAssetVersion, asset_file.u8string(), UnknownVersionReason(*asset.unknown_version));
    }
    model->bounds = AssetBounds(asset.metadata.bounding_box);

    std::filesystem::path mapping_file;
    if (const auto& mapping_uri = asset.material_mapping_uri) {
        mapping_file = (asset_file.parent_path() / std::filesystem::u8path(*mapping_uri)).lexically_normal();
        try {
            const MaterialMappingFile& mapping = model->material_mapping.emplace(LoadMaterialMappingFile(mapping_file));
            if (const auto& unknown_version = mapping.unknown_version) {
                open_material_problems_->Add(OpenMaterialProblem::kUnknownMaterialMappingVersion, mapping_file.u8string(), UnknownVersionReason(*unknown_version));
            }
        } catch (const OpenMaterialError& error) {
            // The geometry is still usable without material information.
            open_material_problems_->Add(OpenMaterialProblem::kInvalidMaterialMappingFile, mapping_file.u8string(), error.what());
        }
    }

    auto gltf = LoadGltfFile(geometry_file);
    if (!gltf.warning.empty()) {
        Report(report::Severity::kWarning, geometry_file, "glTF file " + geometry_file.u8string() + ": " + gltf.warning, "Check the export settings of the 3D model.");
    }
    if (!gltf.model) {
        Report(report::Severity::kError, geometry_file, "Invalid glTF file " + geometry_file.u8string() + ": " + gltf.error,
               "Check the file with a glTF validator and export it again.");
        return nullptr;
    }
    model->gltf = std::move(*gltf.model);
    model->compressed_images = std::move(gltf.compressed_images);
    model->open_materials = open_materials_->Resolve(model->gltf, model->material_mapping, mapping_file);
    model->wheel_nodes = FindWheelNodes(model->gltf);
    std::vector<std::string> skin_warnings;
    model->skins = LoadSkinRigs(model->gltf, &skin_warnings);
    for (const auto& warning : skin_warnings) {
        Report(report::Severity::kWarning, geometry_file, "glTF file " + geometry_file.u8string() + ": " + warning, "Check the skin of the model in a glTF viewer.");
    }
    return model;
}

ModelLookup AssetLoader::BasePolygonModel(const ModelRequest& request) {
    if (!PolygonExtractor::IsValidPolygon(request.base_polygon, true)) {
        return {ModelStatus::kNone, nullptr};
    }
    const std::string key = PolygonKey(request);
    {
        const std::lock_guard lock(mutex_);
        if (const auto found = polygons_.find(key); found != polygons_.end()) {
            return found->second ? ModelLookup {ModelStatus::kReady, found->second} : ModelLookup {ModelStatus::kNone, nullptr};
        }
    }

    std::shared_ptr<const ModelData> model;
    if (auto gltf = PolygonGltfGenerator::Generate(request.base_polygon, request.height)) {
        auto data = std::make_shared<ModelData>();
        data->geometry = ObjectGeometry::kBasePolygon;
        data->origin = ModelOrigin::kBoundingBoxCenter;
        data->gltf = std::move(*gltf);
        data->bounds = GltfToOsi(ComputeSceneBounds(data->gltf).value_or(scene::Bounds {}));
        model = std::move(data);
    }
    const std::lock_guard lock(mutex_);
    // Polygons that change every frame (e.g. noisy traces) would grow the cache without limit; when it is full, it is
    // emptied and refills with the polygons still in use.
    if (polygons_.size() >= kMaxCachedPolygons) {
        polygons_.clear();
    }
    // If another thread generated the same polygon meanwhile, keep the first model so all users share it.
    const auto& shared = polygons_.try_emplace(key, model).first->second;
    return shared ? ModelLookup {ModelStatus::kReady, shared} : ModelLookup {ModelStatus::kNone, nullptr};
}

void AssetLoader::Report(const report::Severity severity, const std::filesystem::path& file, const std::string& message, const std::string& hint) const {
    reporter_->Submit({severity, file.filename().u8string(), message, hint});
}

}  // namespace vecosim::assets
