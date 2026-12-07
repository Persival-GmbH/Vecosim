// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/settings_dialog.h"

#include <utility>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

#include "gui/settings_store.h"

namespace vecosim::gui {

namespace {

constexpr int kSwatchSize = 16;
constexpr int kIntensityDecimals = 1;
constexpr int kSidebarPadding = 24;  // room for the frame and the item margins

QIcon ColorSwatch(const glm::vec3& color) {
    QPixmap pixmap(kSwatchSize, kSwatchSize);
    pixmap.fill(ToQColor(color));
    return {pixmap};
}

QPushButton* ColorButton(QWidget* parent, const QString& accessible_name, const QString& tool_tip) {
    auto* button = new QPushButton(parent);
    button->setAccessibleName(accessible_name);
    button->setToolTip(tool_tip);
    return button;
}

QColor AskColor(const QColor& initial, QWidget* parent, const QString& title) { return QColorDialog::getColor(initial, parent, title); }

/// Adds a warning check box with its description indented below it.
void AddWarning(QVBoxLayout* layout, QCheckBox* check_box, const QString& description) {
    auto* text = new QLabel(description, check_box->parentWidget());
    text->setWordWrap(true);
    text->setForegroundRole(QPalette::PlaceholderText);  // secondary text, from the system palette
    // Aligned with the check box text.
    const int indent = check_box->style()->pixelMetric(QStyle::PM_IndicatorWidth) + check_box->style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing);
    text->setContentsMargins(indent, 0, 0, 0);
    layout->addWidget(check_box);
    layout->addWidget(text);
}

}  // namespace

