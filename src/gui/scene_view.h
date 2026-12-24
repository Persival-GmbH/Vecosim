// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SCENE_VIEW_H_
#define VECOSIM_GUI_SCENE_VIEW_H_

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include <QElapsedTimer>
#include <QOpenGLWidget>
#include <QPoint>
#include <QTimer>

#include "osi_sensordata.pb.h"

#include "data/data_model.h"
#include "report/reporter.h"
#include "scene/camera_manager.h"
#include "scene/loading_indicator.h"
#include "visualization/scene_view_renderer.h"

namespace vecosim::gui {

/**
 * @brief The 3D view of the Visualization tab (OpenGL 4.5 Core).
 *
 * Shows the ground truth with its 3D models and overlays, seen through a
 * camera with three modes (see scene::CameraManager): the left mouse button turns, the wheel zooms; in
 * Pan & Rotate, Ctrl + left or the middle mouse button pans and Alt + left zooms; in First Person, W, A, S, D, E and Q
 * move while held. Text labels (short information, coordinate system names) are painted with QPainter on top of the
 * rendered image, in the system UI font.
 *
 * While something loads for more than a moment, a small panel at the bottom says what: "Loading trace file..." while
 * the trace file is read (SetTraceFileLoading()), then "Drawing the scene..." while models, textures or the sky load.
 *
 * Nothing is redrawn while idle: the view redraws on new content, camera input and while something loads, and timers
 * run only while a movement key is held or the trace file is read.
 */
class SceneView : public QOpenGLWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the view.
     * @param reporter Receives all problems.
     * @param parent Optional Qt parent.
     */
    explicit SceneView(std::shared_ptr<report::Reporter> reporter, QWidget* parent = nullptr);
    ~SceneView() override;
    SceneView(const SceneView&) = delete;
    SceneView(SceneView&&) = delete;
    SceneView& operator=(const SceneView&) = delete;
    SceneView& operator=(SceneView&&) = delete;

    /**
     * @brief Shows the ground truth of a frame.
     * @param frame The frame with its normalized message and its time, which animates the environmental effects.
     * @param base_directory Folder relative model references are resolved against, i.e. the trace folder.
     * @param new_scene True for the first frame of a trace or connection: the camera forgets the objects of the
     * previous scene, Track Object follows the host vehicle again and the view returns to its default position.
     */
    void ShowFrame(const data::Frame& frame, const std::filesystem::path& base_directory, bool new_scene);

    /**
     * @brief Shows a frame set: the ground truth of its ground-truth source and the sensor output of all its
     * streams, placed on the ground-truth source's host vehicle.
     * @param frame_set The frame set; its ground-truth frame's time animates the environmental effects.
     * @param base_directory Folder relative model references are resolved against.
     * @param new_scene As for ShowFrame().
     */
    void ShowFrameSet(const data::FrameSet& frame_set, const std::filesystem::path& base_directory, bool new_scene);

    /// @brief Removes the scene.
    void Clear();

    /**
     * @brief Starts a new session, e.g. when another trace is opened: models whose files are unchanged on disk are
     * kept, changed ones are loaded again (see visualization::SceneViewRenderer::ResetAssets()).
     */
    void ResetAssets();

    /// @brief Forgets all loaded models and loads them again from disk, then redraws ("Reload 3D Models").
    void ReloadAssets();

    /**
     * @brief Sets the folder of Vecosim's runtime assets (sky lighting data).
     * @param directory The folder; empty if none was found.
     */
    void SetAssetDirectory(const std::filesystem::path& directory);

    /**
     * @brief Sets the light of the scene and redraws.
     * @param options The light settings.
     */
    void SetLighting(const visualization::LightingOptions& options);

    /**
     * @brief Sets the visualization settings (light color and intensity, background, sky, anti-aliasing, shadows) and
     * redraws.
     * @param options The settings.
     */
    void SetRenderOptions(const visualization::RenderOptions& options);

    /**
     * @brief Sets which asset warnings are reported (settings window, "Warnings" page).
     * @param options The warnings to report.
     */
    void SetWarningOptions(const visualization::WarningOptions& options);

    /**
     * @brief Sets how the point cloud of each sensor is drawn and redraws.
     * @param styles The styles by point cloud.
     */
    void SetPointCloudStyles(std::map<visualization::PointCloudId, visualization::PointCloudStyle> styles);

    /**
     * @brief Sets which kinds of detected objects are shown, and in which colors, and redraws.
     * @param options The styles of the detected moving and stationary objects.
     */
    void SetDetectedObjectOptions(const visualization::DetectedObjectOptions& options);

