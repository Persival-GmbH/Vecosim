// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_PLAYBACK_BAR_H_
#define VECOSIM_GUI_PLAYBACK_BAR_H_

#include <cstdint>

#include <QList>
#include <QWidget>

#include "cosim/run_settings.h"
#include "link/live_controls_state.h"

class QAction;
class QComboBox;
class QLabel;
class QSlider;
class QToolButton;

namespace vecosim::gui {

/**
 * @brief Playback controls: previous frame, play/pause, next frame, timeline slider and time display.
 *
 * Only displays state and emits requests; the trace session or the live session decides what happens.
 *
 * In live mode (SetLiveMode(), a running system) the same controls run, pause and step the co-simulation: Play/Pause
 * runs or pauses it, Next steps to the next ground-truth frame, an additional Stop button ends the run, a pacing box
 * switches between Real time and Unlimited, Previous is disabled (it needs a history buffer), and the
 * timeline shows the progress up to the end time without seeking.
 *
 * The buttons are driven by actions (Actions()) with keyboard shortcuts, the same in trace playback and live runs:
 * Space for Play/Pause (the media player convention), Left and Right for the previous and the next frame, and
 * Shift+Space for Stop (a plain letter would clash with the movement keys of the 3D view). Shift+Space is a shortcut of
 * its own: it triggers Stop only, never Play/Pause, and does nothing while Stop is disabled. Their context is
 * Qt::WidgetWithChildrenShortcut, so they work while the bar or another widget the actions are added to has the focus
 * (the main window adds them to the 3D view), and Space and the arrow keys keep their usual meaning in the
 * controls outside the bar and the view, e.g. the left menu.
 */
class PlaybackBar : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the bar, disabled until a trace is loaded.
     * @param parent Optional Qt parent.
     */
    explicit PlaybackBar(QWidget* parent = nullptr);

    /**
     * @brief Sets the number of frames of the loaded trace and enables the controls.
     * @param frame_count Number of frames; 0 disables the controls.
     */
    void SetFrameCount(int frame_count);

    /**
     * @brief Shows the current position.
     * @param frame Current frame index.
     * @param time Time of the frame in nanoseconds.
     * @param duration Duration of the trace in nanoseconds.
     */
    void SetPosition(int frame, std::int64_t time, std::int64_t duration);

    /**
     * @brief Switches the play/pause button.
     * @param playing True while playing.
     */
    void SetPlaying(bool playing);

    /**
     * @brief Formats a time for the time display, e.g. "12.300 s".
     * @param time Time in nanoseconds.
     * @return The formatted time.
     */
    static QString FormatTime(std::int64_t time);

    /**
     * @brief Switches between trace playback and a live run.
     * @param live True for a live run: Stop shown, Previous disabled, the timeline shows progress only.
     */
    void SetLiveMode(bool live);

    /// @return Whether the bar is in live mode.
    [[nodiscard]] bool IsLiveMode() const { return live_; }

    /**
     * @brief Enables the controls of a live run.
     * @param controls The enabled controls; the Play/Pause button shows Pause if Pause is offered.
     */
    void SetLiveControls(const link::LiveControlsState& controls);

    /**
     * @brief Shows the pacing of a live run without emitting PacingRequested().
     * @param pacing The pacing.
     */
    void SetPacing(cosim::PacingMode pacing);

    /// @return The pacing shown in the pacing box.
    [[nodiscard]] cosim::PacingMode Pacing() const;

    /// @return The actions Previous, Play/Pause, Next and Stop with their shortcuts, for menus and other widgets.
    [[nodiscard]] QList<QAction*> Actions() const;

    /**
     * @brief Shows the progress of a live run.
     * @param time Simulation time in nanoseconds.
     * @param end_time End time in nanoseconds; negative without end time, which hides the timeline.
     * @param real_time_factor Simulation time over wall time; not shown if 0 or less.
     */
    void SetLiveProgress(std::int64_t time, std::int64_t end_time, double real_time_factor);

   signals:
    /// Emitted when the user requests the previous frame.
    void PreviousRequested();
    /// Emitted when the user toggles play/pause.
    void PlayPauseRequested();
    /// Emitted when the user requests the next frame.
    void NextRequested();
    /**
     * @brief Emitted when the user moves the timeline slider.
     * @param frame Requested frame index.
     */
    void SeekRequested(int frame);
    /// Emitted when the user stops a live run.
    void StopRequested();
    /**
     * @brief Emitted when the user chooses a pacing for a live run.
     * @param pacing The chosen pacing.
     */
    void PacingRequested(vecosim::cosim::PacingMode pacing);

   private:
    void SetTraceActionsEnabled(bool enabled);

    QAction* previous_action_;
    QAction* play_pause_action_;
    QAction* next_action_;
    QAction* stop_action_;
    QToolButton* previous_button_;
    QToolButton* play_pause_button_;
    QToolButton* next_button_;
    QToolButton* stop_button_;
    QComboBox* pacing_box_;
    QSlider* slider_;
    QLabel* time_label_;
    bool live_ = false;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_PLAYBACK_BAR_H_
