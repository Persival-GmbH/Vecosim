// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/scene_view.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <QColor>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QRectF>
#include <QTimer>
#include <QWheelEvent>

#include "osi/osi_normalization.h"
#include "scene/camera_scene.h"
#include "scene/scene_builder.h"
#include "scene/scene_style.h"
#include "scene/screen_projection.h"

namespace vecosim::gui {

namespace {

constexpr double kWheelStepAngle = 120.0;
/// Interval in which frames are drawn while models or the sky load in the background, instead of back to back.
constexpr int kBackgroundLoadPollMilliseconds = 50;
/// Interval of the camera movement steps while a movement key is held.
constexpr int kMovementStepMilliseconds = 15;
/// Longest time one movement step covers, so that a stalled frame does not make the camera jump.
constexpr float kMaximumMovementStepSeconds = 0.1F;
constexpr float kMillisecondsPerSecond = 1000.0F;

/// Width of the outline around the label text, in logical pixels.
constexpr qreal kLabelOutlineWidth = 2.0;

/// @name Loading indicator, in logical pixels
/// @{
constexpr qreal kIndicatorMargin = 16.0;           ///< Distance from the bottom edge of the view.
constexpr qreal kIndicatorPadding = 10.0;          ///< Space inside the panel.
constexpr qreal kIndicatorCornerRadius = 6.0;      ///< Rounding of the panel.
constexpr qreal kSpinnerSize = 14.0;               ///< Diameter of the spinner.
constexpr qreal kSpinnerWidth = 2.5;               ///< Line width of the spinner.
constexpr int kSpinnerSpanDegrees = 270;           ///< Length of the spinner arc.
constexpr qint64 kSpinnerTurnMilliseconds = 1000;  ///< Time of one spinner turn.
constexpr int kFullCircleDegrees = 360;
constexpr int kQtAngleUnitsPerDegree = 16;  ///< QPainter::drawArc() takes 1/16 degrees.
constexpr int kPanelAlpha = 220;            ///< Opacity of the panel, 0 to 255.

/// @}

void* GetGlFunction(const char* name) { return reinterpret_cast<void*>(QOpenGLContext::currentContext()->getProcAddress(name)); }

QColor StyleColor(const glm::vec4& color) { return QColor::fromRgbF(color.r, color.g, color.b, color.a); }

/// @return The movement key flag of a key, or nullptr if the key does not move the camera.
bool* MovementKey(scene::MovementKeys& keys, const int key) {
    switch (key) {
        case Qt::Key_W:
            return &keys.forward;
        case Qt::Key_S:
            return &keys.backward;
        case Qt::Key_A:
            return &keys.left;
        case Qt::Key_D:
            return &keys.right;
        case Qt::Key_E:
            return &keys.up;
        case Qt::Key_Q:
            return &keys.down;
        default:
            return nullptr;
    }
}

}  // namespace

SceneView::SceneView(std::shared_ptr<report::Reporter> reporter, QWidget* parent) : QOpenGLWidget(parent), renderer_(std::move(reporter)) {
    setFocusPolicy(Qt::StrongFocus);
    animation_clock_.start();
    trace_loading_timer_.setInterval(kBackgroundLoadPollMilliseconds);
    connect(&trace_loading_timer_, &QTimer::timeout, this, [this] { update(); });
    movement_timer_.setInterval(kMovementStepMilliseconds);
    connect(&movement_timer_, &QTimer::timeout, this, &SceneView::MoveCamera);
}

SceneView::~SceneView() { ReleaseGl(); }

void SceneView::ShowFrame(const data::Frame& frame, const std::filesystem::path& base_directory, const bool new_scene) {
    ShowFrameSet(data::SingleStreamFrameSet(frame), base_directory, new_scene);
}

void SceneView::ShowFrameSet(const data::FrameSet& frame_set, const std::filesystem::path& base_directory, const bool new_scene) {
    const data::Frame frame = frame_set.ground_truth.value_or(data::Frame {});
    frame_data_ = frame.data;
    const osi3::GroundTruth* ground_truth = frame.data ? osi::GroundTruthOf(*frame.data) : nullptr;
    if (new_scene) {
        camera_.StartNewScene();
    }
    bool targets_changed = new_scene;
    if (ground_truth != nullptr) {
        targets_changed = camera_.ShowScene(scene::CameraSceneOf(*frame.data)) || targets_changed;
    }
    if (new_scene) {
        ResetCamera();
    }
    if (targets_changed) {
        emit TrackingTargetsChanged();
    }
    renderer_.SetFrameSet(frame_set, base_directory);
    ++content_serial_;
    update();
}

void SceneView::Clear() {
    frame_data_.reset();
    renderer_.Clear();
    ++content_serial_;
    update();
}

void SceneView::ResetAssets() { renderer_.ResetAssets(); }

void SceneView::ReloadAssets() {
    renderer_.ReloadAssets();
    update();
}

void SceneView::SetAssetDirectory(const std::filesystem::path& directory) { renderer_.SetAssetDirectory(directory); }

void SceneView::SetLighting(const visualization::LightingOptions& options) {
    renderer_.SetLighting(options);
    update();
}

void SceneView::SetRenderOptions(const visualization::RenderOptions& options) {
    renderer_.SetRenderOptions(options);
    update();
}

void SceneView::SetVisibility(const visualization::SceneVisibility& visibility) {
    renderer_.SetVisibility(visibility);
    update();
}

void SceneView::SetWarningOptions(const visualization::WarningOptions& options) { renderer_.SetWarningOptions(options); }

void SceneView::SetPointCloudStyles(std::map<visualization::PointCloudId, visualization::PointCloudStyle> styles) {
    renderer_.SetPointCloudStyles(std::move(styles));
    update();
}

void SceneView::SetDetectedObjectOptions(const visualization::DetectedObjectOptions& options) {
    renderer_.SetDetectedObjectOptions(options);
    update();
}

void SceneView::SetShowOccludedDetections(const bool on_top) {
    renderer_.SetShowOccludedDetections(on_top);
    update();
}

void SceneView::SetCameraMode(const scene::CameraMode mode) {
    camera_.SetMode(mode);
    UpdateMovementTimer();
    update();
}

void SceneView::SetCameraSpeed(const float speed) { camera_.SetSpeed(speed); }

void SceneView::SetTrackedObject(const std::uint64_t id) {
    camera_.SetTrackedObject(id);
    emit TrackingTargetsChanged();
    update();
}

void SceneView::ResetCamera() {
    // Without a host vehicle, the view shows all objects; their box is only needed then, so it is computed here.
    std::optional<scene::Bounds> bounds;
    if (frame_data_) {
        if (const auto* ground_truth = osi::GroundTruthOf(*frame_data_)) {
            bounds = scene::ObjectBounds(*ground_truth);
        }
    }
    camera_.Reset(bounds);
    update();
}

void SceneView::SetTraceFileLoading(const bool loading) {
    if (loading == trace_file_loading_) {
        return;
    }
    trace_file_loading_ = loading;
    if (loading) {
        trace_loading_timer_.start();
    } else {
        trace_loading_timer_.stop();
    }
    update();
}

bool SceneView::IsTraceFileLoading() const { return trace_file_loading_; }

const scene::Camera& SceneView::GetCamera() const { return camera_.GetCamera(); }

const std::vector<scene::TrackingTarget>& SceneView::TrackingTargets() const { return camera_.TrackingTargets(); }

std::optional<std::uint64_t> SceneView::TrackedObject() const { return camera_.TrackedObject(); }

int SceneView::MaxSamples() const { return renderer_.MaxSamples(); }

quint64 SceneView::ContentSerial() const { return content_serial_; }

void SceneView::initializeGL() {
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &SceneView::ReleaseGl, Qt::UniqueConnection);
    gl_ready_ = renderer_.Initialize(&GetGlFunction);
    gl_failed_ = !gl_ready_;
    if (!gl_ready_) {
        emit InitializationFailed();
    }
}

