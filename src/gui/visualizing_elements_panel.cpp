// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/visualizing_elements_panel.h"

#include <initializer_list>
#include <utility>

#include <QCheckBox>
#include <QGridLayout>
#include <QSignalBlocker>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

namespace {

QCheckBox* CheckBox(QWidget* parent, const QString& text, const QString& tool_tip) {
    auto* box = new QCheckBox(text, parent);
    box->setToolTip(tool_tip);
    return box;
}

}  // namespace

VisualizingElementsPanel::VisualizingElementsPanel(QWidget* parent)
    : QWidget(parent),
      stationary_environment_(CheckBox(this, tr("Stationary environment"), tr("Show/hide the ground truth's stationary environment"))),
      lanes_(CheckBox(this, tr("Lanes"), tr("Show/hide the ground truth's lanes"))),
      lane_boundaries_(CheckBox(this, tr("Lane boundaries"), tr("Show/hide the ground truth's lane boundaries"))),
      stationary_objects_(CheckBox(this, tr("Stationary objects"), tr("Show/hide the ground truth's stationary objects"))),
      moving_objects_(CheckBox(this, tr("Moving objects"), tr("Show/hide the ground truth's moving objects"))),
      environmental_effects_(CheckBox(this, tr("Environmental effects"),
                                      tr("Show/hide the ground truth's environmental effects\n\n"
                                         "Rain and atmospheric haze as specified by the precipitation and fog level in the ASAM OSI ground truth.\n"
                                         "The cloud cover defined in ASAM OSI also selects the sky, overriding the one chosen in the settings.\n\n"
                                         "When disabled, or when ASAM OSI does not specify the cloud cover, the sky from the settings is used."))),
      coordinate_systems_(CheckBox(this, tr("Coordinate systems"), tr("Show/hide the origins of the coordinate systems"))),
      short_information_(CheckBox(this, tr("Short information"), tr("Show/hide short information on the ground truth's moving objects"))) {
    QGridLayout* layout = sidebar_form::CreateForm(this);
    int row = 0;
    for (QCheckBox* box :
         {stationary_environment_, lanes_, lane_boundaries_, stationary_objects_, moving_objects_, environmental_effects_, coordinate_systems_, short_information_}) {
        sidebar_form::AddRow(layout, row, row == 0 ? tr("Ground truth:") : QString(), box);
        ++row;
        connect(box, &QCheckBox::toggled, this, &VisualizingElementsPanel::EmitOptions);
    }

    SetOptions(visualization::SceneVisibility {});
}

visualization::SceneVisibility VisualizingElementsPanel::Options() const {
    visualization::SceneVisibility options;
    options.stationary_environment = stationary_environment_->isChecked();
    options.lanes = lanes_->isChecked();
    options.lane_boundaries = lane_boundaries_->isChecked();
    options.stationary_objects = stationary_objects_->isChecked();
    options.moving_objects = moving_objects_->isChecked();
    options.environmental_effects = environmental_effects_->isChecked();
    options.coordinate_systems = coordinate_systems_->isChecked();
    options.short_information = short_information_->isChecked();
    options.bounding_boxes = false;
    return options;
}

void VisualizingElementsPanel::SetOptions(const visualization::SceneVisibility& options) {
    const std::initializer_list<std::pair<QCheckBox*, bool>> values {
        {stationary_environment_, options.stationary_environment},
        {lanes_, options.lanes},
        {lane_boundaries_, options.lane_boundaries},
        {stationary_objects_, options.stationary_objects},
        {moving_objects_, options.moving_objects},
        {environmental_effects_, options.environmental_effects},
        {coordinate_systems_, options.coordinate_systems},
        {short_information_, options.short_information},
    };
    for (const auto& [box, checked] : values) {
        const QSignalBlocker block(box);
        box->setChecked(checked);
    }
    UpdateEnabledState();
}

void VisualizingElementsPanel::UpdateEnabledState() { short_information_->setEnabled(moving_objects_->isChecked()); }

void VisualizingElementsPanel::EmitOptions() {
    UpdateEnabledState();
    emit OptionsChanged(Options());
}

}  // namespace vecosim::gui
