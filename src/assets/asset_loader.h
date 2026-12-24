// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_ASSET_LOADER_H_
#define VECOSIM_ASSETS_ASSET_LOADER_H_

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "osi_object.pb.h"
#include <glm/glm.hpp>

#include "assets/file_stamp.h"
#include "assets/gltf_model.h"
#include "assets/object_geometry_choice.h"
#include "assets/open_material_problems.h"
#include "assets/open_material_registry.h"
#include "assets/open_material_types.h"
#include "assets/skin_rig.h"
#include "assets/wheel_nodes.h"
#include "report/reporter.h"
#include "scene/scene_builder.h"
#include "texture/block_compression.h"

namespace vecosim::assets {

/**
 * @brief Where the origin of a model lies relative to the object it stands for.
 */
enum class ModelOrigin : std::uint8_t {
    kGroundCenter,      ///< Center of the bounding box projected to the ground (OpenMATERIAL 3D assets).
    kBoundingBoxCenter  ///< Center of the bounding box, like the OSI object position (extruded base polygons).
};

/**
 * @brief A loaded model, ready for upload to the GPU. Immutable and shared between all objects that use it.
 *
 * The glTF model is in the glTF frame (y up); GltfToOsiMatrix() maps it onto the OSI object frame. Images are
 * decoded to RGBA, and 8-bit images are block-compressed into compressed_images instead (see LoadGltfFile()).
 */
struct ModelData {
    ObjectGeometry geometry = ObjectGeometry::kAsset;     ///< kAsset or kBasePolygon.
    tinygltf::Model gltf;                                 ///< The model in the glTF frame.
    texture::CompressedImages compressed_images;          ///< Compressed texture of each glTF image, see GltfLoadResult.
    scene::Bounds bounds;                                 ///< Bounding box in the OSI object frame, relative to the model origin.
    ModelOrigin origin = ModelOrigin::kGroundCenter;      ///< Where the model origin lies.
    std::filesystem::path asset_file;                     ///< The `.xoma` file; empty for base polygons.
    std::filesystem::path geometry_file;                  ///< The `.gltf` or `.glb` file; empty for base polygons.
    std::optional<AssetFile> asset;                       ///< The parsed asset file; only for assets.
    std::optional<MaterialMappingFile> material_mapping;  ///< The asset's material mapping, if it has a valid one.
    OpenMaterialAssignments open_materials;               ///< OpenMATERIAL 3D material of each glTF material; empty for base polygons.
    std::vector<WheelNode> wheel_nodes;                   ///< Wheel group nodes that OSI wheel data animates.
    std::vector<SkinRig> skins;                           ///< The skins of the model, posed by OSI pedestrian bones.
};

/**
 * @brief What the scene asks for: the model of one OSI object (or of the environment).
 */
struct ModelRequest {
    std::string model_reference;             ///< OSI `model_reference`; may be empty.
    std::filesystem::path base_directory;    ///< Folder relative references are resolved against, e.g. the trace folder.
    std::vector<glm::vec2> base_polygon;     ///< OSI `base_polygon` in the object frame; may be empty.
    float height = kDefaultExtrusionHeight;  ///< Extrusion height of the base polygon in meters.
};

/**
 * @brief Builds the request for a moving object.
 * @param object The object.
 * @param base_directory Folder relative references are resolved against.
 * @return The request with model reference, base polygon and extrusion height.
 */
ModelRequest MakeModelRequest(const osi3::MovingObject& object, const std::filesystem::path& base_directory);

/**
 * @brief Builds the request for a stationary object.
 * @param object The object.
 * @param base_directory Folder relative references are resolved against.
 * @return The request with model reference, base polygon and extrusion height.
 */
ModelRequest MakeModelRequest(const osi3::StationaryObject& object, const std::filesystem::path& base_directory);

/**
 * @brief State of a model lookup.
 */
enum class ModelStatus : std::uint8_t {
    kPending,  ///< The asset is still loading; ask again later.
    kReady,    ///< The model is available.
    kNone      ///< There is no model; draw the default box.
};

/**
 * @brief Result of AssetLoader::TryGet().
 */
struct ModelLookup {
    ModelStatus status = ModelStatus::kNone;  ///< State of the lookup.
    std::shared_ptr<const ModelData> model;   ///< The model if the status is kReady, otherwise null.
};

/**
 * @brief Loads object models asynchronously and caches them.
 *
 * The scene calls TryGet() for every object on every frame; it never blocks on file I/O. The first request for a
 * model reference queues a job on one of the worker threads, which resolves the reference, loads and validates the
 * asset file (and its material mapping), and loads the glTF file with decoded images. Results are cached by resolved
 * asset file, so every asset is loaded once, however many objects or differently spelled references use it.
 * Base polygon models are generated on the calling thread (cheap) and cached by polygon and height.
 *
 * Problems (unresolvable reference, invalid glTF) are reported once per file and session through the reporter with
 * the file name as source; the object then falls back to its base polygon or the default box. Invalid OpenMATERIAL 3D
 * files (asset, material mapping and material files) are instead collected and reported as one summary per kind of file,
 * see TakeOpenMaterialReports(). The material files of an asset are resolved through its material mapping
 * (ModelData::open_materials); each material file is loaded once per session.
 *
 * Results are cached across sessions (a trace opened, a TCP connection, a live run; see BeginSession()), so a large
 * environment used again is not loaded again. Within a session every result, including failures, is kept. In each new
 * session:
 * - every model reference is resolved again (cheap), since the same reference may name another file from another
 *   folder; references that resolve to the same asset file share the model, whatever folder they come from;
 * - a model is reused only if it was loaded without problems and every file it was built from (the asset, its material
 *   mapping and material files, the glTF file with its external buffers and images) still has the size and
 *   modification time it had when it was loaded (see FileStamp); otherwise it is loaded again, so a file fixed on disk
 *   takes effect and its problems are reported again; a model that an ended session is still loading is checked the
 *   same way once it is loaded, so an edit made while it was read takes effect too;
 * - failures are retried;
 * - the models the ended session did not use are dropped, which bounds the memory to the models of two sessions.
 *
 * The file checks run on the worker threads. References are trusted like any local file path (absolute paths and ".."
 * are allowed, as in OSI). All methods are thread-safe. The destructor drops queued jobs and waits for the jobs that
 * are running, so no thread outlives the loader.
 */
class AssetLoader {
   public:
    /**
     * @brief Starts the worker threads.
     * @param reporter Receives all problems; must not be null.
     * @param worker_count Number of worker threads; at least one is started.
     * @param stamp_reader Reads the stamps of files to tell whether a cached model is still up to date; must not be
     *   empty. Tests inject their own.
     */
    explicit AssetLoader(std::shared_ptr<report::Reporter> reporter, std::size_t worker_count = DefaultWorkerCount(), FileStampReader stamp_reader = ReadFileStamp);

