// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/view_options_panel.h"

#include <algorithm>
#include <cmath>

#include <QButtonGroup>
#include <QComboBox>
#include <QEvent>
#include <QGridLayout>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>

#include "gui/sidebar_form.h"

namespace vecosim::gui {

namespace {

/// The slider shows the speed in percent.
constexpr int kSpeedSliderMaximum = 100;
constexpr int kSpeedSliderMinimum = 1;
constexpr int kSpeedTickInterval = 20;

// A view mode button; the text is plain, without the "&&" that QAbstractButton::setText() needs for a literal "&".
QRadioButton* ModeButton(QWidget* parent, const QString& text, const QString& tool_tip) {
    auto* button = new QRadioButton(QString(text).replace(QLatin1Char('&'), QStringLiteral("&&")), parent);
    button->setToolTip(tool_tip);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

int SliderValue(const float speed) { return std::clamp(static_cast<int>(std::lround(speed * static_cast<float>(kSpeedSliderMaximum))), kSpeedSliderMinimum, kSpeedSliderMaximum); }

}  // namespace

ViewOptionsPanel::ViewOptionsPanel(QWidget* parent)
    : QWidget(parent),
      first_person_(ModeButton(this, tr("First person"),
                               tr("Move freely around\n\n"
                                  "Controls:\n"
                                  "- W, A, S, D keys: Move horizontally\n"
                                  "- E key: Move up\n"
                                  "- Q key: Move down"))),
      pan_and_rotate_(ModeButton(this, tr("Pan & rotate"),
                                 tr("Move a temporarily fixed point and rotate around it\n\n"
                                    "Controls:\n"
                                    "- Alt + Left mouse button: Zoom in and out\n"
                                    "- Ctrl + Left mouse button: Move around"))),
      track_object_(ModeButton(this, tr("Track object"), tr("Automatically follows the selected object"))),
      modes_(new QButtonGroup(this)),
      tracking_controls_(new QWidget(this)),
      tracked_object_(new QComboBox(tracking_controls_)),
      speed_(new QSlider(Qt::Horizontal, this)) {
    modes_->addButton(first_person_, static_cast<int>(scene::CameraMode::kFirstPerson));
    modes_->addButton(pan_and_rotate_, static_cast<int>(scene::CameraMode::kPanAndRotate));
    modes_->addButton(track_object_, static_cast<int>(scene::CameraMode::kTrackObject));

    tracked_object_->setToolTip(tr("Choose the moving object\nyou want to track"));
    tracked_object_->setFocusPolicy(Qt::NoFocus);
    sidebar_form::FitToColumn(tracked_object_);
    tracked_object_->installEventFilter(this);

    // The tracked object belongs to Track Object and is shown with it, in line with the other fields.
    sidebar_form::AddRow(sidebar_form::CreateNestedForm(tracking_controls_), 0, tr("ID:"), tracked_object_);

    auto* reset = new QPushButton(tr("Reset"), this);
    reset->setToolTip(tr("Reset the view to the default position"));
    reset->setFocusPolicy(Qt::NoFocus);

    speed_->setRange(kSpeedSliderMinimum, kSpeedSliderMaximum);
    speed_->setTickInterval(kSpeedTickInterval);
    speed_->setTickPosition(QSlider::TicksBelow);
    speed_->setToolTip(
        tr("Change the view movement speed\n\n"
           "Affects sensitivity of:\n"
           "- Zooming\n"
           "- First-person movement"));
    speed_->setAccessibleName(tr("Moving speed"));
    speed_->setFocusPolicy(Qt::NoFocus);
    speed_->installEventFilter(this);

    QGridLayout* layout = sidebar_form::CreateForm(this);
    sidebar_form::AddRow(layout, 0, tr("View mode:"), first_person_);
    sidebar_form::AddRow(layout, 1, {}, pan_and_rotate_);
    sidebar_form::AddRow(layout, 2, {}, track_object_);
    layout->addWidget(tracking_controls_, 3, sidebar_form::kLabelColumn, 1, 2);
    layout->addWidget(reset, 4, sidebar_form::kFieldColumn, Qt::AlignLeft);
    sidebar_form::AddRow(layout, 5, tr("Moving speed:"), speed_);

    SetSettings(scene::CameraSettings {});

    connect(modes_, &QButtonGroup::idToggled, this, [this](const int /*id*/, const bool checked) {
        // Each change toggles two buttons; report it once.
        if (checked) {
            UpdateTrackingControls();
            emit ModeChanged(Mode());
        }
    });
    connect(tracked_object_, &QComboBox::activated, this, [this](const int index) {
        if (index >= 0) {
            emit TrackedObjectChanged(tracked_object_->itemData(index).toULongLong());
        }
    });
    connect(reset, &QPushButton::clicked, this, &ViewOptionsPanel::ResetRequested);
    connect(speed_, &QSlider::valueChanged, this, [this](const int value) { emit SpeedChanged(static_cast<float>(value) / static_cast<float>(kSpeedSliderMaximum)); });
}

scene::CameraSettings ViewOptionsPanel::Settings() const {
    scene::CameraSettings settings;
    settings.mode = Mode();
    settings.speed = static_cast<float>(speed_->value()) / static_cast<float>(kSpeedSliderMaximum);
    return settings;
}

void ViewOptionsPanel::SetSettings(const scene::CameraSettings& settings) {
    {
        const QSignalBlocker block_modes(modes_);
        const QSignalBlocker block_speed(speed_);
        modes_->button(static_cast<int>(settings.mode))->setChecked(true);
        speed_->setValue(SliderValue(settings.speed));
    }
    UpdateTrackingControls();
}

void ViewOptionsPanel::SetTrackingTargets(const std::vector<scene::TrackingTarget>& targets, const std::optional<std::uint64_t> tracked) {
    const QSignalBlocker block(tracked_object_);
    if (static_cast<std::size_t>(tracked_object_->count()) == targets.size()) {
        // Usually only the marks change during playback: update the entries in place, so an open list stays usable.
        for (int index = 0; index < tracked_object_->count(); ++index) {
            const auto& target = targets.at(static_cast<std::size_t>(index));
            tracked_object_->setItemText(index, QString::fromStdString(scene::TrackingTargetLabel(target)));
            tracked_object_->setItemData(index, QVariant::fromValue<qulonglong>(target.id));
        }
    } else {
        tracked_object_->clear();
        for (const auto& target : targets) {
            tracked_object_->addItem(QString::fromStdString(scene::TrackingTargetLabel(target)), QVariant::fromValue<qulonglong>(target.id));
        }
    }
    tracked_object_->setCurrentIndex(tracked ? tracked_object_->findData(QVariant::fromValue<qulonglong>(*tracked)) : -1);
}

bool ViewOptionsPanel::eventFilter(QObject* watched, QEvent* event) {
    // The wheel must not change the speed or the tracked object by accident; ignored, it scrolls the menu instead.
    if (event->type() == QEvent::Wheel && (watched == speed_ || watched == tracked_object_)) {
        event->ignore();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

scene::CameraMode ViewOptionsPanel::Mode() const { return static_cast<scene::CameraMode>(std::max(modes_->checkedId(), 0)); }

void ViewOptionsPanel::UpdateTrackingControls() { tracking_controls_->setVisible(track_object_->isChecked()); }

}  // namespace vecosim::gui
