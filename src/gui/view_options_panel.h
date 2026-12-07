// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_VIEW_OPTIONS_PANEL_H_
#define VECOSIM_GUI_VIEW_OPTIONS_PANEL_H_

#include <cstdint>
#include <optional>
#include <vector>

#include <QWidget>

#include "scene/camera_mode.h"
#include "scene/camera_scene.h"

class QButtonGroup;
class QComboBox;
class QRadioButton;
class QSlider;

namespace vecosim::gui {

/**
 * @brief View section of the left viewport menu: the camera mode and its speed.
 *
 * "View mode:" chooses "First person", "Pan & rotate" or "Track object"; in Track Object mode, an indented "ID:"
 * choice below selects the tracked moving object, marking the host vehicle and objects that are not in the current
 * frame. "Reset" returns the view to its default position, "Moving speed:" (1 to 100) scales zooming and first-person
 * movement. None of the controls takes the keyboard focus, so the movement keys keep reaching the 3D view, and the
 * mouse wheel does not change the speed or the tracked object.
 */
class ViewOptionsPanel : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the panel with the default settings.
     * @param parent Optional Qt parent.
     */
    explicit ViewOptionsPanel(QWidget* parent = nullptr);

    /// @return The chosen mode and speed.
    [[nodiscard]] scene::CameraSettings Settings() const;

    /**
     * @brief Shows a mode and speed without emitting signals.
     * @param settings The settings.
     */
    void SetSettings(const scene::CameraSettings& settings);

    /**
     * @brief Shows the objects that can be tracked, without emitting TrackedObjectChanged().
     * @param targets The moving objects, in the order to show them.
     * @param tracked The tracked object to select.
     */
    void SetTrackingTargets(const std::vector<scene::TrackingTarget>& targets, std::optional<std::uint64_t> tracked);

   signals:
    /**
     * @brief Emitted when the user chooses another mode.
     * @param mode The new mode.
     */
    void ModeChanged(vecosim::scene::CameraMode mode);

    /**
     * @brief Emitted when the user moves the speed slider.
     * @param speed The new speed, kMinimumCameraSpeed to kMaximumCameraSpeed.
     */
    void SpeedChanged(float speed);

    /**
     * @brief Emitted when the user chooses another object to track.
     * @param id OSI id of the moving object.
     */
    void TrackedObjectChanged(std::uint64_t id);

    /// Emitted when the user clicks "Reset".
    void ResetRequested();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    [[nodiscard]] scene::CameraMode Mode() const;
    void UpdateTrackingControls();

    QRadioButton* first_person_;
    QRadioButton* pan_and_rotate_;
    QRadioButton* track_object_;
    QButtonGroup* modes_;
    QWidget* tracking_controls_;
    QComboBox* tracked_object_;
    QSlider* speed_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_VIEW_OPTIONS_PANEL_H_
