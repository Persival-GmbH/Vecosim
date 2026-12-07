// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/camera_section.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QSignalBlocker>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

CameraSection::CameraSection(const std::uint64_t sensor_id, QWidget* parent) : CameraSection(visualization::CameraId {{}, sensor_id}, parent) {}

CameraSection::CameraSection(const visualization::CameraId& id, QWidget* parent)
    : CollapsibleSection(id.stream.empty() ? tr("Camera %1").arg(id.sensor_id) : tr("%1: Camera %2").arg(QString::fromStdString(id.stream)).arg(id.sensor_id), parent),
      id_(id),
      show_image_(new QCheckBox(tr("Show image"), Content())) {
    show_image_->setToolTip(tr("Show/hide the camera image"));
    // The 3D view keeps the keyboard focus for the movement keys.
    show_image_->setFocusPolicy(Qt::NoFocus);

    sidebar_form::AddRow(sidebar_form::CreateForm(Content()), 0, tr("Enable:"), show_image_);

    connect(show_image_, &QCheckBox::toggled, this, [this](const bool checked) { emit ShowImageChanged(id_.sensor_id, checked); });
}

bool CameraSection::IsImageShown() const { return show_image_->isChecked(); }

void CameraSection::SetImageShown(const bool shown) {
    const QSignalBlocker blocker(show_image_);
    show_image_->setChecked(shown);
}

}  // namespace vecosim::gui