    /// Drops queued jobs, waits for running jobs and joins the worker threads.
    ~AssetLoader();

    AssetLoader(const AssetLoader&) = delete;
    AssetLoader(AssetLoader&&) = delete;
    AssetLoader& operator=(const AssetLoader&) = delete;
    AssetLoader& operator=(AssetLoader&&) = delete;

    /**
     * @brief Returns the model for a request without blocking, starting to load it on the first call.
     *
     * Fallback chain: the referenced asset if it resolves and loads, otherwise the extruded base polygon if
     * the request has one with at least 3 points, otherwise kNone. While the asset is loading, the status is kPending.
     *
     * @param request The model reference and fallback data of an object.
     * @return The status and, if ready, the model.
     */
    ModelLookup TryGet(const ModelRequest& request);

    /**
     * @brief Starts a new session, e.g. when a trace is opened or a live run starts; see the class description.
     *
     * Requests are answered again from scratch: until a reference is resolved and its cached model checked, TryGet()
     * returns kPending for it. Problems (unresolvable references, invalid files) are reported again. Queued jobs of the
     * ended session are dropped. Returns quickly; the file checks run on the worker threads.
     */
    void BeginSession();

    /**
     * @brief Checks whether all assets requested in this session have been loaded.
     * @return True if no job of this session is queued or running; jobs that ended sessions left running do not count.
     */
    [[nodiscard]] bool IsIdle() const;

