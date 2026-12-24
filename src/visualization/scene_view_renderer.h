// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_SCENE_VIEW_RENDERER_H_
#define VECOSIM_VISUALIZATION_SCENE_VIEW_RENDERER_H_

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <vector>

#include "osi_sensordata.pb.h"
#include <glm/glm.hpp>

#include "data/data_model.h"
#include "report/reporter.h"
#include "visualization/detected_object_style.h"
#include "visualization/lighting_options.h"
#include "visualization/point_cloud_style.h"
#include "visualization/render_options.h"
#include "visualization/scene_overlays.h"
#include "visualization/scene_visibility.h"
#include "visualization/warning_options.h"

namespace vecosim::visualization {

/**
 * @brief Renders the 3D scene of the current ground truth: loads its assets, uploads them to the GPU and draws them.
 *
 * Qt-free bridge between the 3D view widget and the render library; its header deliberately does not expose OpenGL,
 * so it can be included next to Qt's OpenGL headers. All methods except the constructor, destructor, SetFrame(), SetFrameSet(),
 * Clear(), ResetAssets(), ReloadAssets(), SetLighting(), SetRenderOptions(), SetVisibility(), SetWarningOptions(),
 * SetPointCloudStyles(), SetShowOccludedDetections(), SetDetectedObjectOptions(), Labels() and MaxSamples() must be
 * called with the OpenGL context current.
 *
 * The scene colorings other than the default and the ambient one are drawn as false colors. While an OpenMATERIAL 3D coloring is selected and a drawn
 * asset has missing or corrupted OpenMATERIAL 3D materials, MissingOpenMaterialNotice() is reported once per session (a
 * session ends with ResetAssets() or ReloadAssets()). Invalid OpenMATERIAL 3D files are reported as summaries per kind of file (each file once) whenever
 * the asset loading has settled (see assets::AssetLoader::TakeOpenMaterialReports()). Both follow the
 * WarningOptions.
 *
 * The environmental conditions of the ground truth are shown as rain and atmospheric haze, and their cloud cover selects
 * the sky, while SceneVisibility::environmental_effects is set.
 *
 * Besides the objects it draws the overlays of the frame (see ComposeOverlays()): lane boundaries,
 * lanes, bounding boxes, information lines and coordinate systems. The coordinate system model is read from the
 * runtime assets (`coordinate_frame/coordinate_frame.glb`); if it is missing, that is reported once and the coordinate
 * systems are left out. Text labels are not drawn here: Labels() lists them for the widget to draw on top.
 *
 * The lidar and radar detections and reflections of the frame are drawn as point clouds (see
 * ExtractPointClouds()), each with the style of its sensor (SetPointCloudStyles()). They are read once per frame;
 * problems reading them (reflections that cannot be placed) are reported then.
 *
 * The detected objects of the frame are drawn as translucent boxes with black outlines (see
 * ComposeDetectedObjects()), each kind with its style (SetDetectedObjectOptions()); they are drawn unlit and keep their
 * colors in the false color modes. Problems reading them are reported once per frame. Like the point clouds, they are
 * only drawn for frames with a ground truth, which gives the host vehicle they are placed on. A frame set (SetFrameSet())
 * draws the point clouds and detected objects of all its streams on the host vehicle of the ground-truth source.
 */
class SceneViewRenderer {
   public:
    /// Function that returns the address of an OpenGL function, e.g. from the windowing toolkit.
    using GlFunctionLoader = void* (*)(const char* name);

    /**
     * @brief Result of one rendered frame.
     */
    struct FrameStatus {
        bool rendered = false;           ///< True if the scene was drawn.
        bool has_content = false;        ///< True if at least one object or the environment was drawn.
        bool complete = false;           ///< True if all models, textures and the requested sky are loaded (or failed) and the asset loading has settled, i.e. the frame is final.
        bool needs_redraw = false;       ///< True if the next frame is needed right away, e.g. to continue uploading textures.
        bool waiting_for_loads = false;  ///< True if models or the sky are read in the background; draw again soon to show them.
    };

    /**
     * @brief Creates the renderer; OpenGL resources are created in Initialize().
     * @param reporter Receives all problems.
     */
    explicit SceneViewRenderer(std::shared_ptr<report::Reporter> reporter);
    ~SceneViewRenderer();
    SceneViewRenderer(const SceneViewRenderer&) = delete;
    SceneViewRenderer(SceneViewRenderer&&) = delete;
    SceneViewRenderer& operator=(const SceneViewRenderer&) = delete;
    SceneViewRenderer& operator=(SceneViewRenderer&&) = delete;

    /**
     * @brief Loads the OpenGL functions and creates the OpenGL resources. Failures are reported.
     * @param loader Returns OpenGL function addresses of the current context.
     * @return True on success.
     */
    bool Initialize(GlFunctionLoader loader);

