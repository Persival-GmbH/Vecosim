// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/playback_bar.h"

#include <vector>

#include <QAction>
#include <QComboBox>
#include <QLabel>
#include <QSignalSpy>
#include <QSlider>
#include <QTest>
#include <QToolButton>

namespace vecosim::gui {

namespace {

// The live controls of a state, e.g. Ready.
link::LiveControlsState Controls(const bool play, const bool pause, const bool step, const bool stop, const bool pacing = false) { return {play, pause, step, stop, pacing}; }

// Shows the bar in an active window, so its shortcuts take effect.
bool ShowActive(PlaybackBar& bar) {
    bar.show();
    bar.activateWindow();
    bar.setFocus();
    return QTest::qWaitForWindowActive(&bar);
}

// Presses a key in the bar's window as the user would, so its shortcuts take effect. Hidden from clang-tidy's static
// analyzer, which reports a false use after free inside QTest's key event code (QPointer, qsharedpointer_impl.h).
void PressKey(const PlaybackBar& bar, const Qt::Key key, const Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
#ifndef __clang_analyzer__
    QTest::keyClick(bar.windowHandle(), key, modifiers);
#else
    static_cast<void>(bar);
    static_cast<void>(key);
    static_cast<void>(modifiers);
#endif
}

}  // namespace

class PlaybackBarTest : public QObject {
    Q_OBJECT

   private slots:

    static void IsDisabledWithoutFrames() {
        const PlaybackBar bar;

        QVERIFY(!bar.isEnabled());
    }

    static void EmitsRequestsForButtons() {
        PlaybackBar bar;
        bar.SetFrameCount(10);
        const QSignalSpy previous(&bar, &PlaybackBar::PreviousRequested);
        const QSignalSpy play_pause(&bar, &PlaybackBar::PlayPauseRequested);
        const QSignalSpy next(&bar, &PlaybackBar::NextRequested);
        for (const char* name : {"previous", "play_pause", "next"}) {
            QTest::mouseClick(bar.findChild<QToolButton*>(QString::fromLatin1(name)), Qt::LeftButton);
        }

        QCOMPARE(previous.count(), 1);
        QCOMPARE(play_pause.count(), 1);
        QCOMPARE(next.count(), 1);
    }

    static void EmitsSeekWhenUserMovesSlider() {
        PlaybackBar bar;
        bar.SetFrameCount(10);
        const QSignalSpy seek(&bar, &PlaybackBar::SeekRequested);

        bar.findChild<QSlider*>()->setValue(7);

        QCOMPARE(seek.count(), 1);
        QCOMPARE(seek.at(0).at(0).toInt(), 7);
    }

    static void ShowsPositionWithoutEmittingSeek() {
        PlaybackBar bar;
        bar.SetFrameCount(10);
        const QSignalSpy seek(&bar, &PlaybackBar::SeekRequested);

        bar.SetPosition(4, 400'000'000, 900'000'000);

        QCOMPARE(seek.count(), 0);
        QCOMPARE(bar.findChild<QSlider*>()->value(), 4);
        QCOMPARE(bar.findChild<QLabel*>()->text(), QStringLiteral("0.400 s / 0.900 s"));
    }

    static void HidesStopOutsideLiveMode() {
        PlaybackBar bar;
        bar.show();
        bar.SetFrameCount(10);

        QVERIFY(!bar.findChild<QToolButton*>(QStringLiteral("stop"))->isVisible());
        QVERIFY(!bar.IsLiveMode());
    }

    static void LiveModeShowsStopAndDisablesPreviousAndSeeking() {
        // No history buffer in live runs, so no previous frame and no seeking.
        PlaybackBar bar;
        bar.show();
        bar.SetLiveMode(true);
        bar.SetLiveControls(Controls(true, false, true, true));

        QVERIFY(bar.isEnabled());
        QVERIFY(bar.findChild<QToolButton*>(QStringLiteral("stop"))->isVisible());
        QVERIFY(bar.findChild<QToolButton*>(QStringLiteral("stop"))->isEnabled());
        QVERIFY(!bar.findChild<QToolButton*>(QStringLiteral("previous"))->isEnabled());
        QVERIFY(bar.findChild<QToolButton*>(QStringLiteral("next"))->isEnabled());
        QVERIFY(!bar.findChild<QSlider*>()->isEnabled());
    }