    /**
     * @brief Returns the summaries of the invalid OpenMATERIAL 3D files found so far, once loading has settled.
     *
     * While assets are loading (see IsIdle()), nothing is returned, so that the summaries cover all files of the loaded
     * assets. Each file is reported at most once per session; files found later come in follow-up summaries, see
     * OpenMaterialProblemCollector.
     *
     * @param filter Which kinds of files are reported; the files of the others are kept for when they are allowed.
     * @return The summaries to submit to the reporter; empty while loading.
     */
    std::vector<report::Report> TakeOpenMaterialReports(const OpenMaterialReportFilter& filter);

    /// @return The default number of worker threads: half the hardware threads, between 1 and 4.
    static std::size_t DefaultWorkerCount();

   private:
    /// Cache entry of an asset; written by the worker that loads it. Not changed after `done`, except `session`.
    struct Entry {
        bool done = false;                       ///< True once loading has finished.
        std::shared_ptr<const ModelData> model;  ///< The model; null if loading failed.
        std::vector<StampedFile> files;          ///< The files the model was built from, with their stamps.
        bool reusable = false;                   ///< Loaded without problems, so later sessions may keep it while its files are unchanged.
        std::uint64_t session = 0;               ///< The last session that used the entry.
    };

    /// A queued reference to resolve and load.
    struct Job {
        std::string reference_key;
        std::string model_reference;
        std::filesystem::path base_directory;
        std::shared_ptr<Entry> placeholder;  ///< Entry of the reference until it is resolved.
        std::uint64_t session = 0;           ///< The session that requested it.
    };

    /// Result of loading an asset.
    struct LoadedAsset {
        std::shared_ptr<const ModelData> model;  ///< Null if loading failed.
        std::vector<StampedFile> files;          ///< Every file the model was built from, stamped before it was read where possible.
        bool problems = false;                   ///< A problem was reported or collected while loading.
        bool changed_while_loading = false;      ///< A file stamped after reading was modified while (or just before) it was read.
    };

    void WorkerLoop();
    void RunJob(const Job& job);
    void ReportUnexpected(const Job& job, const std::string& what) const noexcept;
    std::shared_ptr<Entry> ClaimAssetEntry(const Job& job, const std::string& asset_key, std::shared_ptr<Entry> new_entry, std::shared_ptr<const Entry>* previous);
    bool WaitUntilDone(const Entry& entry);
    bool CanReuse(const Entry& previous, const std::filesystem::path& geometry_file) const;
    void LoadAssetEntry(Entry& entry, const std::filesystem::path& asset_file, const std::filesystem::path& geometry_file) const;
    LoadedAsset LoadAsset(const std::filesystem::path& asset_file, const std::filesystem::path& geometry_file) const;
    ModelLookup BasePolygonModel(const ModelRequest& request);
    void Report(report::Severity severity, const std::filesystem::path& file, const std::string& message, const std::string& hint) const;

    std::shared_ptr<report::Reporter> reporter_;
    FileStampReader stamp_reader_;
    std::shared_ptr<OpenMaterialProblemCollector> open_material_problems_;  ///< Thread-safe.
    std::unique_ptr<OpenMaterialRegistry> open_materials_;                  ///< Thread-safe.
    mutable std::mutex mutex_;
    std::condition_variable job_available_;
    std::deque<Job> jobs_;
    std::map<std::uint64_t, std::size_t> running_jobs_;  ///< Number of running jobs by the session that requested them.
    std::condition_variable entry_done_;                 ///< Notified whenever a job has finished, so its entry is done.
    bool stopping_ = false;
    std::uint64_t session_ = 0;                                                   ///< Increased by BeginSession().
    std::unordered_map<std::string, std::shared_ptr<Entry>> references_;          ///< By base directory and model reference; of this session only.
    std::unordered_map<std::string, std::shared_ptr<Entry>> assets_;              ///< By resolved asset file.
    std::unordered_map<std::string, std::shared_ptr<const ModelData>> polygons_;  ///< By polygon and height; null if degenerate.
    std::vector<std::thread> workers_;
};

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_ASSET_LOADER_H_
