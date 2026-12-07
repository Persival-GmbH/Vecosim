// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_CAMERA_IMAGE_WINDOW_H_
#define VECOSIM_GUI_CAMERA_IMAGE_WINDOW_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <QImage>
#include <QSize>
#include <QString>
#include <QWidget>

#include "osi_sensordata.pb.h"

#include "report/reporter.h"
#include "visualization/camera_image.h"

class QLabel;
class QListWidget;
class QStackedWidget;

namespace vecosim::gui {

class CameraImageView;

/**
 * @brief The separate camera image window, titled "Camera Sensor View".
 *
 * On the left, a thumbnail list with one entry per shown camera: its image scaled to 160 x 90 pixels, "Camera: <sensor
 * ID>", the image size and the channel format. On the right, the image of the selected camera, as large as the window
 * allows with its aspect ratio kept. If the selected camera is no longer listed, e.g. because its image
 * was hidden, the first camera is selected; a frame without any shown camera keeps the selection for the next frames.
 *
 * A camera whose image cannot be decoded shows a warning icon in the list and, when selected, the problem instead of
 * the image; the problem is also reported as a warning, and the Reporter counts its repeats over the frames.
 *
 * Decoding runs on the GUI thread. Measured for a 1920 x 1080 image in an optimized build on a desktop CPU: decoding
 * takes 0.3 ms for RGB_U8_LIN in the default pixel order, about 3 ms for mirrored or 8-bit mono images and about 6 ms
 * for 16-bit formats; the conversion for Qt about 0.5 ms and the thumbnail about 4 ms. That does not hold up playback,
 * so no worker thread is used. Only shown cameras are decoded, and only while the window is open.
 */
class CameraImageWindow : public QWidget {
    Q_OBJECT

   public:
    /// Size of the thumbnails in pixels.
    static constexpr QSize kThumbnailSize {160, 90};

    /**
     * @brief Creates the hidden window.
     * @param reporter Receives the problems of the images.
     * @param parent The main window; the camera image window is a separate top-level window that stays with it.
     */
    explicit CameraImageWindow(std::shared_ptr<report::Reporter> reporter, QWidget* parent = nullptr);

    /**
     * @brief Decodes and shows the cameras of a frame and reports their problems.
     * @param frame A normalized frame; the cameras are in `sensor_view[0].camera_sensor_view[]`.
     * @param sensor_ids The cameras to show, by sensor ID; cameras missing in the frame are not listed.
     */
    void ShowFrame(const osi3::SensorData& frame, const std::vector<std::uint64_t>& sensor_ids);

    /**
     * @brief Shows decoded cameras, without reporting their problems.
     * @param views The cameras, in the order of the list.
     */
    void ShowCameras(const std::vector<visualization::CameraView>& views);

    /// @brief Empties the list and the image and forgets the selection, e.g. when another trace is opened.
    void Clear();

    /// @return The sensor ID of the selected camera, or no value if no camera is listed.
    [[nodiscard]] std::optional<std::uint64_t> SelectedCamera() const;

    /**
     * @brief Selects a camera, as clicking its thumbnail does.
     * @param sensor_id The sensor ID; ignored if the camera is not listed.
     */
    void SelectCamera(std::uint64_t sensor_id);

    /**
     * @brief Selects a camera of a stream if it is listed.
     * @param id The camera.
     */
    void SelectCamera(const visualization::CameraId& id);

    /// @return The selected camera with its stream, or no value if no camera is listed.
    [[nodiscard]] std::optional<visualization::CameraId> SelectedCameraId() const;

    /// @return The listed cameras with their streams, in list order.
    [[nodiscard]] std::vector<visualization::CameraId> ListedCameraIds() const;

    /// @return The sensor IDs of the listed cameras, in list order.
    [[nodiscard]] std::vector<std::uint64_t> ListedCameras() const;

    /// @return The image shown on the right; a null image while a problem or nothing is shown.
    [[nodiscard]] QImage ShownImage() const;

    /// @return The problem shown instead of the image, or an empty string if none is shown.
    [[nodiscard]] QString ShownProblem() const;

   signals:
    /// Emitted when the user closes the window.
    void Closed();

   protected:
    void closeEvent(QCloseEvent* event) override;

   private:
    struct Entry {
        visualization::CameraId id;
        QImage image;
        QString problem;
    };

    void ShowSelected();

    std::shared_ptr<report::Reporter> reporter_;
    QListWidget* thumbnails_;
    QStackedWidget* pages_;
    CameraImageView* image_view_;
    QLabel* problem_text_;
    std::vector<Entry> entries_;
    std::optional<visualization::CameraId> selected_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_CAMERA_IMAGE_WINDOW_H_