SettingsDialog::SettingsDialog(const visualization::RenderOptions& options, const visualization::WarningOptions& warnings, const int max_samples, QWidget* parent)
    : QDialog(parent),
      options_(options),
      color_picker_(&AskColor),
      light_color_(ColorButton(this, tr("Light Color"), tr("Choose the light color"))),
      light_intensity_(new QDoubleSpinBox(this)),
      background_color_(ColorButton(this, tr("Background Color"), tr("Choose the background color"))),
      sky_(new QComboBox(this)),
      anti_aliasing_(new QComboBox(this)),
      shadows_(new QComboBox(this)),
      invalid_asset_files_(WarningCheckBox(tr("Asset file (.xoma) warnings"), warnings.invalid_asset_files)),
      invalid_material_mapping_files_(WarningCheckBox(tr("MaterialMapping file (.xomm) warnings"), warnings.invalid_material_mapping_files)),
      invalid_material_files_(WarningCheckBox(tr("Material file (.xomp) warnings"), warnings.invalid_material_files)),
      missing_open_material_(WarningCheckBox(tr("Missing or corrupted OpenMATERIAL 3D material"), warnings.missing_open_material)) {
    setWindowTitle(tr("Settings"));

    light_intensity_->setRange(visualization::RenderOptions::kMinimumLightIntensity, visualization::RenderOptions::kMaximumLightIntensity);
    light_intensity_->setSingleStep(1.0);
    light_intensity_->setDecimals(kIntensityDecimals);
    light_intensity_->setKeyboardTracking(false);
    light_intensity_->setToolTip(tr("Set the light intensity"));
    light_intensity_->setValue(options_.light_intensity);
    light_color_->setIcon(ColorSwatch(options_.light_color));
    background_color_->setIcon(ColorSwatch(options_.background_color));

    sky_->addItems({tr("Clear"), tr("Partially Cloudy"), tr("Fully Cloudy")});
    sky_->setCurrentIndex(static_cast<int>(options_.sky));

    // Without a matching level (e.g. more samples than this GPU supports, or the limit is not known yet), the highest
    // level below is shown; the stored value is kept until the user chooses another level.
    for (const int samples : visualization::AntiAliasingLevels(max_samples)) {
        anti_aliasing_->addItem(samples == 0 ? tr("Off") : tr("%1x").arg(samples), samples);
        if (samples <= options_.anti_aliasing_samples) {
            anti_aliasing_->setCurrentIndex(anti_aliasing_->count() - 1);
        }
    }

    shadows_->addItems({tr("Off"), tr("Low"), tr("Medium"), tr("High"), tr("Ultra")});
    shadows_->setCurrentIndex(static_cast<int>(options_.shadows));

    // Sidebar with one entry per page; "General" follows once its features exist.
    auto* sidebar = new QListWidget(this);
    auto* pages = new QStackedWidget(this);
    sidebar->addItem(tr("Visualization"));
    pages->addWidget(CreateVisualizationPage());
    sidebar->addItem(tr("Warnings"));
    pages->addWidget(CreateWarningsPage());
    sidebar->setCurrentRow(0);
    sidebar->setMaximumWidth(sidebar->sizeHintForColumn(0) + 2 * sidebar->frameWidth() + kSidebarPadding);
    connect(sidebar, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* content = new QHBoxLayout;
    content->addWidget(sidebar);
    content->addWidget(pages, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(content, 1);
    layout->addWidget(buttons);

    connect(light_color_, &QPushButton::clicked, this, [this] { ChooseColor(options_.light_color, light_color_); });
    connect(background_color_, &QPushButton::clicked, this, [this] { ChooseColor(options_.background_color, background_color_); });
    connect(light_intensity_, &QDoubleSpinBox::valueChanged, this, &SettingsDialog::EmitOptions);
    connect(sky_, &QComboBox::currentIndexChanged, this, &SettingsDialog::EmitOptions);
    connect(anti_aliasing_, &QComboBox::currentIndexChanged, this, [this] {
        options_.anti_aliasing_samples = anti_aliasing_->currentData().toInt();
        EmitOptions();
    });
    connect(shadows_, &QComboBox::currentIndexChanged, this, &SettingsDialog::EmitOptions);
}

visualization::RenderOptions SettingsDialog::Options() const {
    visualization::RenderOptions options = options_;
    options.light_intensity = static_cast<float>(light_intensity_->value());
    options.sky = static_cast<visualization::Sky>(sky_->currentIndex());
    options.shadows = static_cast<visualization::ShadowQuality>(shadows_->currentIndex());
    return options;
}

visualization::WarningOptions SettingsDialog::Warnings() const {
    visualization::WarningOptions warnings;
    warnings.invalid_asset_files = invalid_asset_files_->isChecked();
    warnings.invalid_material_mapping_files = invalid_material_mapping_files_->isChecked();
    warnings.invalid_material_files = invalid_material_files_->isChecked();
    warnings.missing_open_material = missing_open_material_->isChecked();
    return warnings;
}

void SettingsDialog::SetColorPicker(ColorPicker picker) { color_picker_ = std::move(picker); }

QCheckBox* SettingsDialog::WarningCheckBox(const QString& label, const bool checked) {
    auto* check_box = new QCheckBox(label, this);
    check_box->setChecked(checked);
    connect(check_box, &QCheckBox::toggled, this, [this] { emit WarningOptionsChanged(Warnings()); });
    return check_box;
}

QWidget* SettingsDialog::CreateWarningsPage() {
    auto* page = new QWidget(this);

    // The other warning sections (timestamps, OSI fields, further asset warnings) follow with their features.
    auto* open_material_files = new QGroupBox(tr("OpenMATERIAL 3D files related warnings"), page);
    auto* files_layout = new QVBoxLayout(open_material_files);
    for (auto* check_box : {invalid_asset_files_, invalid_material_mapping_files_, invalid_material_files_}) {
        check_box->setParent(open_material_files);
    }
    AddWarning(files_layout, invalid_asset_files_, tr("The XOMA file could not be opened, parsed, has an invalid schema or OpenMATERIAL 3D version."));
    AddWarning(files_layout, invalid_material_mapping_files_, tr("The XOMM file could not be opened, parsed, has an invalid schema or OpenMATERIAL 3D version."));
    AddWarning(files_layout, invalid_material_files_, tr("The XOMP file could not be opened, parsed, has an invalid schema or OpenMATERIAL 3D version."));

    auto* assets = new QGroupBox(tr("3D asset related warnings"), page);
    auto* assets_layout = new QVBoxLayout(assets);
    missing_open_material_->setParent(assets);
    AddWarning(assets_layout, missing_open_material_,
               tr("When using any OpenMATERIAL 3D rendering mode, at least one asset either lacks an assigned OpenMATERIAL 3D material (displayed with red/black "
                  "tiles), or has a corrupted OpenMATERIAL 3D material assignment (displayed with orange/black tiles)."));

    auto* enable_all = new QPushButton(tr("Enable all"), page);
    auto* disable_all = new QPushButton(tr("Disable all"), page);
    connect(enable_all, &QPushButton::clicked, this, [this] { SetAllWarnings(true); });
    connect(disable_all, &QPushButton::clicked, this, [this] { SetAllWarnings(false); });
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(enable_all);
    buttons->addWidget(disable_all);
    buttons->addStretch(1);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(open_material_files);
    layout->addWidget(assets);
    layout->addLayout(buttons);
    layout->addStretch(1);
    return page;
}

void SettingsDialog::SetAllWarnings(const bool enabled) {
    const visualization::WarningOptions before = Warnings();
    for (auto* check_box : {invalid_asset_files_, invalid_material_mapping_files_, invalid_material_files_, missing_open_material_}) {
        const QSignalBlocker block(check_box);
        check_box->setChecked(enabled);
    }
    if (Warnings() != before) {
        emit WarningOptionsChanged(Warnings());
    }
}

QWidget* SettingsDialog::CreateVisualizationPage() {
    auto* page = new QWidget(this);

    auto* lighting = new QGroupBox(tr("Ambient, Direction and View Point Lighting"), page);
    auto* lighting_layout = new QFormLayout(lighting);
    lighting_layout->addRow(tr("Light Color"), light_color_);
    lighting_layout->addRow(tr("Light Intensity"), light_intensity_);
    lighting_layout->addRow(tr("Background Color"), background_color_);

    auto* sky = new QGroupBox(tr("Sky"), page);
    auto* sky_layout = new QFormLayout(sky);
    sky_layout->addRow(tr("Sky Options"), sky_);

    auto* performance = new QGroupBox(tr("Performance"), page);
    auto* performance_layout = new QFormLayout(performance);
    performance_layout->addRow(tr("Anti-Aliasing"), anti_aliasing_);
    performance_layout->addRow(tr("Shadow"), shadows_);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(lighting);
    layout->addWidget(sky);
    layout->addWidget(performance);
    layout->addStretch(1);
    return page;
}

void SettingsDialog::ChooseColor(glm::vec3& color, QPushButton* button) {
    const QColor chosen = color_picker_(ToQColor(color), this, tr("Choose Color"));
    if (!chosen.isValid()) {
        return;
    }
    color = FromQColor(chosen);
    button->setIcon(ColorSwatch(color));
    EmitOptions();
}

void SettingsDialog::EmitOptions() {
    options_ = Options();
    emit OptionsChanged(options_);
}

}  // namespace vecosim::gui
