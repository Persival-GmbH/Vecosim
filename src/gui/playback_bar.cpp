// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/playback_bar.h"

#include <algorithm>

#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QToolButton>

#include "gui/media_icons.h"

namespace vecosim::gui {

namespace {
constexpr double kNanosecondsPerSecond = 1e9;
constexpr int kTimeDecimals = 3;
// Resolution of the timeline in live mode.
constexpr int kProgressSteps = 1000;
constexpr int kFactorDecimals = 2;

// A tool tip with the shortcut in the platform's notation, e.g. "Play (Space)".
QString WithShortcut(const QString& text, const QAction* action) { return QStringLiteral("%1 (%2)").arg(text, action->shortcut().toString(QKeySequence::NativeText)); }

QAction* CreateAction(QWidget* parent, const QString& name, const QKeySequence& shortcut) {
    auto* action = new QAction(parent);
    action->setObjectName(name);
    action->setShortcut(shortcut);
    // Space and the arrow keys keep their meaning in the other controls of the window (see the class comment).
    action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    parent->addAction(action);
    return action;
}

}  // namespace

PlaybackBar::PlaybackBar(QWidget* parent)
    : QWidget(parent),
      previous_action_(CreateAction(this, QStringLiteral("previous_action"), QKeySequence(Qt::Key_Left))),
      play_pause_action_(CreateAction(this, QStringLiteral("play_pause_action"), QKeySequence(Qt::Key_Space))),
      next_action_(CreateAction(this, QStringLiteral("next_action"), QKeySequence(Qt::Key_Right))),
      stop_action_(CreateAction(this, QStringLiteral("stop_action"), QKeySequence(Qt::SHIFT | Qt::Key_Space))),
      previous_button_(new QToolButton(this)),
      play_pause_button_(new QToolButton(this)),
      next_button_(new QToolButton(this)),
      stop_button_(new QToolButton(this)),
      pacing_box_(new QComboBox(this)),
      slider_(new QSlider(Qt::Horizontal, this)),
      time_label_(new QLabel(this)) {
    previous_action_->setIcon(MediaControlIcon(MediaIcon::kPreviousFrame, *style()));
    previous_action_->setText(tr("Pre&vious Frame"));
    previous_action_->setToolTip(WithShortcut(tr("Previous frame"), previous_action_));
    next_action_->setIcon(MediaControlIcon(MediaIcon::kNextFrame, *style()));
    next_action_->setText(tr("&Next Frame"));
    next_action_->setToolTip(WithShortcut(tr("Next frame"), next_action_));
    stop_action_->setIcon(MediaControlIcon(MediaIcon::kStop, *style()));
    stop_action_->setText(tr("&Stop"));
    stop_action_->setToolTip(WithShortcut(tr("Stop"), stop_action_));
    stop_action_->setEnabled(false);
    previous_button_->setDefaultAction(previous_action_);
    play_pause_button_->setDefaultAction(play_pause_action_);
    next_button_->setDefaultAction(next_action_);
    stop_button_->setDefaultAction(stop_action_);
    stop_button_->hide();
    pacing_box_->addItem(tr("Real time"), static_cast<int>(cosim::PacingMode::kRealTimeLimited));
    pacing_box_->addItem(tr("Unlimited"), static_cast<int>(cosim::PacingMode::kUnlimited));
    pacing_box_->setToolTip(tr("Pacing: Real time runs the simulation at most as fast as real time; Unlimited runs it as fast as possible"));
    pacing_box_->setAccessibleName(tr("Pacing"));
    // Clicking the box leaves the keyboard focus where it was, e.g. in the 3D view with its movement keys.
    pacing_box_->setFocusPolicy(Qt::TabFocus);
    pacing_box_->hide();
    slider_->setAccessibleName(tr("Timeline"));
    previous_button_->setObjectName(QStringLiteral("previous"));
    play_pause_button_->setObjectName(QStringLiteral("play_pause"));
    next_button_->setObjectName(QStringLiteral("next"));
    stop_button_->setObjectName(QStringLiteral("stop"));
    pacing_box_->setObjectName(QStringLiteral("pacing"));

    auto* layout = new QHBoxLayout(this);
    layout->addWidget(previous_button_);
    layout->addWidget(play_pause_button_);
    layout->addWidget(next_button_);
    layout->addWidget(stop_button_);
    layout->addWidget(slider_, 1);
    layout->addWidget(time_label_);
    layout->addWidget(pacing_box_);

    connect(previous_action_, &QAction::triggered, this, &PlaybackBar::PreviousRequested);
    connect(play_pause_action_, &QAction::triggered, this, &PlaybackBar::PlayPauseRequested);
    connect(next_action_, &QAction::triggered, this, &PlaybackBar::NextRequested);
    connect(stop_action_, &QAction::triggered, this, &PlaybackBar::StopRequested);
    connect(slider_, &QSlider::valueChanged, this, &PlaybackBar::SeekRequested);
    connect(pacing_box_, &QComboBox::activated, this, [this] { emit PacingRequested(Pacing()); });

    SetFrameCount(0);
}

void PlaybackBar::SetFrameCount(const int frame_count) {
    const QSignalBlocker blocker(slider_);
    slider_->setRange(0, frame_count > 0 ? frame_count - 1 : 0);
    slider_->setValue(0);
    setEnabled(frame_count > 0);
    SetTraceActionsEnabled(frame_count > 0);
    SetPlaying(false);
    SetPosition(0, 0, 0);
}

void PlaybackBar::SetPosition(const int frame, const std::int64_t time, const std::int64_t duration) {
    const QSignalBlocker blocker(slider_);
    slider_->setValue(frame);
    time_label_->setText(QStringLiteral("%1 / %2").arg(FormatTime(time), FormatTime(duration)));
}

void PlaybackBar::SetPlaying(const bool playing) {
    play_pause_action_->setIcon(MediaControlIcon(playing ? MediaIcon::kPause : MediaIcon::kPlay, *style()));
    play_pause_action_->setText(playing ? tr("&Pause") : tr("&Play"));
    play_pause_action_->setToolTip(WithShortcut(playing ? tr("Pause") : tr("Play"), play_pause_action_));
}

void PlaybackBar::SetTraceActionsEnabled(const bool enabled) {
    previous_action_->setEnabled(enabled);
    play_pause_action_->setEnabled(enabled);
    next_action_->setEnabled(enabled);
    stop_action_->setEnabled(false);
}

void PlaybackBar::SetLiveMode(const bool live) {
    live_ = live;
    stop_button_->setVisible(live);
    pacing_box_->setVisible(live);
    slider_->setEnabled(!live);
    slider_->setVisible(true);
    if (live) {
        const QSignalBlocker blocker(slider_);
        slider_->setRange(0, kProgressSteps);
        slider_->setValue(0);
        setEnabled(true);
        previous_action_->setEnabled(false);
        previous_action_->setToolTip(tr("Previous frame (not available in a live run)"));
        next_action_->setToolTip(WithShortcut(tr("Step to the next frame"), next_action_));
        SetPacing(cosim::PacingMode::kRealTimeLimited);
        SetLiveControls(link::LiveControlsState {});
        SetLiveProgress(0, -1, 0.0);
    } else {
        previous_action_->setToolTip(WithShortcut(tr("Previous frame"), previous_action_));
        next_action_->setToolTip(WithShortcut(tr("Next frame"), next_action_));
        SetFrameCount(0);
    }
}

void PlaybackBar::SetLiveControls(const link::LiveControlsState& controls) {
    play_pause_action_->setEnabled(controls.play || controls.pause);
    SetPlaying(controls.ShowsPause());
    // The state machine decides; Previous stays disabled in live runs.
    previous_action_->setEnabled(controls.previous);
    next_action_->setEnabled(controls.step);
    stop_action_->setEnabled(controls.stop);
    pacing_box_->setEnabled(controls.pacing);
}

void PlaybackBar::SetPacing(const cosim::PacingMode pacing) {
    const QSignalBlocker blocker(pacing_box_);
    pacing_box_->setCurrentIndex(pacing_box_->findData(static_cast<int>(pacing)));
}

cosim::PacingMode PlaybackBar::Pacing() const {
    return pacing_box_->currentData().toInt() == static_cast<int>(cosim::PacingMode::kUnlimited) ? cosim::PacingMode::kUnlimited : cosim::PacingMode::kRealTimeLimited;
}

QList<QAction*> PlaybackBar::Actions() const { return {play_pause_action_, previous_action_, next_action_, stop_action_}; }

void PlaybackBar::SetLiveProgress(const std::int64_t time, const std::int64_t end_time, const double real_time_factor) {
    QString text = FormatTime(time);
    if (end_time >= 0) {
        text += QStringLiteral(" / ") + FormatTime(end_time);
        const QSignalBlocker blocker(slider_);
        const double fraction = end_time > 0 ? static_cast<double>(time) / static_cast<double>(end_time) : 1.0;
        slider_->setValue(static_cast<int>(std::clamp(fraction, 0.0, 1.0) * kProgressSteps));
    }
    slider_->setVisible(end_time >= 0);
    if (real_time_factor > 0.0) {
        text += QStringLiteral("  (%1x)").arg(real_time_factor, 0, 'f', kFactorDecimals);
    }
    time_label_->setText(text);
}

QString PlaybackBar::FormatTime(const std::int64_t time) { return QStringLiteral("%1 s").arg(static_cast<double>(time) / kNanosecondsPerSecond, 0, 'f', kTimeDecimals); }

}  // namespace vecosim::gui
