// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/scene_view_renderer.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <future>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <glad/glad.h>

#include "assets/asset_loader.h"
#include "assets/gltf_file_loader.h"
#include "osi/host_vehicle.h"
#include "osi/osi_normalization.h"
#include "render/frame_policy.h"
#include "render/model/gpu_model.h"
#include "render/scene_renderer.h"
#include "visualization/detected_objects.h"
#include "visualization/gpu_model_eviction.h"
#include "visualization/lane_boundary.h"
#include "visualization/render_mapping.h"
#include "visualization/road_surfaces.h"
#include "visualization/scene_composer.h"
#include "visualization/sensor_point_clouds.h"
#include "weather/road_spray.h"
#include "weather/weather_parameters.h"

namespace vecosim::visualization {

namespace {
constexpr const char* kReportSource = "3D view";

/// GPU models not drawn for this many frames are deleted; they are uploaded again when needed.
constexpr std::uint64_t kGpuModelIdleFrames = 600;

/// The coordinate system model, relative to the runtime asset folder.
const std::filesystem::path kCoordinateFrameModel = std::filesystem::path("coordinate_frame") / "coordinate_frame.glb";
}  // namespace

struct SceneViewRenderer::State {
    struct GpuEntry {
        std::shared_ptr<const assets::ModelData> model;  ///< Keeps the key pointer valid.
        std::unique_ptr<render::GpuModel> gpu_model;     ///< Null if the model has nothing that can be drawn.
        std::uint64_t last_used_frame = 0;
        bool warnings_reported = false;
    };

    std::shared_ptr<report::Reporter> reporter;
    std::unique_ptr<assets::AssetLoader> asset_loader;
    std::vector<std::future<void>> retired_asset_loaders;  ///< Old loaders, destroyed in the background.
    render::SceneRenderer renderer;
    std::map<const assets::ModelData*, GpuEntry> gpu_models;
    std::uint64_t frame_counter = 0;
    bool gpu_models_outdated = false;
    bool new_session = false;               ///< ResetAssets() was called; model warnings are reported again in the next Render().
    std::uint64_t session_start_frame = 0;  ///< First frame of the session; model warnings are reported for models drawn since.
    bool initialized = false;
    bool missing_open_material_reported = false;  ///< MissingOpenMaterialNotice() was reported in this session.
    bool show_occluded_detections = false;        ///< Point clouds are drawn on top of everything.
    WarningOptions warning_options;

    // The frame set: the ground-truth source's frame (`frame`) and the messages whose sensor output is drawn.
    struct SensorFrame {
        std::string stream;                            ///< PointCloudId::stream: the producer of a live stream, or empty.
        std::shared_ptr<const osi3::SensorData> data;  ///< The message.
        bool ground_truth_source = false;              ///< The message is `frame` itself.

        bool operator==(const SensorFrame& other) const { return stream == other.stream && data == other.data && ground_truth_source == other.ground_truth_source; }
    };

    std::shared_ptr<const osi3::SensorData> frame;
    std::vector<SensorFrame> sensor_frames;
    std::uint64_t frame_set_serial = 0;  ///< Increased by every SetFrameSet() and Clear().
    std::filesystem::path base_directory;
    std::int64_t frame_time = 0;  ///< Time of the frame relative to the first frame, in nanoseconds.
    std::filesystem::path asset_directory;
    bool asset_directory_changed = true;
    LightingOptions lighting;
    RenderOptions render_options;
    SceneVisibility chosen_visibility;  ///< The elements chosen in the left menu (SetVisibility()).
    bool ground_truth_visible = true;   ///< Whether the ground-truth source's stream is shown (data::FrameSet).
    SceneVisibility visibility;         ///< The elements drawn: DrawnVisibility() of the two above.

    void UpdateVisibility() { visibility = DrawnVisibility(chosen_visibility, ground_truth_visible); }

    // Scene of the frame, composed again only when the frame, the base directory or the visibility changes, or while
    // models are still loading (repaints for camera moves reuse it).
    std::shared_ptr<const osi3::SensorData> scene_frame;
    std::filesystem::path scene_base_directory;
    SceneVisibility scene_visibility;
    SceneComposition scene;