    static void PreviousStaysDisabledInEveryLiveState() {
        // The state machine is the source of truth: Previous needs a history buffer, so the action and its
        // button are disabled in every state of a live run, also where Next is offered.
        PlaybackBar bar;
        bar.show();
        bar.SetLiveMode(true);
        auto* previous = bar.findChild<QAction*>(QStringLiteral("previous_action"));
        QVERIFY(previous != nullptr);
        const QSignalSpy requested(&bar, &PlaybackBar::PreviousRequested);
        for (const link::RunState state :
             {link::RunState::kNone, link::RunState::kStarting, link::RunState::kLoading, link::RunState::kPreparing, link::RunState::kReady, link::RunState::kRunning,
              link::RunState::kPaused, link::RunState::kStopping, link::RunState::kFinished, link::RunState::kFailed, link::RunState::kCrashed}) {
            bar.SetLiveControls(link::LiveControlsState::For({state, true, true, false}));
            QVERIFY2(!previous->isEnabled(), link::ToString(state).data());
            QVERIFY(!bar.findChild<QToolButton*>(QStringLiteral("previous"))->isEnabled());
            previous->trigger();
        }
        QCOMPARE(requested.count(), 0);
    }

    static void LiveControlsFollowTheRunState() {
        PlaybackBar bar;
        bar.SetLiveMode(true);
        auto* play_pause = bar.findChild<QToolButton*>(QStringLiteral("play_pause"));

        bar.SetLiveControls(Controls(false, false, false, false));
        QVERIFY(!play_pause->isEnabled());
        QVERIFY(!bar.findChild<QToolButton*>(QStringLiteral("next"))->isEnabled());
        QVERIFY(!bar.findChild<QToolButton*>(QStringLiteral("stop"))->isEnabled());

        bar.SetLiveControls(Controls(false, true, false, true));
        QVERIFY(play_pause->isEnabled());
        QCOMPARE(play_pause->toolTip(), QStringLiteral("Pause (Space)"));
    }

    static void LiveModeEmitsStop() {
        PlaybackBar bar;
        bar.show();
        bar.SetLiveMode(true);
        bar.SetLiveControls(Controls(false, true, false, true));
        const QSignalSpy stop(&bar, &PlaybackBar::StopRequested);

        QTest::mouseClick(bar.findChild<QToolButton*>(QStringLiteral("stop")), Qt::LeftButton);

        QCOMPARE(stop.count(), 1);
    }

    static void LiveProgressShowsTimeEndTimeAndRealTimeFactor() {
        // The real-time factor next to the time.
        PlaybackBar bar;
        bar.show();
        bar.SetLiveMode(true);
        const QSignalSpy seek(&bar, &PlaybackBar::SeekRequested);

        bar.SetLiveProgress(2'500'000'000, 10'000'000'000, 0.97);

        QCOMPARE(bar.findChild<QLabel*>()->text(), QStringLiteral("2.500 s / 10.000 s  (0.97x)"));
        QCOMPARE(bar.findChild<QSlider*>()->value(), 250);
        QVERIFY(bar.findChild<QSlider*>()->isVisible());
        QCOMPARE(seek.count(), 0);
    }

