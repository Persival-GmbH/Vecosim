// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_TRACE_SESSION_H_
#define VECOSIM_GUI_TRACE_SESSION_H_

#include <cstdint>
#include <memory>
#include <optional>

#include <QElapsedTimer>
#include <QObject>
#include <QThread>
#include <QTimer>

#include "data/data_model.h"
#include "gui/trace_loader.h"
#include "osi/osi_message_type.h"
#include "playback/playback_controller.h"
#include "report/reporter.h"

namespace vecosim::gui {

/**
 * @brief Plays back an OSI trace: owns the loader thread, the playback state and the data model.
 *
 * Lives in the GUI thread. Playback requests (play, pause, step, seek) change the position immediately; the frame
 * data follows asynchronously from the loader thread and is announced by FrameChanged(). While the trace file is
 * opened and its first frame is read, IsLoading() is true (LoadingChanged()).
 */
class TraceSession : public QObject {
    Q_OBJECT

   public:
    /**
     * @brief Creates the session and starts the loader thread.
     * @param reporter Receives all problems.
     * @param parent Optional Qt parent.
     */
    explicit TraceSession(std::shared_ptr<report::Reporter> reporter, QObject* parent = nullptr);
    ~TraceSession() override;
    TraceSession(const TraceSession&) = delete;
    TraceSession(TraceSession&&) = delete;
    TraceSession& operator=(const TraceSession&) = delete;
    TraceSession& operator=(TraceSession&&) = delete;

    /**
     * @brief Opens a trace, replacing the current one. Emits TraceOpened() or OpenFailed().
     * @param path Path of the trace file: a binary trace (.osi) or a multi channel trace (.mcap).
     * @param type Message type of the trace (of the channel, for .mcap).
     * @param channel Topic of the channel of an .mcap file; empty: its only OSI channel. Unused for .osi.
     */
    void Open(const QString& path, osi::OsiMessageType type, const QString& channel = QString());

    /// @brief Closes the current trace, if any; results of pending loads are dropped.
    void Close();

    /// @return The data model with the current frame of the trace.
    [[nodiscard]] const data::DataModel& Model() const;

    /// @return The playback state, or nullptr if no trace is open.
    [[nodiscard]] const playback::PlaybackController* Controller() const;

    /**
     * @return True from Open() until the first frame has arrived (or opening failed). Frames read afterwards, e.g.
     * during playback, do not count as loading.
     */
    [[nodiscard]] bool IsLoading() const;

   public slots:  // NOLINT(readability-redundant-access-specifiers): marks the Qt slots; "slots" expands to nothing
    /// Toggles between play and pause.
    void PlayPause();
    /// Steps to the next frame.
    void Next();
    /// Steps to the previous frame.
    void Previous();
    /**
     * @brief Jumps to a frame.
     * @param frame Frame index.
     */
    void Seek(int frame);

   signals:
    /**
     * @brief Emitted when a trace was opened.
     * @param name File name of the trace.
     * @param frame_count Number of frames.
     */
    void TraceOpened(const QString& name, int frame_count);

    /// Emitted when a trace cannot be opened; the reason was reported.
    void OpenFailed();

    /**
     * @brief Emitted when the playback position changed.
     * @param frame Current frame index.
     * @param time Time of the frame in nanoseconds.
     * @param duration Duration of the trace in nanoseconds.
     */
    void PositionChanged(int frame, std::int64_t time, std::int64_t duration);

    /**
     * @brief Emitted when playback starts or stops.
     * @param playing True while playing.
     */
    void PlayingChanged(bool playing);

    /**
     * @brief Emitted when the data of the current frame arrived and the data model was updated.
     * @param frame The frame.
     */
    void FrameChanged(const vecosim::data::Frame& frame);

    /**
     * @brief Emitted when IsLoading() changed. Turns false before FrameChanged() is emitted for the frame that ends
     * the loading.
     * @param loading The new state.
     */
    void LoadingChanged(bool loading);

   private:
    void ResetTrace();
    void OnOpened(const TraceInfo& info, quint64 generation);
    void OnOpenFailed(quint64 generation);
    void OnFrameLoaded(const data::Frame& frame, quint64 request, quint64 generation);
    void OnFrameFailed(quint64 request);
    void UpdateLoading();
    void OnTick();
    void PositionUpdated();
    void SetPlaying(bool playing);

    std::shared_ptr<report::Reporter> reporter_;
    QThread loader_thread_;
    TraceLoader* loader_;
    data::DataModel model_;
    std::optional<data::StreamId> stream_;
    std::optional<playback::PlaybackController> controller_;
    quint64 generation_ = 0;           ///< Incremented per Open(); results of older generations are dropped.
    bool opening_ = false;             ///< True from Open() until the trace was opened or failed to open.
    quint64 last_request_ = 0;         ///< Number of the latest frame request.
    quint64 answered_request_ = 0;     ///< Number of the latest answered frame request.
    quint64 first_frame_request_ = 0;  ///< Number of the request for the first frame shown after opening.
    bool loading_ = false;             ///< Last state announced by LoadingChanged().
    QTimer playback_timer_;
    QElapsedTimer elapsed_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_TRACE_SESSION_H_