    // Overlays of the frame set, composed again only when the frame set or the visibility changes.
    std::uint64_t overlay_serial = 0;
    SceneVisibility overlay_visibility;
    SceneOverlays overlays;
    std::shared_ptr<const std::vector<render::LineSet>> overlay_lines;  ///< overlays.lines and the detected object outlines, shared with the renderer.
    // Lane boundary mesh, built again only when the frame changes; uploaded by the renderer only when it changes.
    std::shared_ptr<const osi3::SensorData> lane_mesh_frame;
    std::shared_ptr<const std::vector<render::FlatVertex>> lane_mesh;
    std::vector<SceneLabel> labels;  ///< Labels of the last rendered frame.

    // Wet lanes and road spray, shown with the environmental effects. The wetness mesh is built again only when the
    // frame changes; the spray keeps a short history of the vehicles (see weather::RoadSpray).
    std::shared_ptr<const osi3::SensorData> road_wetness_frame;
    std::shared_ptr<const std::vector<render::FlatVertex>> road_wetness;
    weather::RoadSpray road_spray;

    // Sensor point clouds of the frame set, read again only when the frame set changes.
    std::uint64_t point_cloud_serial = 0;
    std::vector<SensorPointCloud> point_clouds;
    std::map<PointCloudId, PointCloudStyle> point_cloud_styles;

    // Detected objects of the frame, composed again only when the frame or their options change.
    DetectedObjectOptions detected_object_options;
    std::uint64_t detected_object_serial = 0;
    DetectedObjectOptions composed_detected_object_options;
    DetectedObjects detected_objects;

    std::unique_ptr<render::GpuModel> coordinate_frame_model;
    bool coordinate_frame_model_failed = false;  ///< Reported; not tried again until the asset folder changes.
    bool scene_valid = false;                    ///< scene is current for scene_frame (no model was still loading).
    bool labels_valid = false;                   ///< labels belong to the current overlays and coordinate system model state.
    bool labels_include_frames = false;          ///< labels include the coordinate system names.

    void Report(const report::Severity severity, const std::string& source, const std::string& message, const std::string& hint) const {
        reporter->Submit(report::Report {severity, source, message, hint});
    }

    // Returns the GPU model, or nullptr if the model cannot be drawn (the caller then draws the default box).
    const render::GpuModel* GpuModelFor(const std::shared_ptr<const assets::ModelData>& model) {
        auto it = gpu_models.find(model.get());
        if (it == gpu_models.end()) {
            // The GPU copy gets its own control block that holds the model once, so the model's use count tells whether
            // anybody besides the GPU cache still needs it (see ShouldEvictGpuModel()).
            auto gltf = std::shared_ptr<const tinygltf::Model>(&model->gltf, [keep = model](const tinygltf::Model* /*gltf*/) {});
            std::vector<int> animatable_nodes;
            animatable_nodes.reserve(model->wheel_nodes.size());
            for (const auto& wheel_node : model->wheel_nodes) {
                animatable_nodes.push_back(wheel_node.node);
            }
            // Shares the ownership of gltf rather than of model, so the GPU copy keeps the model alive through one
            // control block only, however gltf holds it.
            auto compressed_images = std::shared_ptr<const texture::CompressedImages>(gltf, &model->compressed_images);
            auto gpu_model = render::GpuModel::Create(std::move(gltf), nullptr, animatable_nodes, std::move(compressed_images));
            if (gpu_model && gpu_model->HasDrawablePrimitives()) {
                gpu_model->SetFalseColors(FalseColorsOf(*model));
                renderer.QueueTextureUpload(*gpu_model);
            } else {
                gpu_model.reset();  // reported with the model warnings
            }
            it = gpu_models.emplace(model.get(), GpuEntry {model, std::move(gpu_model), 0, false}).first;
        } else if (it->second.gpu_model != nullptr && it->second.last_used_frame < session_start_frame) {
            // First use in this session: its textures were taken out of the upload queue when the session began.
            renderer.QueueTextureUpload(*it->second.gpu_model);
        }
        it->second.last_used_frame = frame_counter;
        return it->second.gpu_model.get();
    }

