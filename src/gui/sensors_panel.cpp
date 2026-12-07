// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/sensors_panel.h"

#include <iterator>
#include <utility>

#include <QHBoxLayout>
#include <QLabel>
#include <QStyle>
#include <QVBoxLayout>

#include "gui/collapsible_section.h"
#include "gui/sensor_section.h"

namespace vecosim::gui {

namespace {

constexpr int kMessageIconSize = 20;

}  // namespace

SensorsPanel::SensorsPanel(QWidget* parent) : QWidget(parent), sections_layout_(new QVBoxLayout()), no_sensor_message_(new QWidget(this)) {
    // The information icon of the platform style next to the text.
    auto* icon = new QLabel(no_sensor_message_);
    icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(kMessageIconSize, kMessageIconSize));
    auto* text = new QLabel(tr("Neither camera, lidar nor radar available."), no_sensor_message_);
    text->setWordWrap(true);
    auto* message_layout = new QHBoxLayout(no_sensor_message_);
    message_layout->addWidget(icon);
    message_layout->addWidget(text, 1);
    no_sensor_message_->hide();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    sections_layout_->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(sections_layout_);
    layout->addWidget(no_sensor_message_);
}

void SensorsPanel::SetStyleProvider(StyleProvider provider) { style_provider_ = std::move(provider); }

void SensorsPanel::Reset(const bool sensor_data_expected) {
    for (auto& [id, section] : sections_) {
        delete section;  // NOLINT(cppcoreguidelines-owning-memory): child widget owned by this panel or a group through Qt
    }
    sections_.clear();
    for (auto& [stream, group] : groups_) {
        sections_layout_->removeWidget(group);
        delete group;  // NOLINT(cppcoreguidelines-owning-memory): child widget owned by this panel through Qt
    }
    groups_.clear();
    sensor_data_expected_ = sensor_data_expected;
    frame_seen_ = false;
    other_sensor_output_seen_ = false;
    UpdateMessage();
    emit StylesChanged();
}

void SensorsPanel::ShowSensors(const std::vector<visualization::PointCloudId>& ids, const bool has_other_sensor_output) {
    frame_seen_ = true;
    other_sensor_output_seen_ = other_sensor_output_seen_ || has_other_sensor_output;
    bool added = false;
    for (const auto& id : ids) {
        if (sections_.count(id) != 0) {
            continue;
        }
        const visualization::PointCloudStyle style = style_provider_ ? style_provider_(id) : visualization::DefaultStyle(id.kind);
        CollapsibleSection* group = id.stream.empty() ? nullptr : GroupFor(id.stream);
        auto* section = new SensorSection(id, style, group != nullptr ? group->Content() : this);
        if (group != nullptr) {
            // Nested in the stream's section: the header is indented, the form stays in line with the other sections.
            section->SetHeaderIndent(QWidget::style()->pixelMetric(QStyle::PM_LayoutLeftMargin));
        }
        connect(section, &SensorSection::StyleChanged, this, &SensorsPanel::StyleChanged);
        const auto position = sections_.emplace(id, section).first;
        // The sections of a stream follow each other in the map: the index within the stream is the distance to the
        // first section of the stream.
        const auto first_of_stream = sections_.lower_bound(visualization::PointCloudId {visualization::PointCloudKind::kLidarDetection, 0, id.stream});
        const int index = static_cast<int>(std::distance(first_of_stream, position));
        if (group != nullptr) {
            // GroupFor() gives every group's content a QVBoxLayout.
            if (auto* layout = qobject_cast<QVBoxLayout*>(group->Content()->layout())) {
                layout->insertWidget(index, section);
            }
        } else {
            sections_layout_->insertWidget(index, section);
        }
        added = true;
    }
    UpdateMessage();
    if (added) {
        emit StylesChanged();
    }
}

std::map<visualization::PointCloudId, visualization::PointCloudStyle> SensorsPanel::Styles() const {
    std::map<visualization::PointCloudId, visualization::PointCloudStyle> styles;
    for (const auto& [id, section] : sections_) {
        styles.emplace(id, section->Style());
    }
    return styles;
}

std::vector<SensorSection*> SensorsPanel::Sections() const {
    std::vector<SensorSection*> sections;
    sections.reserve(sections_.size());
    for (const auto& [id, section] : sections_) {
        sections.push_back(section);
    }
    return sections;
}

std::vector<CollapsibleSection*> SensorsPanel::StreamGroups() const {
    std::vector<CollapsibleSection*> groups;
    groups.reserve(groups_.size());
    for (const auto& [stream, group] : groups_) {
        groups.push_back(group);
    }
    return groups;
}

CollapsibleSection* SensorsPanel::GroupFor(const std::string& stream) {
    const auto it = groups_.find(stream);
    if (it != groups_.end()) {
        return it->second;
    }
    auto* group = new CollapsibleSection(QString::fromStdString(stream), this);
    auto* layout = new QVBoxLayout(group->Content());
    // Only the headers of the sensor sections are indented under the stream's header (SetHeaderIndent()).
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    group->SetExpanded(true);
    const auto position = groups_.emplace(stream, group).first;
    // The sections of traces and TCP connections (no stream) come first; groups follow in the order of their streams.
    std::size_t ungrouped = 0;
    for (const auto& [id, section] : sections_) {
        ungrouped += id.stream.empty() ? 1 : 0;
    }
    sections_layout_->insertWidget(static_cast<int>(ungrouped + static_cast<std::size_t>(std::distance(groups_.begin(), position))), group);
    return group;
}

bool SensorsPanel::IsNoSensorMessageShown() const { return !no_sensor_message_->isHidden(); }

void SensorsPanel::UpdateMessage() { no_sensor_message_->setHidden(!sensor_data_expected_ || !frame_seen_ || !sections_.empty() || other_sensor_output_seen_); }

}  // namespace vecosim::gui
