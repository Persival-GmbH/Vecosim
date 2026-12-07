// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/tcp_session.h"

#include <exception>
#include <string>
#include <utility>

namespace vecosim::gui {

namespace {
constexpr std::chrono::milliseconds kDefaultRenderTimeout {std::chrono::seconds(60)};
}  // namespace

TcpSession::TcpSession(std::shared_ptr<report::Reporter> reporter, QObject* parent, SocketFactoryProvider socket_factories, const net::ReceiverTimings timings)
    : QObject(parent), reporter_(std::move(reporter)), socket_factories_(std::move(socket_factories)), timings_(timings) {
    qRegisterMetaType<data::Frame>();
    if (!socket_factories_) {
        socket_factories_ = net::CreateZmqSocketFactory;
    }
    render_timer_.setSingleShot(true);
    render_timer_.setInterval(kDefaultRenderTimeout);
    connect(&render_timer_, &QTimer::timeout, this, &TcpSession::OnRenderTimeout);
}

TcpSession::~TcpSession() {
    StopReceiver();
    reporter_->FlushRepeats();
}

void TcpSession::Connect(const net::TcpConnectionSettings& settings) {
    StopReceiver();
    reporter_->FlushRepeats();
    model_.Clear();
    const std::string endpoint = net::Endpoint(settings);
    stream_ = model_.AddStream(endpoint, settings.type);
    const quint64 generation = ++generation_;
    frame_notification_pending_ = false;

    // Called on the receiver thread; the receiver is stopped before this session is destroyed.
    net::ReceiverCallbacks callbacks {[this, generation](const net::ReceiverState state) {
                                          QMetaObject::invokeMethod(this, [this, generation, state] { OnStateChanged(generation, state); }, Qt::QueuedConnection);
                                      },
                                      [this, generation] {
                                          if (!frame_notification_pending_.exchange(true)) {
                                              QMetaObject::invokeMethod(this, [this, generation] { OnFrameAvailable(generation); }, Qt::QueuedConnection);
                                          }
                                      }};
    std::unique_ptr<net::SocketFactory> socket_factory;
    try {
        socket_factory = socket_factories_();
    } catch (const std::exception& error) {
        reporter_->Submit({report::Severity::kError, endpoint, error.what(), "Restart Vecosim."});
        model_.Clear();
        stream_.reset();
        emit StatusChanged(QString::fromStdString(net::StatusText(net::ReceiverState::kFailed, endpoint)));
        emit ConnectionFailed();
        return;
    }
    reporter_->Submit({report::Severity::kInfo, endpoint,
                       "Receiving " + std::string(osi::ToString(settings.type)) + " messages over TCP (" + std::string(net::ToString(settings.pattern)) + ").", ""});
    receiver_ = std::make_unique<net::OsiStreamReceiver>(settings, reporter_, std::move(socket_factory), std::move(callbacks), timings_);
    emit Connected(QString::fromStdString(endpoint));
}

void TcpSession::Disconnect() {
    if (!receiver_) {
        return;
    }
    StopReceiver();
    ++generation_;
    model_.Clear();
    stream_.reset();
    reporter_->FlushRepeats();
    emit StatusChanged(tr("TCP disconnected"));
    emit Disconnected();
}

bool TcpSession::IsActive() const { return receiver_ != nullptr; }

std::optional<net::TcpConnectionSettings> TcpSession::Settings() const {
    if (!receiver_) {
        return std::nullopt;
    }
    return receiver_->Settings();
}

const data::DataModel& TcpSession::Model() const { return model_; }

void TcpSession::OnStateChanged(const quint64 generation, const net::ReceiverState state) {
    if (generation != generation_ || !receiver_) {
        return;
    }
    emit StatusChanged(QString::fromStdString(net::StatusText(state, net::Endpoint(receiver_->Settings()))));
    if (state == net::ReceiverState::kFailed) {
        StopReceiver();
        ++generation_;
        model_.Clear();
        stream_.reset();
        emit ConnectionFailed();
    }
}

void TcpSession::OnFrameAvailable(const quint64 generation) {
    frame_notification_pending_ = false;
    if (generation != generation_ || !receiver_ || !stream_) {
        return;
    }
    auto frame = receiver_->TakeFrame();
    if (!frame) {
        return;
    }
    model_.SetCurrentFrame(*stream_, *frame);
    if (receiver_->Settings().pattern == net::MessagePattern::kClientServer) {
        unacknowledged_frame_ = frame->index;
        render_timer_.start();
    }
    emit FrameChanged(*frame);
}

void TcpSession::AcknowledgeFrame(const std::size_t index) {
    if (!receiver_ || unacknowledged_frame_ != index) {
        return;
    }
    unacknowledged_frame_.reset();
    render_timer_.stop();
    receiver_->Acknowledge();
}

void TcpSession::SetRenderTimeout(const std::chrono::milliseconds timeout) { render_timer_.setInterval(timeout); }

void TcpSession::OnRenderTimeout() {
    if (!receiver_ || !unacknowledged_frame_) {
        return;
    }
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(render_timer_.intervalAsDuration()).count();
    reporter_->Submit({report::Severity::kWarning, net::Endpoint(receiver_->Settings()),
                       "A frame was not drawn completely within " + std::to_string(seconds) + " s; the next one is requested anyway.",
                       "Models or textures may still be loading, or the window is minimized."});
    AcknowledgeFrame(*unacknowledged_frame_);
}

void TcpSession::StopReceiver() {
    receiver_.reset();
    unacknowledged_frame_.reset();
    render_timer_.stop();
}

}  // namespace vecosim::gui