    void EvictIdleGpuModels() {
        for (auto it = gpu_models.begin(); it != gpu_models.end();) {
            const GpuEntry& entry = it->second;
            it = ShouldEvictGpuModel(frame_counter - entry.last_used_frame, kGpuModelIdleFrames, entry.model.use_count(), entry.gpu_model != nullptr) ? gpu_models.erase(it)
                                                                                                                                                      : std::next(it);
        }
    }

    void RetireAssetLoader() {
        // Destroying a loader waits for running loads, which can take seconds; that must not block the GUI thread.
        retired_asset_loaders.push_back(std::async(std::launch::async, [loader = std::move(asset_loader)]() mutable { loader.reset(); }));
        const auto finished = [](const std::future<void>& future) { return future.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
        retired_asset_loaders.erase(std::remove_if(retired_asset_loaders.begin(), retired_asset_loaders.end(), finished), retired_asset_loaders.end());
    }

    // Loads the coordinate system model on first use; nullptr if it is not available (reported once).
    const render::GpuModel* CoordinateFrameModel() {
        if (coordinate_frame_model != nullptr || coordinate_frame_model_failed) {
            return coordinate_frame_model.get();
        }
        if (asset_directory.empty()) {
            // A missing asset folder was reported when it was searched.
            coordinate_frame_model_failed = true;
            return nullptr;
        }
        const std::filesystem::path path = asset_directory / kCoordinateFrameModel;
        assets::GltfLoadResult result = assets::LoadGltfFile(path);
        if (result.model) {
            coordinate_frame_model = render::GpuModel::Create(std::make_shared<const tinygltf::Model>(std::move(*result.model)), nullptr, {},
                                                              std::make_shared<const texture::CompressedImages>(std::move(result.compressed_images)));
        }
        if (coordinate_frame_model == nullptr || !coordinate_frame_model->HasDrawablePrimitives()) {
            coordinate_frame_model.reset();
            coordinate_frame_model_failed = true;
            const std::string reason = result.model ? "it contains nothing that can be drawn" : result.error;
            Report(report::Severity::kWarning, path.filename().u8string(), "The coordinate systems cannot be shown: " + reason,
                   "Check that Vecosim's assets are installed (and fetched with Git LFS in a source checkout).");
            return nullptr;
        }
        coordinate_frame_model->SetUnlit(true);
        renderer.QueueTextureUpload(*coordinate_frame_model);
        return coordinate_frame_model.get();
    }

    // Composes the scene of the frame unless the last composition is still valid.
    const SceneComposition& UpdateScene(const osi3::GroundTruth& ground_truth) {
        if (!scene_valid || frame != scene_frame || base_directory != scene_base_directory || visibility != scene_visibility) {
            auto& loader = *asset_loader;
            scene = ComposeScene(
                ground_truth, osi::HostVehicleId(*frame), base_directory, [&loader](const assets::ModelRequest& request) { return loader.TryGet(request); }, visibility);
            scene_frame = frame;
            scene_base_directory = base_directory;
            scene_visibility = visibility;
            // While models load, the scene changes without a new frame.
            scene_valid = scene.pending_models == 0;
        }
        return scene;
    }

    // Composes the detected objects of the frame if the frame or their options changed, reporting problems once per
    // frame (the Reporter counts repeats). Returns true if they were composed again.
    bool UpdateDetectedObjects() {
        const bool frame_changed = frame_set_serial != detected_object_serial;
        if (!frame_changed && detected_object_options == composed_detected_object_options) {
            return false;
        }
        detected_objects = ComposeAllDetectedObjects();
        detected_object_serial = frame_set_serial;
        composed_detected_object_options = detected_object_options;
        if (frame_changed) {
            for (const auto& problem : detected_objects.problems) {
                reporter->Submit(problem);
            }
        }
        return true;
    }

    // The host vehicle of the ground-truth source, which carries the sensors of every stream.
    const osi3::MovingObject* GroundTruthHost() const { return frame ? osi::FindHostVehicle(*frame) : nullptr; }

    // The detected objects of every stream of the frame set, on the ground-truth source's host vehicle.
    DetectedObjects ComposeAllDetectedObjects() const {
        DetectedObjects all;
        if (!frame) {
            return all;
        }
        const osi3::MovingObject* host = GroundTruthHost();
        for (const auto& sensor_frame : sensor_frames) {
            DetectedObjects detected = ComposeDetectedObjects(*sensor_frame.data, detected_object_options, host, sensor_frame.stream);
            if (all.boxes.empty() && all.outlines.segments.empty()) {
                all.outlines.color = detected.outlines.color;
                all.outlines.half_width = detected.outlines.half_width;
            }
            std::move(detected.boxes.begin(), detected.boxes.end(), std::back_inserter(all.boxes));
            std::move(detected.outlines.segments.begin(), detected.outlines.segments.end(), std::back_inserter(all.outlines.segments));
            std::move(detected.problems.begin(), detected.problems.end(), std::back_inserter(all.problems));
        }
        return all;
    }

    // The overlays of the ground truth, with the coordinate systems of the sensors of the other streams.
    SceneOverlays ComposeAllOverlays() const {
        if (!frame) {
            return {};
        }
        SceneOverlays composed = ComposeOverlays(*frame, visibility);
        if (visibility.coordinate_systems) {
            const osi3::MovingObject* host = GroundTruthHost();
            for (const auto& sensor_frame : sensor_frames) {
                if (!sensor_frame.ground_truth_source) {
                    AddSensorCoordinateFrames(*sensor_frame.data, host, sensor_frame.stream, composed);
                }
            }
        }
        return composed;
    }

    // Composes the overlays of the frame if the frame or the visibility changed, and the detected objects if the frame
    // or their options changed; the lines are shared with the renderer again whenever either changed.
    void UpdateOverlays() {
        const bool detected_objects_changed = UpdateDetectedObjects();
        const bool overlays_changed = frame_set_serial != overlay_serial || visibility != overlay_visibility;
        if (overlays_changed) {
            overlays = ComposeAllOverlays();
            overlay_serial = frame_set_serial;
            overlay_visibility = visibility;
            labels_valid = false;
        }
        if (overlays_changed || detected_objects_changed || overlay_lines == nullptr) {
            std::vector<render::LineSet> lines = overlays.lines;
            if (!detected_objects.outlines.segments.empty()) {
                lines.push_back(detected_objects.outlines);
            }
            overlay_lines = std::make_shared<const std::vector<render::LineSet>>(std::move(lines));
        }
        if (!visibility.lane_boundaries || !frame) {
            return;
        }
        if (frame != lane_mesh_frame || lane_mesh == nullptr) {
            const osi3::GroundTruth* ground_truth = osi::GroundTruthOf(*frame);
            lane_mesh =
                std::make_shared<const std::vector<render::FlatVertex>>(ground_truth != nullptr ? LaneBoundaryTriangles(*ground_truth) : std::vector<render::FlatVertex> {});
            lane_mesh_frame = frame;
        }
    }

    // Copies the labels of the overlays, unless they are already current; without the coordinate system model, its
    // names would label nothing and are left out.
    void UpdateLabels(const bool include_frames) {
        if (labels_valid && labels_include_frames == include_frames) {
            return;
        }
        labels = overlays.labels;
        if (!include_frames) {
            const auto is_frame_name = [this](const SceneLabel& label) {
                return std::any_of(overlays.coordinate_frames.begin(), overlays.coordinate_frames.end(),
                                   [&label](const CoordinateFrame& frame) { return frame.name == label.text; });
            };
            labels.erase(std::remove_if(labels.begin(), labels.end(), is_frame_name), labels.end());
        }
        labels_valid = true;
        labels_include_frames = include_frames;
    }

    void ClearLabels() {
        labels.clear();
        labels_valid = false;
    }

    // Adds the overlays to the frame input and keeps their labels.
    void AddOverlays(render::FrameInput& input) {
        UpdateOverlays();
        if (visibility.lane_boundaries) {
            input.flat_triangles = lane_mesh;
        }
        input.lines = overlay_lines;
        const render::GpuModel* model = overlays.coordinate_frames.empty() ? nullptr : CoordinateFrameModel();
        UpdateLabels(model != nullptr);
        if (model == nullptr) {
            return;
        }
        for (const auto& coordinate_frame : overlays.coordinate_frames) {
            input.top_items.push_back(render::DrawItem {model, CoordinateFrameMatrix(coordinate_frame), {}});
        }
    }

    // Adds the boxes of the shown detected objects to the frame input; UpdateOverlays() composed them.
    void AddDetectedObjects(render::FrameInput& input) const {
        for (const auto& box : detected_objects.boxes) {
            render::DrawItem item {nullptr, box.box_matrix, box.color};
            item.unlit = true;
            input.items.push_back(std::move(item));
        }
    }

    // Adds the wet lanes and the road spray of the frame to the frame input, or forgets the spray while the effects are
    // off, so that it does not reappear from an old history when they are switched on again.
    void AddRoadEffects(render::FrameInput& input, const osi3::GroundTruth& ground_truth, const weather::WeatherConditions& conditions, const bool enabled) {
        if (!enabled) {
            road_spray.Clear();
            return;
        }
        const std::map<std::uint64_t, double> water_films = LaneWaterFilms(ground_truth);
        if (frame != road_wetness_frame || road_wetness == nullptr) {
            road_wetness = std::make_shared<const std::vector<render::FlatVertex>>(LaneWetnessTriangles(ground_truth));
            road_wetness_frame = frame;
        }
        input.road_wetness = road_wetness;
        const double time = WeatherAnimationSeconds(frame_time);
        road_spray.Update(time, SprayVehiclesOf(ground_truth, water_films));
        // The air slows the spray down towards the wind of the trace; without wind, towards still air.
        weather::WeatherRenderSettings calm;
        calm.default_slant_m_per_s = 0.0F;
        input.spray = road_spray.Particles(time, input.camera_position, weather::WindDrift(conditions, calm));
    }

    // Reads the point clouds of the frame if it changed, reporting problems once per frame (the Reporter counts repeats).
    void UpdatePointClouds() {
        if (frame_set_serial == point_cloud_serial) {
            return;
        }
        point_cloud_serial = frame_set_serial;
        point_clouds.clear();
        if (!frame) {
            return;
        }
        const osi3::MovingObject* host = GroundTruthHost();
        for (const auto& sensor_frame : sensor_frames) {
            PointCloudExtraction extraction = ExtractPointClouds(*sensor_frame.data, host, sensor_frame.stream);
            std::move(extraction.clouds.begin(), extraction.clouds.end(), std::back_inserter(point_clouds));
            for (const auto& problem : extraction.problems) {
                reporter->Submit(problem);
            }
        }
    }

    // Adds the shown point clouds to the frame input; hidden ones keep no place, the others stay in their order.
    void AddPointClouds(render::FrameInput& input) {
        UpdatePointClouds();
        input.point_clouds_on_top = show_occluded_detections;
        input.point_clouds.reserve(point_clouds.size());
        for (const auto& cloud : point_clouds) {
            const auto style = point_cloud_styles.find(cloud.id);
            const PointCloudStyle& cloud_style = style != point_cloud_styles.end() ? style->second : DefaultStyle(cloud.id.kind);
            if (cloud_style.visible && cloud.positions != nullptr && !cloud.positions->empty()) {
                input.point_clouds.push_back(ToPointCloudDrawItem(cloud, cloud_style));
            }
        }
    }

    // Reports the notice about the tiles of missing OpenMATERIAL 3D materials when it is due.
    void ReportMissingOpenMaterials(const SceneComposition& composition) {
        const auto incomplete = [](const SceneItem& item) { return item.model && item.model->geometry == assets::ObjectGeometry::kAsset && item.model->open_materials.incomplete; };
        if (!MissingOpenMaterialNoticeDue(lighting.scene_coloring, warning_options.missing_open_material, missing_open_material_reported,
                                          std::any_of(composition.items.begin(), composition.items.end(), incomplete))) {
            return;
        }
        reporter->Submit(MissingOpenMaterialNotice());
        missing_open_material_reported = true;
    }

    // Model warnings are reported once all textures are uploaded, so texture failures are included; once per session
    // for the models the session draws.
    void ReportModelWarnings() {
        if (renderer.TextureUploadsPending()) {
            return;
        }
        for (auto& [key, entry] : gpu_models) {
            if (entry.warnings_reported || entry.last_used_frame < session_start_frame) {
                continue;
            }
            const std::string source = entry.model->geometry_file.filename().u8string();
            entry.warnings_reported = true;
            if (!entry.gpu_model) {
                Report(report::Severity::kWarning, source, "The model contains nothing that can be drawn; the object is shown as a box.", "Check the model in a glTF viewer.");
                continue;
            }
            for (const auto& warning : entry.gpu_model->Warnings()) {
                Report(report::Severity::kWarning, source, warning, "The model is shown without the affected parts.");
            }
            if (const auto& textures = entry.gpu_model->Textures()) {
                for (const auto& warning : textures->Warnings()) {
                    Report(report::Severity::kWarning, source, warning, "The model is shown without the affected texture.");
                }
            }
        }
    }
};

SceneViewRenderer::SceneViewRenderer(std::shared_ptr<report::Reporter> reporter) : state_(std::make_unique<State>()) {
    state_->reporter = std::move(reporter);
    state_->asset_loader = std::make_unique<assets::AssetLoader>(state_->reporter);
}

SceneViewRenderer::~SceneViewRenderer() = default;

bool SceneViewRenderer::Initialize(const GlFunctionLoader loader) {
    if (gladLoadGLLoader(loader) == 0) {
        state_->Report(report::Severity::kError, kReportSource, "The OpenGL functions cannot be loaded.", "Update the graphics driver; Vecosim requires OpenGL 4.5.");
        return false;
    }
    std::string error;
    if (!state_->renderer.Initialize(&error)) {
        state_->Report(report::Severity::kError, kReportSource, "The 3D view cannot be initialized: " + error, "Update the graphics driver; Vecosim requires OpenGL 4.5.");
        return false;
    }
    state_->initialized = true;
    return true;
}

void SceneViewRenderer::Release() {
    state_->gpu_models.clear();
    state_->coordinate_frame_model.reset();
    state_->lane_mesh.reset();
    state_->renderer.Release();
    state_->initialized = false;
}

void SceneViewRenderer::SetFrame(std::shared_ptr<const osi3::SensorData> frame, const std::filesystem::path& base_directory, const std::int64_t time_nanoseconds) {
    SetFrameSet(data::SingleStreamFrameSet(data::Frame {0, time_nanoseconds, std::move(frame)}), base_directory);
}

void SceneViewRenderer::SetFrameSet(const data::FrameSet& frame_set, const std::filesystem::path& base_directory) {
    state_->base_directory = base_directory;
    // A hidden ground-truth source hides its 3D scene; its host vehicle still carries the other streams' sensors.
    state_->ground_truth_visible = frame_set.ground_truth_visible;
    state_->UpdateVisibility();
    const bool has_ground_truth = frame_set.ground_truth && frame_set.ground_truth->data;
    std::shared_ptr<const osi3::SensorData> frame = has_ground_truth ? frame_set.ground_truth->data : nullptr;
    std::vector<State::SensorFrame> sensor_frames;
    if (has_ground_truth) {
        state_->frame_time = frame_set.ground_truth->time;
        for (const auto& stream : frame_set.streams) {
            if (stream.frame.data) {
                sensor_frames.push_back(State::SensorFrame {stream.stream.producer, stream.frame.data, stream.stream.id == frame_set.ground_truth_stream});
            }
        }
    }
    // The same messages again (e.g. announced once more): the point clouds, detected objects and overlays stay.
    if (frame == state_->frame && sensor_frames == state_->sensor_frames) {
        return;
    }
    state_->frame = std::move(frame);
    state_->sensor_frames = std::move(sensor_frames);
    ++state_->frame_set_serial;
}

void SceneViewRenderer::Clear() {
    state_->frame.reset();
    state_->sensor_frames.clear();
    ++state_->frame_set_serial;
    // The point clouds and detected objects of the messages are not kept alive without them.
    state_->point_clouds.clear();
    state_->detected_objects = DetectedObjects {};
    state_->detected_object_serial = state_->frame_set_serial;
}

void SceneViewRenderer::SetAssetDirectory(const std::filesystem::path& directory) {
    state_->asset_directory = directory;
    state_->asset_directory_changed = true;
    // The coordinate system model is read again from the new folder in the next Render(), where the context is current.
    state_->coordinate_frame_model_failed = false;
}

void SceneViewRenderer::SetVisibility(const SceneVisibility& visibility) {
    state_->chosen_visibility = visibility;
    state_->UpdateVisibility();
}

void SceneViewRenderer::SetWarningOptions(const WarningOptions& options) { state_->warning_options = options; }

void SceneViewRenderer::SetPointCloudStyles(std::map<PointCloudId, PointCloudStyle> styles) { state_->point_cloud_styles = std::move(styles); }

void SceneViewRenderer::SetDetectedObjectOptions(const DetectedObjectOptions& options) { state_->detected_object_options = options; }

void SceneViewRenderer::SetShowOccludedDetections(const bool on_top) { state_->show_occluded_detections = on_top; }

const std::vector<SceneLabel>& SceneViewRenderer::Labels() const { return state_->labels; }

void SceneViewRenderer::SetLighting(const LightingOptions& options) { state_->lighting = options; }

void SceneViewRenderer::SetRenderOptions(const RenderOptions& options) { state_->render_options = options; }

int SceneViewRenderer::MaxSamples() const {
    const auto& limits = state_->renderer.Limits();
    return std::max(1, std::min(limits.max_color_texture_samples, limits.max_depth_texture_samples));
}

void SceneViewRenderer::ResetAssets() {
    state_->asset_loader->BeginSession();
    state_->new_session = true;
    state_->scene_valid = false;  // the models of the scene are checked again
    state_->missing_open_material_reported = false;
}

void SceneViewRenderer::ReloadAssets() {
    // GPU models are deleted in the next Render(), where the context is current.
    state_->RetireAssetLoader();
    state_->asset_loader = std::make_unique<assets::AssetLoader>(state_->reporter);
    state_->gpu_models_outdated = true;
    state_->scene_valid = false;  // the scene refers to models of the old loader
    state_->missing_open_material_reported = false;
}

SceneViewRenderer::FrameStatus SceneViewRenderer::Render(const glm::mat4& view_matrix, const glm::mat4& projection_matrix, const glm::vec3& camera_position,
                                                         const glm::vec3& camera_target, const int width, const int height, const unsigned int target_framebuffer,
                                                         const float device_pixel_ratio) {
    FrameStatus status;
    if (!state_->initialized) {
        return status;
    }
    if (state_->gpu_models_outdated) {
        state_->gpu_models.clear();
        state_->gpu_models_outdated = false;
    }
    if (state_->new_session) {
        for (auto& [model, entry] : state_->gpu_models) {
            entry.warnings_reported = false;
        }
        state_->session_start_frame = state_->frame_counter;
        state_->new_session = false;
        // The textures of the ended session's models must not hold up the new session's models; the models the new
        // session draws are queued again when first drawn (GpuModelFor()), the coordinate system model right here.
        state_->renderer.ForgetTextureUploads();
        if (state_->coordinate_frame_model != nullptr) {
            state_->renderer.QueueTextureUpload(*state_->coordinate_frame_model);
        }
    }

    render::FrameInput input;
    input.view_matrix = view_matrix;
    input.projection_matrix = projection_matrix;
    input.camera_position = camera_position;
    input.camera_target = camera_target;
    input.viewport_width = width;
    input.viewport_height = height;
    input.device_pixel_ratio = device_pixel_ratio;
    // Without runtime assets there is no sky; that was reported when the asset folder was searched.
    if (state_->asset_directory_changed) {
        if (!state_->asset_directory.empty()) {
            state_->renderer.SetSkyDirectory(state_->asset_directory / "sky");
        }
        state_->coordinate_frame_model.reset();
        state_->asset_directory_changed = false;
    }
    const osi3::GroundTruth* ground_truth = state_->frame ? osi::GroundTruthOf(*state_->frame) : nullptr;
    // Clear, windless weather without ground truth; then nothing is drawn but the background anyway.
    const weather::WeatherConditions conditions = ground_truth != nullptr ? WeatherConditionsOf(*ground_truth) : weather::WeatherConditions {};
    const bool environmental_effects = state_->visibility.environmental_effects;
    input.light = ToLightSettings(state_->lighting, state_->render_options, !state_->asset_directory.empty(), conditions.cloud_cover, environmental_effects);
    input.background = BackgroundColor(state_->render_options);
    input.weather = ToWeatherParameters(conditions, environmental_effects, state_->lighting.scene_coloring, ground_truth != nullptr);
    input.weather_animation_seconds = WeatherAnimationSeconds(state_->frame_time);
    input.false_color = ToFalseColorMode(state_->lighting.scene_coloring);
    if (state_->renderer.Settings().requested_samples != state_->render_options.anti_aliasing_samples) {
        render::RenderSettings settings = state_->renderer.Settings();
        settings.requested_samples = state_->render_options.anti_aliasing_samples;
        state_->renderer.SetSettings(settings);
    }

    std::size_t pending_models = 0;
    if (ground_truth != nullptr) {
        const SceneComposition& scene = state_->UpdateScene(*ground_truth);
        pending_models = scene.pending_models;
        input.items.reserve(scene.items.size());
        for (const auto& item : scene.items) {
            const render::GpuModel* gpu_model = item.model ? state_->GpuModelFor(item.model) : nullptr;
            if (gpu_model != nullptr) {
                render::DrawItem draw_item {gpu_model, item.model_matrix, {}, item.pose};
                draw_item.road_surface = item.environment;
                input.items.push_back(std::move(draw_item));
            } else if (!item.model) {
                input.items.push_back(render::DrawItem {nullptr, item.model_matrix, render::DisplayToLinear(item.box_color)});
            } else if (item.box_matrix) {
                input.items.push_back(render::DrawItem {nullptr, *item.box_matrix, render::DisplayToLinear(item.box_color)});
            }
        }
        state_->AddOverlays(input);
        state_->AddDetectedObjects(input);
        state_->AddRoadEffects(input, *ground_truth, conditions, render::WeatherEffectsEnabled(environmental_effects, IsFalseColor(state_->lighting.scene_coloring), true));
        state_->AddPointClouds(input);
        state_->ReportMissingOpenMaterials(scene);
    } else {
        state_->ClearLabels();
    }
    ++state_->frame_counter;
    state_->EvictIdleGpuModels();

    std::string error;
    const render::RenderResult result = state_->renderer.Render(input, static_cast<GLuint>(target_framebuffer), &error);
    if (result == render::RenderResult::kFailed) {
        state_->Report(report::Severity::kError, kReportSource, "The 3D scene cannot be drawn: " + error, "Update the graphics driver or reduce the window size.");
    }
    for (const auto& warning : state_->renderer.TakeWarnings()) {
        state_->Report(report::Severity::kWarning, kReportSource, warning, "The scene is shown with reduced lighting.");
    }
    state_->ReportModelWarnings();
    // The summaries of invalid OpenMATERIAL 3D files cover everything loaded so far; they are taken once the loading has
    // settled, and until then frames keep coming (waiting_for_loads), so that they are not missed.
    const bool assets_settled = state_->asset_loader->IsIdle();
    for (const auto& summary : state_->asset_loader->TakeOpenMaterialReports(ToReportFilter(state_->warning_options))) {
        state_->reporter->Submit(summary);
    }

    const bool uploads_pending = state_->renderer.TextureUploadsPending();
    // The sky is read in the background; frames are drawn until it is shown (or has failed and was reported).
    const bool sky_pending = state_->renderer.SkyLoadPending();
    if (result != render::RenderResult::kRendered) {
        state_->ClearLabels();
    }
    status.rendered = result == render::RenderResult::kRendered;
    status.has_content = !input.items.empty();
    status.complete = status.rendered && pending_models == 0 && !uploads_pending && !sky_pending && assets_settled;
    status.needs_redraw = uploads_pending;
    status.waiting_for_loads = pending_models > 0 || sky_pending || !assets_settled;
    return status;
}

}  // namespace vecosim::visualization
