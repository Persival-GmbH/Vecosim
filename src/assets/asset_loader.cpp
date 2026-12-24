// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_loader.h"

#include <algorithm>
#include <chrono>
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

/// Coarsest modification time resolution of common file systems (FAT); a file whose time lies this close before the
/// start of loading may have been written after it was read.
constexpr std::chrono::seconds kFileTimeResolution {2};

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

AssetLoader::AssetLoader(std::shared_ptr<report::Reporter> reporter, const std::size_t worker_count, FileStampReader stamp_reader)
    : reporter_(std::move(reporter)),
      stamp_reader_(std::move(stamp_reader)),
      open_material_problems_(std::make_shared<OpenMaterialProblemCollector>()),
      open_materials_(std::make_unique<OpenMaterialRegistry>(open_material_problems_, stamp_reader_ ? stamp_reader_ : FileStampReader(ReadFileStamp))) {
    if (!reporter_) {
        throw std::invalid_argument("AssetLoader needs a reporter.");
    }
    if (!stamp_reader_) {
        throw std::invalid_argument("AssetLoader needs a file stamp reader.");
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
    entry_done_.notify_all();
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
                jobs_.push_back({key, request.model_reference, request.base_directory, std::move(placeholder), session_});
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

void AssetLoader::BeginSession() {
    // Dropped entries are destroyed after the lock is released; freeing large models takes a moment.
    std::vector<std::shared_ptr<Entry>> dropped;
    {
        const std::lock_guard lock(mutex_);
        const std::uint64_t ended = session_;
        ++session_;
        // A session that asked for no asset (e.g. a run that failed to start) says nothing about which models are still
        // needed; the cache is then kept as it was, as if the ended session had used all of it.
        const bool used_assets = std::any_of(assets_.begin(), assets_.end(), [ended](const auto& asset) { return asset.second->session == ended; });
        if (!used_assets) {
            for (auto& [key, entry] : assets_) {
                entry->session = ended;
            }
        }
        // Nobody waits for the queued jobs any more: their references are forgotten with the ended session. Running
        // jobs finish, but notice the new session and leave the caches alone (see ClaimAssetEntry()); they no longer
        // count in IsIdle().
        jobs_.clear();
        references_.clear();
        for (auto it = assets_.begin(); it != assets_.end();) {
            // Entries still loading are kept: a request of the new session waits for them and checks them like any
            // cached entry, instead of loading the same files at the same time.
            if (it->second->done && it->second->session != ended) {
                dropped.push_back(std::move(it->second));
                it = assets_.erase(it);
            } else {
                ++it;
            }
        }
    }
    // Material files are loaded again with the assets that are loaded again, and all problems are reported again.
    open_materials_->Clear();
    open_material_problems_->ForgetReported();
}

bool AssetLoader::IsIdle() const {
    const std::lock_guard lock(mutex_);
    // Queued jobs are all of this session (BeginSession() drops the others).
    return jobs_.empty() && running_jobs_.count(session_) == 0;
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
            ++running_jobs_[job.session];
        }
        try {
            RunJob(job);
        } catch (const std::exception& error) {
            // Unexpected failures (e.g. out of memory) must neither kill the worker nor leave the entry pending.
            ReportUnexpected(job, error.what());
        } catch (...) {
            ReportUnexpected(job, "unknown error");
        }
        {
            const std::lock_guard lock(mutex_);
            // Ends a failed resolution (the reference keeps its placeholder without a model). A resolved reference
            // already points to the shared asset entry instead, which RunJob() completes.
            job.placeholder->done = true;
            const auto running = running_jobs_.find(job.session);
            if (--running->second == 0) {
                running_jobs_.erase(running);
            }
        }
        entry_done_.notify_all();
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

    std::shared_ptr<const Entry> previous;
    // Allocated before the lock is taken, so the cache never holds null.
    const std::shared_ptr<Entry> asset_entry = ClaimAssetEntry(job, resolution.resolved->asset_file.u8string(), std::make_shared<Entry>(), &previous);
    if (!asset_entry) {
        return;
    }
    try {
        // An entry that an earlier session is still loading is checked once it is done: a file may have been edited
        // after it was read, and the stamps taken before reading tell.
        if (previous && !WaitUntilDone(*previous)) {
            const std::lock_guard lock(mutex_);
            asset_entry->done = true;  // the loader is being destroyed
            return;
        }
        if (previous && CanReuse(*previous, resolution.resolved->geometry_file)) {
            const std::lock_guard lock(mutex_);
            asset_entry->model = previous->model;
            asset_entry->files = previous->files;
            asset_entry->reusable = true;
            asset_entry->done = true;
            return;
        }
        LoadAssetEntry(*asset_entry, resolution.resolved->asset_file, resolution.resolved->geometry_file);
    } catch (...) {
        const std::lock_guard lock(mutex_);
        asset_entry->done = true;
        throw;
    }
}

std::shared_ptr<AssetLoader::Entry> AssetLoader::ClaimAssetEntry(const Job& job, const std::string& asset_key, std::shared_ptr<Entry> new_entry,
                                                                 std::shared_ptr<const Entry>* previous) {
    const std::lock_guard lock(mutex_);
    if (job.session != session_) {
        // A new session began meanwhile; it resolves the reference again with a job of its own.
        return nullptr;
    }
    const auto found = assets_.find(asset_key);
    if (found != assets_.end() && found->second->session == session_) {
        // Another reference to the same asset has claimed the entry in this session: the reference shares it.
        references_[job.reference_key] = found->second;
        return nullptr;
    }
    // A new entry to load or check here; an entry of an earlier session, done or still loading, is the candidate for
    // reuse.
    if (found != assets_.end()) {
        *previous = found->second;
    }
    new_entry->session = session_;
    assets_[asset_key] = new_entry;
    references_[job.reference_key] = new_entry;
    return new_entry;
}

bool AssetLoader::WaitUntilDone(const Entry& entry) {
    // The entry is being loaded by another running job, which notifies entry_done_ when it has finished.
    std::unique_lock lock(mutex_);
    entry_done_.wait(lock, [this, &entry] { return stopping_ || entry.done; });
    return entry.done;
}

bool AssetLoader::CanReuse(const Entry& previous, const std::filesystem::path& geometry_file) const {
    // A glTF file exported next to a binary one resolves to another geometry file without changing the old files.
    return previous.reusable && previous.model && previous.model->geometry_file == geometry_file && FilesUnchanged(previous.files, stamp_reader_);
}

void AssetLoader::LoadAssetEntry(Entry& entry, const std::filesystem::path& asset_file, const std::filesystem::path& geometry_file) const {
    LoadedAsset loaded = LoadAsset(asset_file, geometry_file);
    const bool reusable = loaded.model && !loaded.problems && !loaded.changed_while_loading;
    const std::lock_guard lock(mutex_);
    entry.model = std::move(loaded.model);
    entry.files = reusable ? std::move(loaded.files) : std::vector<StampedFile> {};
    entry.reusable = reusable;
    entry.done = true;
}

AssetLoader::LoadedAsset AssetLoader::LoadAsset(const std::filesystem::path& asset_file, const std::filesystem::path& geometry_file) const {
    // Every file is stamped before it is read, so that a change while it is read shows up as a change in the next
    // session. Only the external files of the glTF model are known after reading; they are stamped afterwards, and the
    // model is not reused if one of them was modified around the time it was read.
    const std::int64_t load_start = FileClockNow() - std::chrono::duration_cast<std::filesystem::file_time_type::duration>(kFileTimeResolution).count();
    LoadedAsset loaded;
    loaded.files.push_back({asset_file, stamp_reader_(asset_file)});
    auto model = std::make_shared<ModelData>();
    model->geometry = ObjectGeometry::kAsset;
    model->origin = ModelOrigin::kGroundCenter;
    model->asset_file = asset_file;
    model->geometry_file = geometry_file;

    try {
        model->asset = LoadAssetFile(asset_file);
    } catch (const OpenMaterialError& error) {
        open_material_problems_->Add(OpenMaterialProblem::kInvalidAssetFile, asset_file.u8string(), error.what());
        loaded.problems = true;
        return loaded;
    }
    const AssetFile& asset = *model->asset;  // NOLINT(bugprone-unchecked-optional-access): assigned above
    if (asset.unknown_version) {
        open_material_problems_->Add(OpenMaterialProblem::kUnknownAssetVersion, asset_file.u8string(), UnknownVersionReason(*asset.unknown_version));
        loaded.problems = true;
    }
    model->bounds = AssetBounds(asset.metadata.bounding_box);

    std::filesystem::path mapping_file;
    if (const auto& mapping_uri = asset.material_mapping_uri) {
        mapping_file = (asset_file.parent_path() / std::filesystem::u8path(*mapping_uri)).lexically_normal();
        loaded.files.push_back({mapping_file, stamp_reader_(mapping_file)});
        try {
            const MaterialMappingFile& mapping = model->material_mapping.emplace(LoadMaterialMappingFile(mapping_file));
            if (const auto& unknown_version = mapping.unknown_version) {
                open_material_problems_->Add(OpenMaterialProblem::kUnknownMaterialMappingVersion, mapping_file.u8string(), UnknownVersionReason(*unknown_version));
                loaded.problems = true;
            }
        } catch (const OpenMaterialError& error) {
            // The geometry is still usable without material information.
            open_material_problems_->Add(OpenMaterialProblem::kInvalidMaterialMappingFile, mapping_file.u8string(), error.what());
            loaded.problems = true;
        }
    }

    loaded.files.push_back({geometry_file, stamp_reader_(geometry_file)});
    auto gltf = LoadGltfFile(geometry_file);
    if (!gltf.warning.empty()) {
        Report(report::Severity::kWarning, geometry_file, "glTF file " + geometry_file.u8string() + ": " + gltf.warning, "Check the export settings of the 3D model.");
        loaded.problems = true;
    }
    if (!gltf.model) {
        Report(report::Severity::kError, geometry_file, "Invalid glTF file " + geometry_file.u8string() + ": " + gltf.error,
               "Check the file with a glTF validator and export it again.");
        loaded.problems = true;
        return loaded;
    }
    model->gltf = std::move(*gltf.model);
    model->compressed_images = std::move(gltf.compressed_images);
    const auto external_files = StampFiles(GltfExternalFiles(model->gltf, geometry_file), stamp_reader_);
    loaded.changed_while_loading = ModifiedSince(external_files, load_start);
    loaded.files.insert(loaded.files.end(), external_files.begin(), external_files.end());
    model->open_materials = open_materials_->Resolve(model->gltf, model->material_mapping, mapping_file);
    loaded.files.insert(loaded.files.end(), model->open_materials.material_files.begin(), model->open_materials.material_files.end());
    loaded.problems = loaded.problems || model->open_materials.file_problems;
    model->wheel_nodes = FindWheelNodes(model->gltf);
    std::vector<std::string> skin_warnings;
    model->skins = LoadSkinRigs(model->gltf, &skin_warnings);
    for (const auto& warning : skin_warnings) {
        Report(report::Severity::kWarning, geometry_file, "glTF file " + geometry_file.u8string() + ": " + warning, "Check the skin of the model in a glTF viewer.");
    }
    loaded.problems = loaded.problems || !skin_warnings.empty();
    loaded.model = std::move(model);
    return loaded;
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
