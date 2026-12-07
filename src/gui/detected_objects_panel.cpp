// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/detected_objects_panel.h"

#include <QVBoxLayout>

#include "gui/detected_object_section.h"

namespace vecosim::gui {

using visualization::DetectedObjectKind;

DetectedObjectsPanel::DetectedObjectsPanel(QWidget* parent)
    : QWidget(parent),
      moving_(new DetectedObjectSection(DetectedObjectKind::kMoving, visualization::DefaultDetectedObjectStyle(DetectedObjectKind::kMoving), this)),
      stationary_(new DetectedObjectSection(DetectedObjectKind::kStationary, visualization::DefaultDetectedObjectStyle(DetectedObjectKind::kStationary), this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    for (DetectedObjectSection* section : {moving_, stationary_}) {
        layout->addWidget(section);
        connect(section, &DetectedObjectSection::StyleChanged, this, [this] { emit OptionsChanged(Options()); });
    }
    Reset();
}

void DetectedObjectsPanel::Reset() {
    moving_->hide();
    stationary_->hide();
}

void DetectedObjectsPanel::ShowDetectedObjects(const visualization::DetectedObjectKinds& kinds) {
    if (kinds.moving) {
        moving_->show();
    }
    if (kinds.stationary) {
        stationary_->show();
    }
}

visualization::DetectedObjectOptions DetectedObjectsPanel::Options() const { return visualization::DetectedObjectOptions {moving_->Style(), stationary_->Style()}; }

void DetectedObjectsPanel::SetOptions(const visualization::DetectedObjectOptions& options) {
    moving_->SetStyle(options.moving);
    stationary_->SetStyle(options.stationary);
}

DetectedObjectSection* DetectedObjectsPanel::Section(const DetectedObjectKind kind) const { return kind == DetectedObjectKind::kMoving ? moving_ : stationary_; }

}  // namespace vecosim::gui
