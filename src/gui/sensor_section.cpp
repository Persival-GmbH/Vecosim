// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/sensor_section.h"

#include <cmath>
#include <initializer_list>
#include <optional>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>

#include "gui/settings_store.h"
#include "gui/sidebar_form.h"

namespace vecosim::gui {

namespace {

using visualization::PointChannel;
using visualization::PointShape;

constexpr int kSizeDecimals = 1;
constexpr double kSizeStep = 1.0;

QLineEdit* RangeEdit(QWidget* parent, const QString& tool_tip) {
    auto* edit = new QLineEdit(parent);
    edit->setPlaceholderText(QObject::tr("auto"));
    edit->setAlignment(Qt::AlignCenter);
    edit->setToolTip(tool_tip);
    return edit;
}

QString RangeText(const std::optional<double>& value) { return value ? QLocale().toString(*value, 'g', QLocale::FloatingPointShortest) : QString(); }

/// Parses a bound: empty is auto (no value); text that is no number gives no result.
std::optional<std::optional<double>> ParseBound(const QString& text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return std::optional<double>();
    }
    bool ok = false;
    double value = QLocale().toDouble(trimmed, &ok);
    if (!ok) {
        value = QLocale::c().toDouble(trimmed, &ok);
    }
    if (!ok || !std::isfinite(value)) {
        return std::nullopt;
    }
    return std::optional<double>(value);
}

}  // namespace

SensorSection::SensorSection(const visualization::PointCloudId& id, const visualization::PointCloudStyle& style, QWidget* parent)
    : CollapsibleSection(QString::fromStdString(visualization::SectionTitle(id)), parent),
      id_(id),
      style_(style),
      visible_(new QCheckBox(visualization::IsDetection(id.kind) ? tr("Show detections") : tr("Show reflections"), Content())),
      channel_(new QComboBox(Content())),
      color_label_(sidebar_form::Label(tr("Color:"), Content())),
      color_button_(new QPushButton(tr("Set Color"), Content())),
      range_label_(sidebar_form::Label(tr("Value range:"), Content())),
      range_field_(new QWidget(Content())),
      range_minimum_(RangeEdit(range_field_, tr("Minimum of the color range; empty to set it automatically"))),
      range_dash_(new QLabel(QStringLiteral("-"), range_field_)),
      range_maximum_(RangeEdit(range_field_, tr("Maximum of the color range; empty to set it automatically"))),
      size_(new QDoubleSpinBox(Content())),
      shape_(new QComboBox(Content())) {
    const bool detections = visualization::IsDetection(id.kind);
    visible_->setToolTip(detections ? tr("Show/hide the detections of this sensor") : tr("Show/hide the reflections of this sensor"));
    for (const PointChannel channel : visualization::ChannelsOf(id.kind)) {
        channel_->addItem(tr(visualization::ChannelName(channel).c_str()), static_cast<int>(channel));
    }
    channel_->setToolTip(tr("Choose a coloring mode"));
    color_button_->setToolTip(detections ? tr("Choose a solid color for the detections") : tr("Choose a solid color for the reflections"));
    range_dash_->setAlignment(Qt::AlignCenter);
    size_->setRange(visualization::kMinimumPointSize, visualization::kMaximumPointSize);
    size_->setDecimals(kSizeDecimals);
    size_->setSingleStep(kSizeStep);
    size_->setToolTip(detections ? tr("Size of the detections in pixels") : tr("Size of the reflections in pixels"));
    for (int shape = 0; shape <= static_cast<int>(visualization::kLastPointShape); ++shape) {
        shape_->addItem(tr(visualization::ShapeName(static_cast<PointShape>(shape)).c_str()), shape);
    }
    shape_->setToolTip(detections ? tr("Shape in which the detections are drawn") : tr("Shape in which the reflections are drawn"));
    // The 3D view keeps the keyboard focus for the movement keys; only the text fields take it.
    for (QWidget* widget : std::initializer_list<QWidget*> {visible_, channel_, color_button_, shape_}) {
        widget->setFocusPolicy(Qt::NoFocus);
    }

    // One form with the other sections of the left menu: labels in the shared label column, fields beside them.
    sidebar_form::FitToColumn(channel_);
    sidebar_form::FitToColumn(shape_);
    auto* range_layout = new QHBoxLayout(range_field_);
    range_layout->setContentsMargins(0, 0, 0, 0);
    range_layout->addWidget(range_minimum_, 1);
    range_layout->addWidget(range_dash_);
    range_layout->addWidget(range_maximum_, 1);
    QGridLayout* layout = sidebar_form::CreateForm(Content());
    sidebar_form::AddRow(layout, 0, tr("Enable:"), visible_);
    sidebar_form::AddRow(layout, 1, tr("Color channel:"), channel_);
    layout->addWidget(color_label_, 2, sidebar_form::kLabelColumn);
    layout->addWidget(color_button_, 2, sidebar_form::kFieldColumn, Qt::AlignLeft);
    layout->addWidget(range_label_, 3, sidebar_form::kLabelColumn);
    layout->addWidget(range_field_, 3, sidebar_form::kFieldColumn);
    sidebar_form::AddRow(layout, 4, tr("Size:"), size_);
    sidebar_form::AddRow(layout, 5, tr("Shape:"), shape_);

    SetStyle(style);

    connect(visible_, &QCheckBox::toggled, this, [this](const bool checked) {
        style_.visible = checked;
        EmitStyle();
    });
    connect(channel_, &QComboBox::currentIndexChanged, this, [this](const int index) {
        if (index < 0) {
            return;
        }
        style_.channel = static_cast<PointChannel>(channel_->itemData(index).toInt());
        ShowStyle();
        EmitStyle();
    });
    connect(color_button_, &QPushButton::clicked, this, &SensorSection::ChooseColor);
    connect(range_minimum_, &QLineEdit::editingFinished, this, [this] { ApplyRange(true); });
    connect(range_maximum_, &QLineEdit::editingFinished, this, [this] { ApplyRange(false); });
    connect(size_, &QDoubleSpinBox::valueChanged, this, [this](const double value) {
        style_.size_pixels = static_cast<float>(value);
        EmitStyle();
    });
    connect(shape_, &QComboBox::currentIndexChanged, this, [this](const int index) {
        if (index < 0) {
            return;
        }
        style_.shape = static_cast<PointShape>(shape_->itemData(index).toInt());
        EmitStyle();
    });
}

