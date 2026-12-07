// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_CAMERAS_PANEL_H_
#define VECOSIM_GUI_CAMERAS_PANEL_H_

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <QWidget>

#include "visualization/camera_image.h"

class QVBoxLayout;

namespace vecosim::gui {

class CameraSection;

/**
 * @brief The camera sections of the left menu: one collapsible CameraSection per camera, by sensor ID.
 *
 * ShowCameras() is called for every shown frame: cameras that appear later in a trace or stream get their section then;
 * cameras that no longer appear keep theirs. Reset() empties the list for a new trace or stream.
 */
class CamerasPanel : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the empty panel.
     * @param parent Optional Qt parent.
     */
    explicit CamerasPanel(QWidget* parent = nullptr);

    /**
     * @brief Removes all sections, e.g. when another trace or stream is opened. Emits ShownCamerasChanged() if an image
     * was shown.
     */
    void Reset();

    /**
     * @brief Adds the sections of cameras not listed yet.
     * @param sensor_ids The cameras of the frame (visualization::CameraSensorIds()).
     */
    void ShowCameras(const std::vector<std::uint64_t>& sensor_ids);

    /**
     * @brief Adds the sections of cameras of a stream not listed yet; listed by stream, then by sensor ID.
     * @param stream The producer of a live stream (visualization::CameraId::stream); empty for a trace or TCP.
     * @param sensor_ids The cameras of the stream's frame (visualization::CameraSensorIds()).
     */
    void ShowCameras(const std::string& stream, const std::vector<std::uint64_t>& sensor_ids);

    /// @return The cameras whose image is shown, with their streams.
    [[nodiscard]] std::vector<visualization::CameraId> ShownCameraIds() const;

    /// @return The cameras whose image is shown, by sensor ID.
    [[nodiscard]] std::vector<std::uint64_t> ShownCameras() const;

    /// @brief Unchecks "Show image" in every section, e.g. when the camera image window was closed. Emits nothing.
    void HideAllImages();

    /// @return The sections, in the order they are listed.
    [[nodiscard]] std::vector<CameraSection*> Sections() const;

   signals:
    /// Emitted when the user shows or hides the image of a camera; ShownCameras() has the cameras shown now.
    void ShownCamerasChanged();

   private:
    QVBoxLayout* sections_layout_;
    std::map<visualization::CameraId, CameraSection*> sections_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_CAMERAS_PANEL_H_
