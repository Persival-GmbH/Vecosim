// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/camera_image_view.h"

#include <cstddef>
#include <limits>

#include <QPainter>

namespace vecosim::gui {

namespace {

constexpr int kRgbBytes = 3;

}  // namespace

QImage ToQImage(const visualization::CameraImage& image) {
    constexpr auto kMaximumSide = static_cast<std::uint32_t>(std::numeric_limits<int>::max() / kRgbBytes);
    if (image.width == 0 || image.height == 0 || image.width > kMaximumSide || image.height > kMaximumSide ||
        image.rgb.size() < static_cast<std::size_t>(image.width) * image.height * kRgbBytes) {
        return {};
    }
    // A view of the decoded bytes, converted into a copy that owns its data.
    const QImage view(image.rgb.data(), static_cast<int>(image.width), static_cast<int>(image.height), static_cast<qsizetype>(image.width) * kRgbBytes, QImage::Format_RGB888);
    return view.convertToFormat(QImage::Format_RGB32);
}

QRect FitImage(const QSize image_size, const QRect area) {
    if (image_size.isEmpty() || area.isEmpty()) {
        return {};
    }
    const QSize size = image_size.scaled(area.size(), Qt::KeepAspectRatio);
    return {area.x() + ((area.width() - size.width()) / 2), area.y() + ((area.height() - size.height()) / 2), size.width(), size.height()};
}

QImage Thumbnail(const QImage& image, const QSize size) {
    if (image.isNull() || size.isEmpty()) {
        return {};
    }
    const QRect target = FitImage(image.size(), QRect(QPoint(0, 0), size));
    const bool enlarged = target.width() > image.width();
    QImage thumbnail(size, QImage::Format_ARGB32_Premultiplied);
    thumbnail.fill(Qt::transparent);
    {
        QPainter painter(&thumbnail);
        painter.drawImage(target, image.scaled(target.size(), Qt::IgnoreAspectRatio, enlarged ? Qt::FastTransformation : Qt::SmoothTransformation));
    }
    return thumbnail;
}

CameraImageView::CameraImageView(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(1, 1);
}

void CameraImageView::SetImage(const QImage& image) {
    image_ = image;
    update();
}

QRect CameraImageView::ImageRect() const { return FitImage(image_.size(), rect()); }

void CameraImageView::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    // The window background of the palette around the image, light or dark with the system.
    painter.fillRect(rect(), palette().window());
    const QRect target = ImageRect();
    if (target.isEmpty()) {
        return;
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform, target.width() < image_.width());
    painter.drawImage(target, image_);
}

}  // namespace vecosim::gui
