// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_TRACE_LOADER_H_
#define VECOSIM_GUI_TRACE_LOADER_H_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <QMetaType>
#include <QObject>
#include <QString>

#include "data/data_model.h"
#include "gui/frame_metatype.h"
#include "osi/osi_message_type.h"
#include "osi/trace_reader.h"
#include "report/reporter.h"

namespace vecosim::gui {

/**
 * @brief Result of opening a trace: its name, type and the timestamps of all frames.
 */
struct TraceInfo {
    QString name;                                                 ///< File name of the trace.
    osi::OsiMessageType type = osi::OsiMessageType::kSensorData;  ///< Message type of the trace.
    std::vector<std::optional<std::int64_t>> timestamps;          ///< Timestamp of every frame in nanoseconds.
};

/**
 * @brief Reads a trace file on a worker thread, so the UI stays responsive.
 *
 * Lives in its own QThread. Open() indexes the trace (a binary trace or one channel of a multi channel trace, whose
 * compressed chunks are decompressed) and scans the timestamps of all frames; RequestFrame() can be
 * called from any thread and loads frames asynchronously. Requests that arrive while a frame is loading are
 * coalesced: only the most recent one is loaded, and its answer (FrameLoaded() or FrameFailed()) also answers all
 * earlier ones. Problems are reported through the reporter.
 */
class TraceLoader : public QObject {
    Q_OBJECT

   public:
    /**
     * @brief Creates the loader.
     * @param reporter Receives all problems.
     */
    explicit TraceLoader(std::shared_ptr<report::Reporter> reporter);

    /**
     * @brief Requests a frame; thread-safe. The frame is delivered by FrameLoaded(), or FrameFailed() is emitted.
     * @param index Frame index.
     * @return Number of the request, increasing with every request; echoed by FrameLoaded() and FrameFailed().
     */
    [[nodiscard]] quint64 RequestFrame(std::size_t index);

   public slots:  // NOLINT(readability-redundant-access-specifiers): marks the Qt slots; "slots" expands to nothing
    /**
     * @brief Opens a trace and replaces the previous one. Emits Opened() or OpenFailed().
     *
     * Scanning the timestamps stops early if interruption of the loader thread is requested (e.g. on shutdown).
     *
     * @param path Path of the trace file: a binary trace (.osi) or a multi channel trace (.mcap).
     * @param type Message type of a binary trace; for an .mcap file, the type of the channel.
     * @param channel Topic of the channel of an .mcap file to show; empty: its only OSI channel. Unused for .osi.
     * @param generation Identifies this open request; echoed in all signals, so the receiver can drop results of
     * superseded requests.
     */
    void Open(const QString& path, vecosim::osi::OsiMessageType type, const QString& channel, quint64 generation);

   signals:
    /**
     * @brief Emitted when a trace was opened.
     * @param info Name, type and timestamps of the trace.
     * @param generation Generation of the open request.
     */
    void Opened(const vecosim::gui::TraceInfo& info, quint64 generation);

    /**
     * @brief Emitted when a trace cannot be opened; the reason was reported.
     * @param generation Generation of the open request.
     */
    void OpenFailed(quint64 generation);

    /**
     * @brief Emitted when a requested frame was loaded. The frame time is not set; it is known only to the timeline.
     * @param frame The frame.
     * @param request Number of the request that was loaded; all earlier requests are answered with it.
     * @param generation Generation of the trace the frame belongs to.
     */
    void FrameLoaded(const vecosim::data::Frame& frame, quint64 request, quint64 generation);

    /**
     * @brief Emitted when a requested frame cannot be loaded; the reason was reported.
     * @param request Number of the request; all earlier requests are answered with it.
     * @param generation Generation of the trace the frame belongs to.
     */
    void FrameFailed(quint64 request, quint64 generation);

   private:
    /// The most recent frame request.
    struct FrameRequest {
        std::size_t index = 0;  ///< Frame index.
        quint64 number = 0;     ///< Number of the request.
    };

    void LoadRequestedFrame();
    void Report(report::Severity severity, const std::string& message, const std::string& hint);

    std::shared_ptr<report::Reporter> reporter_;
    std::unique_ptr<osi::TraceFrameReader> reader_;
    std::string source_;
    quint64 generation_ = 0;
    std::mutex request_mutex_;  ///< Guards requested_frame_, which is written by any thread.
    FrameRequest requested_frame_;
    std::atomic<bool> request_pending_ {false};
};

}  // namespace vecosim::gui

Q_DECLARE_METATYPE(vecosim::gui::TraceInfo)
Q_DECLARE_METATYPE(vecosim::osi::OsiMessageType)

#endif  // VECOSIM_GUI_TRACE_LOADER_H_
