// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/cameras_panel.h"

#include <iterator>

#include <QVBoxLayout>

#include "gui/camera_section.h"

namespace vecosim::gui {

CamerasPanel::CamerasPanel(QWidget* parent) : QWidget(parent), sections_layout_(new QVBoxLayout(this)) { sections_layout_->setContentsMargins(0, 0, 0, 0); }

void CamerasPanel::Reset() {
    const bool image_shown = !ShownCameras().empty();
    for (auto& [id, section] : sections_) {
        sections_layout_->removeWidget(section);
        delete section;  // NOLINT(cppcoreguidelines-owning-memory): child widget owned by this panel through Qt
    }
    sections_.clear();
    if (image_shown) {
        emit ShownCamerasChanged();
    }
}

void CamerasPanel::ShowCameras(const std::vector<std::uint64_t>& sensor_ids) { ShowCameras({}, sensor_ids); }

void CamerasPanel::ShowCameras(const std::string& stream, const std::vector<std::uint64_t>& sensor_ids) {
    for (const std::uint64_t sensor_id : sensor_ids) {
        const visualization::CameraId id {stream, sensor_id};
        if (sections_.count(id) != 0) {
            continue;
        }
        auto* section = new CameraSection(id, this);
        connect(section, &CameraSection::ShowImageChanged, this, &CamerasPanel::ShownCamerasChanged);
        const auto position = sections_.emplace(id, section).first;
        sections_layout_->insertWidget(static_cast<int>(std::distance(sections_.begin(), position)), section);
    }
}

std::vector<std::uint64_t> CamerasPanel::ShownCameras() const {
    std::vector<std::uint64_t> shown;
    for (const auto& [id, section] : sections_) {
        if (section->IsImageShown()) {
            shown.push_back(id.sensor_id);
        }
    }
    return shown;
}

std::vector<visualization::CameraId> CamerasPanel::ShownCameraIds() const {
    std::vector<visualization::CameraId> shown;
    for (const auto& [id, section] : sections_) {
        if (section->IsImageShown()) {
            shown.push_back(id);
        }
    }
    return shown;
}

void CamerasPanel::HideAllImages() {
    for (auto& [id, section] : sections_) {
        section->SetImageShown(false);
    }
}

std::vector<CameraSection*> CamerasPanel::Sections() const {
    std::vector<CameraSection*> sections;
    sections.reserve(sections_.size());
    for (const auto& [id, section] : sections_) {
        sections.push_back(section);
    }
    return sections;
}

}  // namespace vecosim::gui
