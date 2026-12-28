// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/trace_session.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace vecosim::gui {

namespace {
constexpr int kPlaybackTickMilliseconds = 10;
}  // namespace

TraceSession::TraceSession(std::shared_ptr<report::Reporter> reporter, QObject* parent) : QObject(parent), reporter_(std::move(reporter)), loader_(new TraceLoader(reporter_)) {
    loader_->moveToThread(&loader_thread_);
    connect(&loader_thread_, &QThread::finished, loader_, &QObject::deleteLater);
    connect(loader_, &TraceLoader::Opened, this, &TraceSession::OnOpened);
    connect(loader_, &TraceLoader::OpenFailed, this, &TraceSession::OnOpenFailed);
    connect(loader_, &TraceLoader::FrameLoaded, this, &TraceSession::OnFrameLoaded);
    // Requests of a superseded trace were answered by ResetTrace() already; the generation is not needed.
    connect(loader_, &TraceLoader::FrameFailed, this, [this](const quint64 request, const quint64 /*generation*/) { OnFrameFailed(request); });
    loader_thread_.start();

    playback_timer_.setInterval(kPlaybackTickMilliseconds);
    connect(&playback_timer_, &QTimer::timeout, this, &TraceSession::OnTick);
}

TraceSession::~TraceSession() {
    // Stops a running timestamp scan, so closing does not wait for it.
    loader_thread_.requestInterruption();
    loader_thread_.quit();
    loader_thread_.wait();
    reporter_->FlushRepeats();
}

void TraceSession::Open(const QString& path, const osi::OsiMessageType type, const QString& channel) {
    ResetTrace();
    opening_ = true;
    UpdateLoading();
    const quint64 generation = generation_;
    QMetaObject::invokeMethod(loader_, [loader = loader_, path, type, channel, generation] { loader->Open(path, type, channel, generation); }, Qt::QueuedConnection);
}

void TraceSession::Close() {
    ResetTrace();
    UpdateLoading();
}

void TraceSession::ResetTrace() {
    SetPlaying(false);
    reporter_->FlushRepeats();
    controller_.reset();
    model_.Clear();
    stream_.reset();
    ++generation_;
    // Pending requests belong to the closed trace; nothing is loading for the session anymore.
    opening_ = false;
    answered_request_ = last_request_;
    first_frame_request_ = last_request_;
}

bool TraceSession::IsLoading() const { return loading_; }

const data::DataModel& TraceSession::Model() const { return model_; }

const playback::PlaybackController* TraceSession::Controller() const { return controller_ ? &*controller_ : nullptr; }

void TraceSession::PlayPause() {
    if (!controller_) {
        return;
    }
    SetPlaying(!controller_->IsPlaying());
}

void TraceSession::Next() {
    if (controller_ && controller_->Next()) {
        PositionUpdated();
    }
    SetPlaying(false);
}

void TraceSession::Previous() {
    if (controller_ && controller_->Previous()) {
        PositionUpdated();
    }
    SetPlaying(false);
}

void TraceSession::Seek(const int frame) {
    if (controller_ && frame >= 0 && controller_->Seek(static_cast<std::size_t>(frame))) {
        PositionUpdated();
    }
}

void TraceSession::OnOpened(const TraceInfo& info, const quint64 generation) {
    if (generation != generation_) {
        return;
    }
    auto timeline = playback::Timeline::FromTimestamps(info.timestamps);
    if (timeline.UsesFallbackInterval()) {
        reporter_->Submit({report::Severity::kInfo, info.name.toStdString(), "The trace has no usable timestamps; frames are played at a fixed interval of 100 ms.", ""});
    }
    controller_.emplace(std::move(timeline));
    stream_ = model_.AddStream(info.name.toStdString(), info.type);
    reporter_->Submit({report::Severity::kInfo, info.name.toStdString(),
                       "Opened " + std::string(osi::ToString(info.type)) + " trace with " + std::to_string(info.timestamps.size()) + " frames.", ""});
    emit TraceOpened(info.name, static_cast<int>(info.timestamps.size()));
    // The first frame is requested before the opening ends, so loading continues until it arrives.
    PositionUpdated();
    first_frame_request_ = last_request_;
    opening_ = false;
    UpdateLoading();
}

void TraceSession::OnOpenFailed(const quint64 generation) {
    if (generation == generation_) {
        opening_ = false;
        UpdateLoading();
        emit OpenFailed();
    }
}

void TraceSession::OnFrameLoaded(const data::Frame& frame, const quint64 request, const quint64 generation) {
    // A loaded request answers all earlier ones, since the loader coalesces them (request numbers never decrease).
    answered_request_ = std::max(answered_request_, request);
    UpdateLoading();
    // Frames of a superseded trace are dropped. Frames of the current trace arrive in request order, so the latest
    // one is shown even if the playhead has already moved on; otherwise fast playback would never show a frame.
    if (generation != generation_ || !controller_ || !stream_) {
        return;
    }
    data::Frame current = frame;
    current.time = controller_->GetTimeline().TimeOf(frame.index);
    model_.SetCurrentFrame(*stream_, current);
    emit FrameChanged(current);
}

void TraceSession::OnFrameFailed(const quint64 request) {
    answered_request_ = std::max(answered_request_, request);
    UpdateLoading();
}

void TraceSession::UpdateLoading() {
    // Frames read later, during playback or when stepping or seeking, are not shown as loading the trace file.
    const bool loading = opening_ || answered_request_ < first_frame_request_;
    if (loading != loading_) {
        loading_ = loading;
        emit LoadingChanged(loading_);
    }
}

void TraceSession::OnTick() {
    if (!controller_) {
        return;
    }
    const auto elapsed = std::chrono::nanoseconds(elapsed_.nsecsElapsed());
    elapsed_.restart();
    if (controller_->Advance(elapsed)) {
        PositionUpdated();
    }
    if (!controller_->IsPlaying()) {
        SetPlaying(false);
    }
}

void TraceSession::PositionUpdated() {
    if (!controller_) {
        return;
    }
    const std::size_t frame = controller_->CurrentFrame();
    const auto& timeline = controller_->GetTimeline();
    emit PositionChanged(static_cast<int>(frame), timeline.TimeOf(frame), timeline.Duration());
    last_request_ = loader_->RequestFrame(frame);
    UpdateLoading();
}

void TraceSession::SetPlaying(const bool playing) {
    const bool was_playing = playback_timer_.isActive();
    if (playing && controller_) {
        controller_->Play();
        if (!controller_->IsPlaying()) {
            return;
        }
        PositionUpdated();
        elapsed_.start();
        playback_timer_.start();
    } else {
        if (controller_) {
            controller_->Pause();
        }
        playback_timer_.stop();
    }
    if (was_playing != playback_timer_.isActive()) {
        emit PlayingChanged(playback_timer_.isActive());
    }
}

}  // namespace vecosim::gui
