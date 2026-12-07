// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_CAMERA_SECTION_H_
#define VECOSIM_GUI_CAMERA_SECTION_H_

#include <cstdint>

#include "gui/collapsible_section.h"
#include "visualization/camera_image.h"

class QCheckBox;

namespace vecosim::gui {

/**
 * @brief The collapsible section of one camera in the left menu, titled e.g. "Camera 2".
 *
 * Its only row, "Enable:" "Show image", shows or hides the camera's image in the camera image window.
 */
class CameraSection : public CollapsibleSection {
    Q_OBJECT

   public:
    /**
     * @brief Creates the collapsed section with the image hidden.
     * @param sensor_id The sensor ID of the camera.
     * @param parent Optional Qt parent.
     */
    explicit CameraSection(std::uint64_t sensor_id, QWidget* parent = nullptr);

    /**
     * @brief Creates the section of a camera of a stream, titled "<stream>: Camera <id>" for a live stream.
     * @param id The camera.
     * @param parent Optional Qt parent.
     */
    explicit CameraSection(const visualization::CameraId& id, QWidget* parent = nullptr);

    /// @return The camera.
    [[nodiscard]] const visualization::CameraId& Id() const { return id_; }

    /// @return The sensor ID of the camera.
    [[nodiscard]] std::uint64_t SensorId() const { return id_.sensor_id; }

    /// @return True while "Show image" is checked.
    [[nodiscard]] bool IsImageShown() const;

    /**
     * @brief Checks or unchecks "Show image" without emitting ShowImageChanged().
     * @param shown True to check it.
     */
    void SetImageShown(bool shown);

   signals:
    /**
     * @brief Emitted when the user checks or unchecks "Show image".
     * @param sensor_id The sensor ID of the camera.
     * @param shown True if it is checked now.
     */
    void ShowImageChanged(std::uint64_t sensor_id, bool shown);

   private:
    visualization::CameraId id_;
    QCheckBox* show_image_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_CAMERA_SECTION_H_