void SceneView::paintGL() {
    if (!gl_ready_) {
        return;
    }
    const qreal pixel_ratio = devicePixelRatio();
    const int pixel_width = static_cast<int>(width() * pixel_ratio);
    const int pixel_height = static_cast<int>(height() * pixel_ratio);
    const float aspect_ratio = pixel_height > 0 ? static_cast<float>(pixel_width) / static_cast<float>(pixel_height) : 1.0F;
    const auto& camera = camera_.GetCamera();

    const glm::mat4 view_matrix = camera.ViewMatrix();
    const glm::mat4 projection_matrix = scene::ProjectionMatrix(camera, aspect_ratio);
    const auto status =
        renderer_.Render(view_matrix, projection_matrix, camera.Eye(), camera.Center(), pixel_width, pixel_height, defaultFramebufferObject(), static_cast<float>(pixel_ratio));
    if (status.rendered) {
        DrawLabels(projection_matrix * view_matrix);
    }
    // Frames that are not complete keep being drawn (needs_redraw or waiting_for_loads), and so do all frames while the
    // trace file is read (trace_loading_timer_), which also animates the indicator; once a frame is complete and the
    // trace file is read, it disappears after lingering briefly (redrawn once more) and nothing is redrawn.
    const scene::LoadPhase phase = scene::LoadPhaseOf(trace_file_loading_, status.rendered && !status.complete);
    if (loading_indicator_.Update(phase, std::chrono::steady_clock::now())) {
        DrawLoadingIndicator();
    }
    if (status.needs_redraw) {
        update();
    } else if (status.waiting_for_loads || loading_indicator_.IsLingering()) {
        QTimer::singleShot(kBackgroundLoadPollMilliseconds, this, [this] { update(); });
    }
    // A frame showing the indicator is not final; e.g. a screenshot must not capture it.
    emit FrameRendered(status.complete && status.has_content && phase == scene::LoadPhase::kNone && !loading_indicator_.IsVisible());
    if (status.complete && completed_serial_ != content_serial_) {
        completed_serial_ = content_serial_;
        emit FrameCompleted(content_serial_);
    }
}

