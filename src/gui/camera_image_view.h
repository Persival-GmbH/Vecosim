// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_CAMERA_IMAGE_VIEW_H_
#define VECOSIM_GUI_CAMERA_IMAGE_VIEW_H_

#include <QImage>
#include <QRect>
#include <QSize>
#include <QWidget>

#include "visualization/camera_image.h"

namespace vecosim::gui {

/**
 * @brief Converts a decoded camera image into a QImage.
 * @param image The decoded image.
 * @return A deep copy in QImage::Format_RGB32 (fast to draw); a null image if the image is empty or too large for Qt.
 */
QImage ToQImage(const visualization::CameraImage& image);

/**
 * @brief The rectangle an image of a size takes in an area: as large as possible, aspect ratio kept, centered.
 * @param image_size Size of the image.
 * @param area The area.
 * @return The target rectangle; empty if the image or the area is empty.
 */
QRect FitImage(QSize image_size, QRect area);

/**
 * @brief Scales an image to a thumbnail of a size: as large as possible with its aspect ratio kept, centered on a
 * transparent background, so that thumbnails of all aspect ratios line up.
 *
 * Enlarged images keep their pixels sharp (nearest neighbor), so small images such as radar maps stay readable;
 * reduced images are filtered.
 *
 * @param image The image.
 * @param size The size to fit into.
 * @return The thumbnail of the given size; a null image for a null image or an empty size.
 */
QImage Thumbnail(const QImage& image, QSize size);

/**
 * @brief Shows one camera image as large as possible with its aspect ratio kept, centered on the window background.
 * Enlarged images keep their pixels sharp, reduced images are filtered.
 */
class CameraImageView : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the view without an image.
     * @param parent Optional Qt parent.
     */
    explicit CameraImageView(QWidget* parent = nullptr);

    /**
     * @brief Sets the image shown and repaints.
     * @param image The image; a null image shows only the background.
     */
    void SetImage(const QImage& image);

    /// @return The image shown.
    [[nodiscard]] const QImage& Image() const { return image_; }

    /// @return The rectangle the image is drawn into.
    [[nodiscard]] QRect ImageRect() const;

   protected:
    void paintEvent(QPaintEvent* event) override;

   private:
    QImage image_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_CAMERA_IMAGE_VIEW_H_
