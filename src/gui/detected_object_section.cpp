// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/detected_object_section.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>

#include "gui/settings_store.h"
#include "gui/sidebar_form.h"

namespace vecosim::gui {

DetectedObjectSection::DetectedObjectSection(const visualization::DetectedObjectKind kind, const visualization::DetectedObjectStyle& style, QWidget* parent)
    : CollapsibleSection(QString::fromStdString(visualization::DetectedObjectTitle(kind)), parent),
      kind_(kind),
      style_(style),
      visible_(new QCheckBox(tr("Show detected objects"), Content())),
      color_button_(new QPushButton(tr("Set Color"), Content())) {
    visible_->setToolTip(tr("Show/hide the detected objects"));
    color_button_->setToolTip(tr("Choose a solid color for the detected objects"));
    // The 3D view keeps the keyboard focus for the movement keys.
    visible_->setFocusPolicy(Qt::NoFocus);
    color_button_->setFocusPolicy(Qt::NoFocus);

    QGridLayout* layout = sidebar_form::CreateForm(Content());
    sidebar_form::AddRow(layout, 0, tr("Enable:"), visible_);
    layout->addWidget(sidebar_form::Label(tr("Color:"), Content()), 1, sidebar_form::kLabelColumn);
    layout->addWidget(color_button_, 1, sidebar_form::kFieldColumn, Qt::AlignLeft);

    SetStyle(style);

    connect(visible_, &QCheckBox::toggled, this, [this](const bool checked) {
        style_.visible = checked;
        emit StyleChanged(kind_, style_);
    });
    connect(color_button_, &QPushButton::clicked, this, &DetectedObjectSection::ChooseColor);
}

void DetectedObjectSection::SetStyle(const visualization::DetectedObjectStyle& style) {
    style_ = style;
    const QSignalBlocker block_visible(visible_);
    visible_->setChecked(style_.visible);
}

void DetectedObjectSection::SetColor(const QColor& color) {
    if (!color.isValid()) {
        return;
    }
    style_.color = FromQColor(color);
    emit StyleChanged(kind_, style_);
}

void DetectedObjectSection::ChooseColor() {
    // The native color dialog of the platform.
    SetColor(QColorDialog::getColor(ToQColor(style_.color), this, tr("Select Color")));
}

}  // namespace vecosim::gui