void SceneView::DrawLabels(const glm::mat4& clip_from_world) {
    const auto& labels = renderer_.Labels();
    if (labels.empty()) {
        return;
    }
    // QPainter works in logical pixels; the projection only depends on the aspect ratio, which is the same.
    const auto logical_width = static_cast<float>(width());
    const auto logical_height = static_cast<float>(height());
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPen outline(StyleColor(scene::SceneStyle::kLabelOutline), kLabelOutlineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QColor text_color = StyleColor(scene::SceneStyle::kLabelText);
    const QFontMetricsF metrics(font());
    for (const auto& label : labels) {
        const auto position = scene::ProjectToScreen(clip_from_world, label.anchor, logical_width, logical_height);
        if (!position) {
            continue;
        }
        const QString text = QString::fromStdString(label.text);
        // Labels entirely off the screen are skipped: they are invisible, and anchors just in front of the camera can
        // lie so far off that the painter warns about the path size.
        const auto margin = static_cast<float>(std::max(metrics.horizontalAdvance(text), metrics.height()) + kLabelOutlineWidth);
        if (!scene::IsNearScreen(*position, logical_width, logical_height, margin)) {
            continue;
        }
        QPainterPath path;
        path.addText(QPointF(position->x, position->y), font(), text);
        painter.strokePath(path, outline);
        painter.fillPath(path, text_color);
    }
}

bool SceneView::IsLoadingIndicatorShown() const { return loading_indicator_.IsVisible(); }

scene::LoadPhase SceneView::LoadingIndicatorPhase() const { return loading_indicator_.Phase(); }

void SceneView::DrawLoadingIndicator() {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QString text = loading_indicator_.Phase() == scene::LoadPhase::kTraceFile ? tr("Loading trace file...") : tr("Drawing the scene...");
    const QFontMetricsF metrics(font());
    const qreal content_width = kSpinnerSize + kIndicatorPadding + metrics.horizontalAdvance(text);
    const qreal content_height = std::max(kSpinnerSize, metrics.height());
    const QRectF panel(((width() - content_width) / 2.0) - kIndicatorPadding, height() - kIndicatorMargin - content_height - (2.0 * kIndicatorPadding),
                       content_width + (2.0 * kIndicatorPadding), content_height + (2.0 * kIndicatorPadding));

    // Colors of the system palette, so the panel follows the light or dark mode of the desktop.
    QColor panel_color = palette().color(QPalette::Window);
    panel_color.setAlpha(kPanelAlpha);
    painter.setPen(Qt::NoPen);
    painter.setBrush(panel_color);
    painter.drawRoundedRect(panel, kIndicatorCornerRadius, kIndicatorCornerRadius);

    const QRectF spinner(panel.left() + kIndicatorPadding, panel.center().y() - (kSpinnerSize / 2.0), kSpinnerSize, kSpinnerSize);
    const auto turn = static_cast<int>((animation_clock_.elapsed() % kSpinnerTurnMilliseconds) * kFullCircleDegrees / kSpinnerTurnMilliseconds);
    painter.setPen(QPen(palette().color(QPalette::Highlight), kSpinnerWidth, Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(Qt::NoBrush);
    painter.drawArc(spinner, -turn * kQtAngleUnitsPerDegree, kSpinnerSpanDegrees * kQtAngleUnitsPerDegree);

    painter.setPen(palette().color(QPalette::WindowText));
    const QRectF text_area(spinner.right() + kIndicatorPadding, panel.top(), panel.right() - spinner.right() - kIndicatorPadding, panel.height());
    painter.drawText(text_area, Qt::AlignLeft | Qt::AlignVCenter, text);
}

void SceneView::mousePressEvent(QMouseEvent* event) { last_cursor_ = event->position().toPoint(); }

void SceneView::mouseMoveEvent(QMouseEvent* event) {
    const QPoint cursor = event->position().toPoint();
    const QPoint delta = cursor - last_cursor_;
    last_cursor_ = cursor;
    const glm::vec2 cursor_delta(static_cast<float>(delta.x()), static_cast<float>(delta.y()));

    const auto action = scene::DragActionFor(camera_.Mode(), event->buttons().testFlag(Qt::LeftButton), event->buttons().testFlag(Qt::MiddleButton),
                                             event->modifiers().testFlag(Qt::ControlModifier), event->modifiers().testFlag(Qt::AltModifier));
    if (action && camera_.Drag(cursor_delta, *action)) {
        update();
    }
}

void SceneView::wheelEvent(QWheelEvent* event) {
    camera_.Scroll(static_cast<float>(event->angleDelta().y() / kWheelStepAngle));
    update();
}

void SceneView::keyPressEvent(QKeyEvent* event) {
    bool* key = MovementKey(movement_keys_, event->key());
    if (key == nullptr) {
        QOpenGLWidget::keyPressEvent(event);
        return;
    }
    // Held keys repeat; only the first press counts, the timer moves the camera while the key is held.
    if (!event->isAutoRepeat()) {
        *key = true;
        UpdateMovementTimer();
    }
}

void SceneView::keyReleaseEvent(QKeyEvent* event) {
    bool* key = MovementKey(movement_keys_, event->key());
    if (key == nullptr) {
        QOpenGLWidget::keyReleaseEvent(event);
        return;
    }
    if (!event->isAutoRepeat()) {
        *key = false;
        UpdateMovementTimer();
    }
}

void SceneView::focusOutEvent(QFocusEvent* event) {
    // Releases are not delivered without the focus (e.g. after switching windows); the camera must not keep drifting.
    movement_keys_ = scene::MovementKeys {};
    UpdateMovementTimer();
    QOpenGLWidget::focusOutEvent(event);
}

void SceneView::UpdateMovementTimer() {
    const bool moving = movement_keys_.Any() && camera_.Mode() == scene::CameraMode::kFirstPerson;
    if (moving && !movement_timer_.isActive()) {
        movement_clock_.start();
        movement_timer_.start();
    } else if (!moving) {
        movement_timer_.stop();
    }
}

void SceneView::MoveCamera() {
    const float elapsed_seconds = std::min(static_cast<float>(movement_clock_.restart()) / kMillisecondsPerSecond, kMaximumMovementStepSeconds);
    if (camera_.Move(movement_keys_, elapsed_seconds)) {
        update();
    }
}

void SceneView::ReleaseGl() {
    if (!gl_ready_) {
        return;
    }
    makeCurrent();
    renderer_.Release();
    doneCurrent();
    gl_ready_ = false;
    // The context outlives this object during destruction; it must not call back into it.
    if (context() != nullptr) {
        disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &SceneView::ReleaseGl);
    }
}

}  // namespace vecosim::gui
