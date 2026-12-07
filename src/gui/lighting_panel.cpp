// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/lighting_panel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

namespace {

constexpr int kMaximumAngleDegrees = 180;

QSlider* AngleSlider(QWidget* parent, const QString& accessible_name) {
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setRange(0, kMaximumAngleDegrees);
    slider->setAccessibleName(accessible_name);
    return slider;
}

QString DegreesText(const int degrees) { return QStringLiteral("%1°").arg(degrees); }

// Shows the angle of a slider; wide enough for the largest angle, so the slider does not move with the value.
QLabel* DegreesDisplay(QWidget* parent) {
    auto* label = new QLabel(parent);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setMinimumWidth(label->fontMetrics().horizontalAdvance(DegreesText(kMaximumAngleDegrees)));
    return label;
}

int SliderValue(const float degrees) { return std::clamp(static_cast<int>(std::lround(degrees)), 0, kMaximumAngleDegrees); }

/// An entry of the "Rendering:" choice.
struct ColoringEntry {
    visualization::SceneColoring coloring;
    const char* label;
};

/// The entries of the "Rendering:" choice; the entry index is the SceneColoring value.
constexpr std::array<ColoringEntry, 7> kColoringEntries {{
    {visualization::SceneColoring::kDefault, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "Default")},
    {visualization::SceneColoring::kAmbient, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "Ambient")},
    {visualization::SceneColoring::kPrimitiveId, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "Primitive ID")},
    {visualization::SceneColoring::kGeometryId, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "Geometry ID")},
    {visualization::SceneColoring::kMaterialId, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "Material ID")},
    {visualization::SceneColoring::kOpenMaterialExistence, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "OpenMATERIAL 3D existence")},
    {visualization::SceneColoring::kOpenMaterialId, QT_TRANSLATE_NOOP("vecosim::gui::LightingPanel", "OpenMATERIAL 3D ID")},
}};

constexpr bool EntriesFollowSceneColoringOrder() {
    for (std::size_t index = 0; index < kColoringEntries.size(); ++index) {
        if (static_cast<std::size_t>(kColoringEntries.at(index).coloring) != index) {
            return false;
        }
    }
    return true;
}

static_assert(EntriesFollowSceneColoringOrder(), "the combo box index must be the SceneColoring value");

/// Entries of the "Rendering:" choice up to (and without) the OpenMATERIAL 3D colorings.
constexpr int kColoringsWithoutOpenMaterial = static_cast<int>(visualization::SceneColoring::kOpenMaterialExistence);

bool IsOpenMaterial(const visualization::SceneColoring coloring) { return static_cast<int>(coloring) >= kColoringsWithoutOpenMaterial; }

}  // namespace

LightingPanel::LightingPanel(QWidget* parent)
    : QWidget(parent),
      sky_(new QRadioButton(tr("Sky"), this)),
      light_from_view_point_(new QRadioButton(tr("Light from view point"), this)),
      directional_light_(new QRadioButton(tr("Directional light"), this)),
      light_source_(new QButtonGroup(this)),
      sun_controls_(new QWidget(this)),
      elevation_slider_(AngleSlider(sun_controls_, tr("Elevation"))),
      elevation_display_(DegreesDisplay(sun_controls_)),
      azimuth_slider_(AngleSlider(sun_controls_, tr("Azimuth"))),
      azimuth_display_(DegreesDisplay(sun_controls_)),
      scene_coloring_(new QComboBox(this)),
      show_occluded_detections_(new QCheckBox(tr("Show occluded detections"), this)),
      show_bounding_boxes_(new QCheckBox(tr("Show bounding boxes"), this)) {
    sky_->setToolTip(tr("Show sky effect"));
    light_from_view_point_->setToolTip(tr("Light origin at the view point"));
    directional_light_->setToolTip(tr("Directional light from a point source, i.e. the sun\n\nSet the position of the light source with the sliders below"));
    // The OpenMATERIAL 3D colorings are added while data is shown, see SetOpenMaterialColoringsAvailable().
    for (int index = 0; index < kColoringsWithoutOpenMaterial; ++index) {
        scene_coloring_->addItem(tr(kColoringEntries.at(static_cast<std::size_t>(index)).label));
    }
    scene_coloring_->setToolTip(tr("Color all objects in the scene based on mesh attributes"));
    show_occluded_detections_->setToolTip(tr("Render occluded detections on top so they are always visible"));
    show_bounding_boxes_->setToolTip(tr("Draw a wireframe of the bounding box around every shown moving and stationary object"));

    light_source_->addButton(sky_);
    light_source_->addButton(light_from_view_point_);
    light_source_->addButton(directional_light_);

    // Elevation and azimuth belong to the directional light and are shown with it, in line with the other fields.
    QGridLayout* sun_layout = sidebar_form::CreateNestedForm(sun_controls_);
    sidebar_form::AddRow(sun_layout, 0, tr("Elevation:"), elevation_slider_);
    sun_layout->addWidget(elevation_display_, 0, 2, Qt::AlignRight);
    sidebar_form::AddRow(sun_layout, 1, tr("Azimuth:"), azimuth_slider_);
    sun_layout->addWidget(azimuth_display_, 1, 2, Qt::AlignRight);

    sidebar_form::FitToColumn(scene_coloring_);
    QGridLayout* layout = sidebar_form::CreateForm(this);
    sidebar_form::AddRow(layout, 0, tr("Lighting:"), sky_);
    sidebar_form::AddRow(layout, 1, {}, light_from_view_point_);
    sidebar_form::AddRow(layout, 2, {}, directional_light_);
    layout->addWidget(sun_controls_, 3, sidebar_form::kLabelColumn, 1, 2);
    sidebar_form::AddRow(layout, 4, tr("Rendering:"), scene_coloring_);
    sidebar_form::AddRow(layout, 5, {}, show_occluded_detections_);
    sidebar_form::AddRow(layout, 6, {}, show_bounding_boxes_);

    SetOptions(visualization::LightingOptions {});

    connect(light_source_, &QButtonGroup::buttonToggled, this, [this](QAbstractButton* /*button*/, const bool checked) {
        // Each change toggles two buttons; report it once.
        if (checked) {
            EmitOptions();
        }
    });
    connect(elevation_slider_, &QSlider::valueChanged, this, &LightingPanel::EmitOptions);
    connect(azimuth_slider_, &QSlider::valueChanged, this, &LightingPanel::EmitOptions);
    connect(scene_coloring_, &QComboBox::currentIndexChanged, this, [this](const int index) {
        // Only user choices arrive here; programmatic changes are blocked.
        if (index >= 0) {
            scene_coloring_choice_ = static_cast<visualization::SceneColoring>(index);
            EmitOptions();
        }
    });
    connect(show_occluded_detections_, &QCheckBox::toggled, this, &LightingPanel::ShowOccludedDetectionsChanged);
    connect(show_bounding_boxes_, &QCheckBox::toggled, this, &LightingPanel::ShowBoundingBoxesChanged);
}