    /**
     * @brief Draws the detections and reflections on top of everything, or hides occluded ones, and redraws.
     * @param on_top True to draw them on top ("Show occluded detections").
     */
    void SetShowOccludedDetections(bool on_top);

    /**
     * @brief Sets which ground truth elements are shown and redraws.
     * @param visibility The elements to show.
     */
    void SetVisibility(const visualization::SceneVisibility& visibility);

    /**
     * @brief Switches the camera mode, keeping the view.
     * @param mode The new mode.
     */
    void SetCameraMode(scene::CameraMode mode);

    /**
     * @brief Sets the camera movement speed ("Moving speed").
     * @param speed The speed, scene::kMinimumCameraSpeed to scene::kMaximumCameraSpeed.
     */
    void SetCameraSpeed(float speed);

    /**
     * @brief Chooses the moving object Track Object follows.
     * @param id OSI id of the moving object.
     */
    void SetTrackedObject(std::uint64_t id);

    /// @brief Returns the view to its default position, behind the host vehicle.
    void ResetCamera();

    /**
     * @brief Sets whether the trace file is being read (opened, or a frame loaded). Meanwhile the view keeps redrawing,
     * so that the loading indicator appears and turns even before there is a scene.
     * @param loading True while the trace file is read.
     */
    void SetTraceFileLoading(bool loading);

    /// @return True while the trace file is read, as set by SetTraceFileLoading().
    [[nodiscard]] bool IsTraceFileLoading() const;

    /// @return The camera of the view.
    [[nodiscard]] const scene::Camera& GetCamera() const;

    /// @return The moving objects seen since the scene was opened, for the "Track object" choice.
    [[nodiscard]] const std::vector<scene::TrackingTarget>& TrackingTargets() const;

    /// @return OSI id of the object Track Object follows, if any.
    [[nodiscard]] std::optional<std::uint64_t> TrackedObject() const;

    /// @return Most anti-aliasing samples per pixel the GPU supports; 1 before the view is first shown.
    [[nodiscard]] int MaxSamples() const;

    /// @return True if the OpenGL initialization failed (reported), so that nothing will ever be drawn.
    [[nodiscard]] bool HasFailed() const { return gl_failed_; }

    /**
     * @return Number of the scene content set last; increased by every ShowFrame() and Clear(), so that
     * FrameCompleted() can be matched to the frame it belongs to.
     */
    [[nodiscard]] quint64 ContentSerial() const;

    /// @return True while the view shows that something is still loading (the trace file or the scene).
    [[nodiscard]] bool IsLoadingIndicatorShown() const;

    /// @return What the loading indicator was last updated with; its text while it is shown.
    [[nodiscard]] scene::LoadPhase LoadingIndicatorPhase() const;

   signals:
    /**
     * @brief Emitted after each rendered frame.
     * @param complete True if the scene has content, all its models and textures are loaded and the trace file is not
     * being read, i.e. the frame shows no loading indicator.
     */
    void FrameRendered(bool complete);

    /**
     * @brief Emitted once per scene content when it was drawn completely: all its models, textures and the sky are
     * loaded or have failed (and were reported). Also emitted for a scene without content.
     * @param serial ContentSerial() of the drawn content.
     */
    void FrameCompleted(quint64 serial);

    /// Emitted if the 3D view cannot be initialized; the reason was reported.
    void InitializationFailed();

    /// Emitted when TrackingTargets() or TrackedObject() changed.
    void TrackingTargetsChanged();

   protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

   private:
    void ReleaseGl();
    void UpdateMovementTimer();
    void MoveCamera();
    void DrawLabels(const glm::mat4& clip_from_world);
    void DrawLoadingIndicator();

    visualization::SceneViewRenderer renderer_;
    scene::CameraManager camera_;
    std::shared_ptr<const osi3::SensorData> frame_data_;  ///< The frame shown, to fit a scene without host on reset.
    scene::MovementKeys movement_keys_;
    QTimer movement_timer_;         ///< Moves the camera while a movement key is held.
    QElapsedTimer movement_clock_;  ///< Time since the last movement step.
    bool gl_ready_ = false;
    bool gl_failed_ = false;  ///< The OpenGL initialization failed (reported); nothing is ever drawn.
    scene::LoadingIndicator loading_indicator_;
    bool trace_file_loading_ = false;
    QTimer trace_loading_timer_;     ///< Redraws while the trace file is read, when nothing else does.
    QElapsedTimer animation_clock_;  ///< Drives the spinner of the loading indicator.
    quint64 content_serial_ = 0;
    quint64 completed_serial_ = 0;  ///< Last serial FrameCompleted() was emitted for.
    QPoint last_cursor_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SCENE_VIEW_H_