    static void LiveProgressWithoutEndTimeHidesTheTimeline() {
        PlaybackBar bar;
        bar.show();
        bar.SetLiveMode(true);

        bar.SetLiveProgress(1'000'000'000, -1, 0.0);

        QCOMPARE(bar.findChild<QLabel*>()->text(), QStringLiteral("1.000 s"));
        QVERIFY(!bar.findChild<QSlider*>()->isVisible());
    }

    static void LeavingLiveModeRestoresTracePlayback() {
        PlaybackBar bar;
        bar.show();
        bar.SetLiveMode(true);
        bar.SetLiveProgress(1'000'000'000, -1, 0.0);

        bar.SetLiveMode(false);
        bar.SetFrameCount(10);

        QVERIFY(!bar.IsLiveMode());
        QVERIFY(!bar.findChild<QToolButton*>(QStringLiteral("stop"))->isVisible());
        QVERIFY(bar.findChild<QToolButton*>(QStringLiteral("previous"))->isEnabled());
        QVERIFY(bar.findChild<QSlider*>()->isEnabled());
        QVERIFY(bar.findChild<QSlider*>()->isVisible());
    }

    static void ShortcutsTriggerThePlaybackActions() {
        // Space for Play/Pause, Left and Right for the frames, Shift+Space for Stop.
        PlaybackBar bar;
        bar.SetFrameCount(10);
        QVERIFY(ShowActive(bar));
        const QSignalSpy previous(&bar, &PlaybackBar::PreviousRequested);
        const QSignalSpy play_pause(&bar, &PlaybackBar::PlayPauseRequested);
        const QSignalSpy next(&bar, &PlaybackBar::NextRequested);
        const QSignalSpy stop(&bar, &PlaybackBar::StopRequested);

        PressKey(bar, Qt::Key_Space);
        PressKey(bar, Qt::Key_Right);
        PressKey(bar, Qt::Key_Left);

        QCOMPARE(play_pause.count(), 1);
        QCOMPARE(next.count(), 1);
        QCOMPARE(previous.count(), 1);

        bar.SetLiveMode(true);
        bar.SetLiveControls(Controls(false, true, false, true, true));
        PressKey(bar, Qt::Key_Space, Qt::ShiftModifier);
        PressKey(bar, Qt::Key_Right);
        PressKey(bar, Qt::Key_Space);

        QCOMPARE(stop.count(), 1);
        QCOMPARE(next.count(), 1);  // Step is not offered while running
        QCOMPARE(play_pause.count(), 2);
    }

    static void ShiftSpaceStopsWithoutPlayingOrPausing() {
        // Shift+Space is Stop's own shortcut: it neither triggers Play/Pause nor falls back to Space while Stop is disabled.
        PlaybackBar bar;
        bar.SetFrameCount(10);
        QVERIFY(ShowActive(bar));
        const QSignalSpy play_pause(&bar, &PlaybackBar::PlayPauseRequested);
        const QSignalSpy stop(&bar, &PlaybackBar::StopRequested);

        PressKey(bar, Qt::Key_Space, Qt::ShiftModifier);  // trace playback: Stop is disabled

        QCOMPARE(stop.count(), 0);
        QCOMPARE(play_pause.count(), 0);

        bar.SetLiveMode(true);
        bar.SetLiveControls(Controls(true, false, true, true));
        PressKey(bar, Qt::Key_Space, Qt::ShiftModifier);

        QCOMPARE(stop.count(), 1);
        QCOMPARE(play_pause.count(), 0);
    }

    static void DisabledControlsDisableTheirShortcuts() {
        // A shortcut of a disabled action does nothing; the actions follow the live controls.
        PlaybackBar bar;
        bar.SetLiveMode(true);
        bar.SetLiveControls(Controls(false, false, false, false));

        for (const QAction* action : bar.Actions()) {
            QVERIFY(!action->isEnabled());
        }

        bar.SetLiveControls(Controls(true, false, true, true));
        QStringList enabled;
        for (const QAction* action : bar.Actions()) {
            if (action->isEnabled()) {
                enabled << action->objectName();
            }
        }
        QCOMPARE(enabled, QStringList({QStringLiteral("play_pause_action"), QStringLiteral("next_action"), QStringLiteral("stop_action")}));
    }

    static void TheActionsNameTheirShortcuts() {
        const PlaybackBar bar;
        QStringList shortcuts;
        for (const QAction* action : bar.Actions()) {
            shortcuts << action->shortcut().toString(QKeySequence::PortableText);
            QCOMPARE(action->shortcutContext(), Qt::WidgetWithChildrenShortcut);
            QVERIFY(action->toolTip().endsWith(QStringLiteral(")")));
        }
        QCOMPARE(shortcuts, QStringList({QStringLiteral("Space"), QStringLiteral("Left"), QStringLiteral("Right"), QStringLiteral("Shift+Space")}));
    }

    static void ThePacingBoxIsShownInLiveModeOnly() {
        // Real time or Unlimited, changed during the run.
        PlaybackBar bar;
        bar.show();
        auto* box = bar.findChild<QComboBox*>(QStringLiteral("pacing"));
        QVERIFY(box != nullptr);
        QVERIFY(!box->isVisible());

        bar.SetLiveMode(true);
        QVERIFY(box->isVisible());
        QCOMPARE(bar.Pacing(), cosim::PacingMode::kRealTimeLimited);
        bar.SetLiveControls(Controls(true, false, true, true, false));
        QVERIFY(!box->isEnabled());
        bar.SetLiveControls(Controls(true, false, true, true, true));
        QVERIFY(box->isEnabled());

        bar.SetLiveMode(false);
        QVERIFY(!box->isVisible());
    }

    static void ChoosingAPacingEmitsIt() {
        PlaybackBar bar;
        bar.SetLiveMode(true);
        bar.SetLiveControls(Controls(true, false, true, true, true));
        std::vector<cosim::PacingMode> requested;
        connect(&bar, &PlaybackBar::PacingRequested, &bar, [&requested](const cosim::PacingMode pacing) { requested.push_back(pacing); });
        auto* box = bar.findChild<QComboBox*>(QStringLiteral("pacing"));

        bar.SetPacing(cosim::PacingMode::kUnlimited);
        QCOMPARE(box->currentText(), QStringLiteral("Unlimited"));
        QVERIFY(requested.empty());
        bar.SetPacing(cosim::PacingMode::kRealTimeLimited);

        // What the box does when the user picks an item: it selects it, then reports it.
        box->setCurrentIndex(1);
        emit box->activated(1);

        QCOMPARE(requested.size(), std::size_t {1});
        QCOMPARE(requested.front(), cosim::PacingMode::kUnlimited);
    }

    static void FormatsTimeInSeconds() { QCOMPARE(PlaybackBar::FormatTime(12'345'678'900), QStringLiteral("12.346 s")); }
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::PlaybackBarTest)
#include "playback_bar_test.moc"