void LightingPanel::SetOpenMaterialColoringsAvailable(const bool available) {
    if (available == OpenMaterialColoringsAvailable()) {
        return;
    }
    {
        const QSignalBlocker block(scene_coloring_);
        if (available) {
            for (auto index = static_cast<std::size_t>(kColoringsWithoutOpenMaterial); index < kColoringEntries.size(); ++index) {
                scene_coloring_->addItem(tr(kColoringEntries.at(index).label));
            }
        } else {
            while (scene_coloring_->count() > kColoringsWithoutOpenMaterial) {
                scene_coloring_->removeItem(scene_coloring_->count() - 1);
            }
        }
        ShowColoringChoice();
    }
    // The choice stays, but what is rendered changes with an OpenMATERIAL 3D choice (see RenderedOptions()).
    if (IsOpenMaterial(scene_coloring_choice_)) {
        EmitOptions();
    }
}

bool LightingPanel::OpenMaterialColoringsAvailable() const { return scene_coloring_->count() > kColoringsWithoutOpenMaterial; }

bool LightingPanel::ShowBoundingBoxes() const { return show_bounding_boxes_->isChecked(); }

void LightingPanel::SetShowBoundingBoxes(const bool show) {
    const QSignalBlocker block(show_bounding_boxes_);
    show_bounding_boxes_->setChecked(show);
}

bool LightingPanel::ShowOccludedDetections() const { return show_occluded_detections_->isChecked(); }

void LightingPanel::SetShowOccludedDetections(const bool show) {
    const QSignalBlocker block(show_occluded_detections_);
    show_occluded_detections_->setChecked(show);
}

visualization::LightingOptions LightingPanel::Options() const {
    visualization::LightingOptions options;
    if (light_from_view_point_->isChecked()) {
        options.mode = visualization::LightingMode::kLightFromViewPoint;
    } else if (directional_light_->isChecked()) {
        options.mode = visualization::LightingMode::kDirectionalLight;
    } else {
        options.mode = visualization::LightingMode::kSky;
    }
    options.sun_elevation_degrees = static_cast<float>(elevation_slider_->value());
    options.sun_azimuth_degrees = static_cast<float>(azimuth_slider_->value());
    options.scene_coloring = scene_coloring_choice_;
    return options;
}

visualization::LightingOptions LightingPanel::RenderedOptions() const {
    visualization::LightingOptions options = Options();
    if (IsOpenMaterial(options.scene_coloring) && !OpenMaterialColoringsAvailable()) {
        options.scene_coloring = visualization::SceneColoring::kDefault;
    }
    return options;
}

void LightingPanel::SetOptions(const visualization::LightingOptions& options) {
    const QSignalBlocker block_light_source(light_source_);
    const QSignalBlocker block_elevation(elevation_slider_);
    const QSignalBlocker block_azimuth(azimuth_slider_);
    const QSignalBlocker block_coloring(scene_coloring_);
    switch (options.mode) {
        case visualization::LightingMode::kLightFromViewPoint:
            light_from_view_point_->setChecked(true);
            break;
        case visualization::LightingMode::kDirectionalLight:
            directional_light_->setChecked(true);
            break;
        case visualization::LightingMode::kSky:
        default:
            sky_->setChecked(true);
            break;
    }
    elevation_slider_->setValue(SliderValue(options.sun_elevation_degrees));
    azimuth_slider_->setValue(SliderValue(options.sun_azimuth_degrees));
    scene_coloring_choice_ = options.scene_coloring;
    ShowColoringChoice();
    UpdateSunControls();
}

void LightingPanel::ShowColoringChoice() {
    // A choice that is not offered (OpenMATERIAL 3D without trace) shows as "Default". Callers block the signals.
    const int coloring = static_cast<int>(scene_coloring_choice_);
    scene_coloring_->setCurrentIndex(coloring < scene_coloring_->count() ? coloring : static_cast<int>(visualization::SceneColoring::kDefault));
}

void LightingPanel::UpdateSunControls() {
    sun_controls_->setVisible(directional_light_->isChecked());
    elevation_display_->setText(DegreesText(elevation_slider_->value()));
    azimuth_display_->setText(DegreesText(azimuth_slider_->value()));
}

void LightingPanel::EmitOptions() {
    UpdateSunControls();
    emit OptionsChanged(Options());
}

}  // namespace vecosim::gui
