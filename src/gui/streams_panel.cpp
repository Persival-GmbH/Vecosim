// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/streams_panel.h"

#include <cmath>
#include <string_view>

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QVariant>
#include <QVBoxLayout>

#include "gui/collapsible_section.h"
#include "gui/sidebar_form.h"

namespace vecosim::gui {

namespace {

constexpr double kNanosecondsPerMillisecond = 1e6;

}  // namespace

StreamsPanel::StreamsPanel(QWidget* parent) : QWidget(parent), section_(new CollapsibleSection(tr("Streams"), this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(section_);
    auto* content_layout = new QVBoxLayout(section_->Content());
    content_layout->setContentsMargins(0, 0, 0, 0);
    section_->SetExpanded(true);
    hide();
}

void StreamsPanel::SetStreams(const std::vector<data::StreamInfo>& streams, const std::optional<data::StreamId> ground_truth) {
    Clear();
    rows_widget_ = new QWidget(section_->Content());
    section_->Content()->layout()->addWidget(rows_widget_);
    // One form with the other sections of the left menu: the ground-truth choice, then one row per stream.
    QGridLayout* form = sidebar_form::CreateForm(rows_widget_);
    ground_truth_box_ = new QComboBox(rows_widget_);
    ground_truth_box_->setObjectName(QStringLiteral("ground_truth_stream"));
    ground_truth_box_->setToolTip(tr("The stream whose ground truth is the 3D scene; its host vehicle carries the sensors of all streams"));
    ground_truth_box_->setAccessibleName(tr("Ground truth"));
    // The 3D view keeps the keyboard focus for the movement keys.
    ground_truth_box_->setFocusPolicy(Qt::NoFocus);
    sidebar_form::FitToColumn(ground_truth_box_);
    sidebar_form::AddRow(form, 0, tr("Ground truth:"), ground_truth_box_);
    for (const auto& stream : streams) {
        const int row_index = static_cast<int>(rows_.size());
        const QString name = QString::fromStdString(stream.name);
        const std::string_view type = osi::ToString(stream.type);
        ground_truth_box_->addItem(name, QVariant::fromValue<qulonglong>(stream.id));
        ground_truth_box_->setItemData(row_index, QStringLiteral("%1 (%2)").arg(name, QString::fromUtf8(type.data(), static_cast<int>(type.size()))), Qt::ToolTipRole);
        Row row;
        auto* field = new QWidget(rows_widget_);
        auto* field_layout = new QHBoxLayout(field);
        field_layout->setContentsMargins(0, 0, 0, 0);
        row.visible = new QCheckBox(field);
        // The full name is the tooltip of an elided name; the behavior is explained in the tooltip.
        row.visible->setToolTip(tr("Show/hide the stream %1 (%2).\n\n"
                                   "Hiding the ground-truth stream hides its 3D scene: objects, road, lanes and environment, and its overlays. "
                                   "The other streams stay drawn, and their sensors stay on the host vehicle of the ground truth.")
                                    .arg(name, QString::fromUtf8(type.data(), static_cast<int>(type.size()))));
        sidebar_form::SetElidedText(row.visible, name);
        row.visible->setChecked(stream.visible);
        row.visible->setAccessibleName(tr("Show %1").arg(name));
        row.visible->setFocusPolicy(Qt::NoFocus);
        row.age = new QLabel(AgeText(std::nullopt), field);
        row.age->setToolTip(tr("Age of the shown message relative to the ground truth"));
        field_layout->addWidget(row.visible, 1);
        field_layout->addWidget(row.age);
        sidebar_form::AddRow(form, row_index + 1, row_index == 0 ? tr("Show:") : QString(), field);
        const data::StreamId id = stream.id;
        connect(row.visible, &QCheckBox::toggled, this, [this, id](const bool checked) { emit VisibilityChanged(id, checked); });
        rows_.emplace(id, row);
    }
    const int current = ground_truth ? ground_truth_box_->findData(QVariant::fromValue<qulonglong>(*ground_truth)) : -1;
    ground_truth_box_->setCurrentIndex(current);
    connect(ground_truth_box_, &QComboBox::activated, this, [this](const int index) {
        if (index >= 0) {
            emit GroundTruthChosen(ground_truth_box_->itemData(index).toULongLong());
        }
    });
    setVisible(streams.size() > 1);
}

void StreamsPanel::Clear() {
    rows_.clear();
    ground_truth_box_ = nullptr;
    delete rows_widget_;  // NOLINT(cppcoreguidelines-owning-memory): child widget owned by this panel through Qt
    rows_widget_ = nullptr;
    hide();
}

void StreamsPanel::SetAges(const std::map<data::StreamId, std::optional<std::int64_t>>& ages) {
    for (auto& [id, row] : rows_) {
        const auto age = ages.find(id);
        row.age->setText(AgeText(age != ages.end() ? age->second : std::nullopt));
    }
}

QString StreamsPanel::AgeText(const std::optional<std::int64_t> age) {
    if (!age) {
        return tr("no data yet");
    }
    const long long milliseconds = std::llround(static_cast<double>(*age) / kNanosecondsPerMillisecond);
    return milliseconds < 0 ? tr("%1 ms").arg(milliseconds) : tr("+%1 ms").arg(milliseconds);
}

std::optional<data::StreamId> StreamsPanel::ChosenGroundTruth() const {
    if (ground_truth_box_ == nullptr || ground_truth_box_->currentIndex() < 0) {
        return std::nullopt;
    }
    // The box's data are the stream IDs, see SetStreams().
    return static_cast<data::StreamId>(ground_truth_box_->currentData().toULongLong());
}

void StreamsPanel::ChooseGroundTruth(const data::StreamId id) {
    if (ground_truth_box_ == nullptr) {
        return;
    }
    const int index = ground_truth_box_->findData(QVariant::fromValue<qulonglong>(id));
    if (index >= 0 && index != ground_truth_box_->currentIndex()) {
        ground_truth_box_->setCurrentIndex(index);
        emit GroundTruthChosen(id);
    }
}

QCheckBox* StreamsPanel::VisibilityBox(const data::StreamId id) const {
    const auto it = rows_.find(id);
    return it != rows_.end() ? it->second.visible : nullptr;
}

QLabel* StreamsPanel::AgeLabel(const data::StreamId id) const {
    const auto it = rows_.find(id);
    return it != rows_.end() ? it->second.age : nullptr;
}

}  // namespace vecosim::gui
