// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/trace_loader.h"

#include <exception>
#include <filesystem>
#include <mutex>
#include <utility>

#include <QThread>

#include "compression/mcap_decompression.h"
#include "osi/mcap_trace_reader.h"
#include "osi/osi_version_check.h"

namespace vecosim::gui {

TraceLoader::TraceLoader(std::shared_ptr<report::Reporter> reporter) : reporter_(std::move(reporter)) {
    qRegisterMetaType<TraceInfo>();
    qRegisterMetaType<data::Frame>();
    qRegisterMetaType<osi::OsiMessageType>();
}

quint64 TraceLoader::RequestFrame(const std::size_t index) {
    quint64 number = 0;
    {
        const std::lock_guard<std::mutex> lock(request_mutex_);
        number = requested_frame_.number + 1;
        requested_frame_ = FrameRequest {index, number};
    }
    // Only one load is queued at a time; it picks up the most recent request.
    if (!request_pending_.exchange(true)) {
        QMetaObject::invokeMethod(this, &TraceLoader::LoadRequestedFrame, Qt::QueuedConnection);
    }
    return number;
}

void TraceLoader::Open(const QString& path, const vecosim::osi::OsiMessageType type, const QString& channel, const quint64 generation) {
    reader_.reset();
    generation_ = generation;
    // UTF-8 conversion keeps non-ASCII paths intact on Windows.
    const std::filesystem::path file_path = std::filesystem::u8path(path.toStdString());
    source_ = file_path.filename().u8string();
    try {
        reader_ =
            osi::OpenTraceFrameReader(file_path, type, channel.toStdString(), compression::DecompressMcapChunk, [] { return QThread::currentThread()->isInterruptionRequested(); });
    } catch (const std::exception& error) {
        Report(report::Severity::kError, error.what(), "Check that the file exists and is readable.");
        emit OpenFailed(generation);
        return;
    }
    if (QThread::currentThread()->isInterruptionRequested()) {
        return;
    }
    const osi::OsiMessageType trace_type = reader_->MessageType();
    if (reader_->FrameCount() == 0) {
        Report(report::Severity::kError, "The trace contains no complete frame.", "Check that the file is an OSI trace (.osi or .mcap) with messages.");
        reader_.reset();
        emit OpenFailed(generation);
        return;
    }
    if (reader_->HasTruncatedTail()) {
        Report(report::Severity::kWarning, "The end of the trace is incomplete and is ignored.", "The recording was probably interrupted.");
    }

    TraceInfo info {QString::fromStdString(source_), trace_type, {}};
    info.timestamps.reserve(reader_->FrameCount());
    std::size_t damaged_frames = 0;
    std::optional<std::size_t> first_damaged_frame;
    for (std::size_t index = 0; index < reader_->FrameCount(); ++index) {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return;
        }
        try {
            // Only the header is read: parsing whole frames would take seconds for large point clouds.
            const osi::MessageHeader header = reader_->ReadHeader(index);
            if (index == 0) {
                if (const auto version_report = osi::CheckInterfaceVersion(header.version, osi::BuiltInOsiVersion(), source_)) {
                    reporter_->Submit(*version_report);
                }
            }
            info.timestamps.push_back(header.timestamp);
        } catch (const std::exception&) {
            ++damaged_frames;
            first_damaged_frame = first_damaged_frame.value_or(index);
            info.timestamps.emplace_back(std::nullopt);
        }
    }
    // One report for all damaged frames, so a damaged trace does not flood the user with dialogs.
    if (damaged_frames > 0) {
        Report(report::Severity::kError,
               std::to_string(damaged_frames) + " of " + std::to_string(reader_->FrameCount()) + " frames cannot be read, starting at frame " +
                   std::to_string(first_damaged_frame.value_or(0)) + ".",
               "The trace is damaged or not a " + std::string(osi::ToString(trace_type)) + " trace.");
    }
    emit Opened(info, generation);
}

void TraceLoader::LoadRequestedFrame() {
    request_pending_ = false;
    FrameRequest request;
    {
        const std::lock_guard<std::mutex> lock(request_mutex_);
        request = requested_frame_;
    }
    // Without a trace (its opening failed), the request is answered anyway; the failure was reported by Open().
    if (!reader_) {
        emit FrameFailed(request.number, generation_);
        return;
    }
    try {
        auto frame = std::make_shared<const osi3::SensorData>(reader_->ReadFrame(request.index));
        emit FrameLoaded(data::Frame {request.index, 0, std::move(frame)}, request.number, generation_);
    } catch (const std::exception&) {
        // Without the frame index in the message, repeated failures are reported once.
        Report(report::Severity::kError, "A frame of the trace cannot be read.", "The trace is damaged.");
        emit FrameFailed(request.number, generation_);
    }
}

void TraceLoader::Report(const report::Severity severity, const std::string& message, const std::string& hint) {
    reporter_->Submit(report::Report {severity, source_, message, hint});
}

}  // namespace vecosim::gui