    /// @brief Deletes all OpenGL resources, e.g. before the context is destroyed.
    void Release();

    /**
     * @brief Shows the ground truth of a frame.
     * @param frame The normalized frame; its ground truth is drawn. Kept alive until the next frame.
     * @param base_directory Folder relative model references are resolved against, i.e. the trace folder.
     * @param time_nanoseconds Time of the frame relative to the first frame of the trace; animates the rain.
     */
    void SetFrame(std::shared_ptr<const osi3::SensorData> frame, const std::filesystem::path& base_directory, std::int64_t time_nanoseconds);

    /**
     * @brief Shows a frame set: the ground truth of the ground-truth source, and the point clouds and detected
     * objects of every stream in it, all placed on the host vehicle of the ground-truth source. If the
     * ground-truth source's stream is hidden (data::FrameSet::ground_truth_visible), nothing of its ground truth is drawn
     * (DrawnVisibility()), but its host vehicle still places the other streams' sensor output.
     * @param frame_set The frame set; its messages are kept alive until the next one. Without a ground-truth frame,
     * nothing but the background is drawn.
     * @param base_directory Folder relative model references are resolved against.
     */
    void SetFrameSet(const data::FrameSet& frame_set, const std::filesystem::path& base_directory);

    /// @brief Removes the frame; nothing but the background is drawn.
    void Clear();

    /**
     * @brief Starts a new session, e.g. when another trace is opened or a live run starts.
     *
     * Loaded models and their GPU copies are kept for the new session as long as their files are unchanged on disk
     * (see assets::AssetLoader::BeginSession()); changed ones are loaded again, and problems are reported again.
     */
    void ResetAssets();

    /**
     * @brief Forgets all loaded models and their GPU copies, so every model is loaded again from disk on demand; also
     * starts a new session. For changes the file checks of ResetAssets() cannot see.
     */
    void ReloadAssets();

    /**
     * @brief Sets the folder of Vecosim's runtime assets, which contains the sky lighting data (`sky/`).
     * @param directory The folder; empty if none was found (sky lighting is then unavailable).
     */
    void SetAssetDirectory(const std::filesystem::path& directory);

    /**
     * @brief Sets the light of the scene.
     * @param options The light settings.
     */
    void SetLighting(const LightingOptions& options);

    /**
     * @brief Sets the visualization settings: light color and intensity, background, sky, anti-aliasing and shadows.
     * @param options The settings.
     */
    void SetRenderOptions(const RenderOptions& options);

    /**
     * @brief Sets which ground truth elements are shown.
     * @param visibility The elements to show.
     */
    void SetVisibility(const SceneVisibility& visibility);

    /**
     * @brief Sets which asset warnings are reported (settings window, "Warnings" page).
     * @param options The warnings to report.
     */
    void SetWarningOptions(const WarningOptions& options);

    /**
     * @brief Sets how the point cloud of each sensor is drawn.
     * @param styles The styles by point cloud; clouds without style are drawn with DefaultStyle().
     */
    void SetPointCloudStyles(std::map<PointCloudId, PointCloudStyle> styles);

    /**
     * @brief Sets which kinds of detected objects are shown, and in which colors.
     * @param options The styles of the detected moving and stationary objects.
     */
    void SetDetectedObjectOptions(const DetectedObjectOptions& options);

    /**
     * @brief Draws the point clouds on top of everything instead of hiding the occluded points ("Show occluded
     * detections").
     * @param on_top True to draw them on top.
     */
    void SetShowOccludedDetections(bool on_top);

    /**
     * @brief The text labels of the last rendered frame (short information, coordinate system names), in the OSI world
     * frame; draw them on top of the rendered image.
     * @return The labels; empty if nothing was rendered.
     */
    [[nodiscard]] const std::vector<SceneLabel>& Labels() const;

    /// @return Most anti-aliasing samples per pixel the GPU supports; 1 before Initialize().
    [[nodiscard]] int MaxSamples() const;

    /**
     * @brief Draws the scene.
     * @param view_matrix World to camera.
     * @param projection_matrix Camera to clip space.
     * @param camera_position Eye position of the camera.
     * @param camera_target Point the camera looks at.
     * @param width Width of the target in device pixels.
     * @param height Height of the target in device pixels.
     * @param target_framebuffer OpenGL framebuffer to draw into (not 0 for a Qt widget).
     * @param device_pixel_ratio Device pixels per logical pixel; the point sizes are set in logical pixels.
     * @return Status of the frame.
     */
    FrameStatus Render(const glm::mat4& view_matrix, const glm::mat4& projection_matrix, const glm::vec3& camera_position, const glm::vec3& camera_target, int width, int height,
                       unsigned int target_framebuffer, float device_pixel_ratio = 1.0F);

   private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_SCENE_VIEW_RENDERER_H_