void SensorSection::SetStyle(const visualization::PointCloudStyle& style) {
    style_ = style;
    if (!visualization::HasChannel(id_.kind, style_.channel)) {
        style_.channel = visualization::DefaultChannel(id_.kind);
    }
    ShowStyle();
}

void SensorSection::SetSolidColor(const QColor& color) {
    if (!color.isValid()) {
        return;
    }
    style_.color = FromQColor(color);
    EmitStyle();
}

void SensorSection::ShowStyle() {
    const QSignalBlocker block_visible(visible_);
    const QSignalBlocker block_channel(channel_);
    const QSignalBlocker block_size(size_);
    const QSignalBlocker block_shape(shape_);
    visible_->setChecked(style_.visible);
    channel_->setCurrentIndex(channel_->findData(static_cast<int>(style_.channel)));
    size_->setValue(style_.size_pixels);
    shape_->setCurrentIndex(shape_->findData(static_cast<int>(style_.shape)));
    const visualization::RangeSetting range = style_.RangeOf(style_.channel);
    range_minimum_->setText(RangeText(range.minimum));
    range_maximum_->setText(RangeText(range.maximum));
    UpdateRows();
}

void SensorSection::UpdateRows() {
    const bool solid = style_.channel == PointChannel::kSensorId;
    const bool ranged = visualization::UsesValueRange(style_.channel);
    color_label_->setVisible(solid);
    color_button_->setVisible(solid);
    range_label_->setVisible(ranged);
    range_field_->setVisible(ranged);
}

void SensorSection::ApplyRange(const bool minimum_edited) {
    const auto minimum = ParseBound(range_minimum_->text());
    const auto maximum = ParseBound(range_maximum_->text());
    if (!minimum || !maximum) {
        ShowStyle();  // text that is no number is replaced by the last valid value
        return;
    }
    visualization::RangeSetting range {*minimum, *maximum};
    // Entering a bound beyond the other one pushes the other one along.
    if (range.minimum && range.maximum && *range.minimum > *range.maximum) {
        if (minimum_edited) {
            range.maximum = range.minimum;
        } else {
            range.minimum = range.maximum;
        }
    }
    if (range == style_.RangeOf(style_.channel)) {
        ShowStyle();
        return;
    }
    if (range == visualization::RangeSetting {}) {
        style_.ranges.erase(style_.channel);
    } else {
        style_.ranges[style_.channel] = range;
    }
    ShowStyle();
    EmitStyle();
}

void SensorSection::ChooseColor() {
    // The native color dialog of the platform.
    SetSolidColor(QColorDialog::getColor(ToQColor(style_.color), this, tr("Select Color")));
}

void SensorSection::EmitStyle() { emit StyleChanged(id_, style_); }

}  // namespace vecosim::gui
