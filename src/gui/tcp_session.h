// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_TCP_SESSION_H_
#define VECOSIM_GUI_TCP_SESSION_H_

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>

#include <QObject>
#include <QString>
#include <QTimer>

#include "data/data_model.h"
#include "gui/frame_metatype.h"
#include "net/message_socket.h"
#include "net/osi_stream_receiver.h"
#include "net/tcp_connection_settings.h"
#include "report/reporter.h"

namespace vecosim::gui {

/**
 * @brief Shows an OSI stream received over TCP: owns the receiver and the data model.
 *
 * Lives in the GUI thread; the receiver runs on its own thread. A new frame is announced by FrameChanged().
 * At most one frame notification is queued at a time and the receiver holds at most one frame, so a slow GUI never
 * builds a backlog: in push/pull mode it shows the newest frame, in client/server mode the sender waits for it.
 *
 * In client/server mode, the next message is requested only after AcknowledgeFrame() for the current frame, which the
 * main window calls once the 3D view has drawn that frame completely (all models, textures and the sky). So that the
 * stream cannot stall, e.g. while the window is minimized and nothing is drawn, a frame is acknowledged automatically
 * after the render timeout (SetRenderTimeout(), 60 s by default) with a warning.
 */
class TcpSession : public QObject {
    Q_OBJECT

   public:
    /// Creates the socket factory of a connection; replaced in tests.
    using SocketFactoryProvider = std::function<std::unique_ptr<net::SocketFactory>()>;

    /**
     * @brief Creates the session without a connection.
     * @param reporter Receives all problems.
     * @param parent Optional Qt parent.
     * @param socket_factories Creates the socket factory of every connection; empty for ZeroMQ.
     * @param timings Timeouts of the receiver.
     */
    explicit TcpSession(std::shared_ptr<report::Reporter> reporter, QObject* parent = nullptr, SocketFactoryProvider socket_factories = {}, net::ReceiverTimings timings = {});
    ~TcpSession() override;
    TcpSession(const TcpSession&) = delete;
    TcpSession(TcpSession&&) = delete;
    TcpSession& operator=(const TcpSession&) = delete;
    TcpSession& operator=(TcpSession&&) = delete;

    /**
     * @brief Connects to a sender, replacing the current connection. Emits Connected() and StatusChanged().
     * @param settings Address, port, message type and pattern.
     */
    void Connect(const net::TcpConnectionSettings& settings);

    /// @brief Closes the connection, if any. Emits StatusChanged() and Disconnected().
    void Disconnect();

    /**
     * @brief Confirms that a frame was rendered completely, which requests the next message in client/server mode.
     * Acknowledgements of other frames than the current one, e.g. of an older connection, are ignored.
     * @param index Index of the frame (data::Frame::index).
     */
    void AcknowledgeFrame(std::size_t index);

    /**
     * @brief Sets how long a frame may take to be rendered completely before it is acknowledged anyway.
     * @param timeout The timeout.
     */
    void SetRenderTimeout(std::chrono::milliseconds timeout);

    /// @return True while a connection is set, also while no data arrives.
    [[nodiscard]] bool IsActive() const;

    /// @return The settings of the current connection, or no value without connection.
    [[nodiscard]] std::optional<net::TcpConnectionSettings> Settings() const;

    /// @return The data model with the current frame of the stream.
    [[nodiscard]] const data::DataModel& Model() const;

   signals:
    /**
     * @brief Emitted when a connection was set.
     * @param endpoint The ZeroMQ endpoint, e.g. "tcp://127.0.0.1:3456".
     */
    void Connected(const QString& endpoint);

    /**
     * @brief Emitted when the state of the connection changed.
     * @param text Status bar text, e.g. "TCP connected to socket tcp://127.0.0.1:3456".
     */
    void StatusChanged(const QString& text);

    /// Emitted when the connection cannot be set up; the reason was reported and the session has no connection anymore.
    void ConnectionFailed();

    /// Emitted when the user closed the connection.
    void Disconnected();

    /**
     * @brief Emitted when a frame arrived and the data model was updated. Index 0 is the first frame of a connection.
     * @param frame The frame.
     */
    void FrameChanged(const vecosim::data::Frame& frame);

   private:
    void OnStateChanged(quint64 generation, net::ReceiverState state);
    void OnFrameAvailable(quint64 generation);
    void StopReceiver();
    void OnRenderTimeout();

    std::shared_ptr<report::Reporter> reporter_;
    SocketFactoryProvider socket_factories_;
    net::ReceiverTimings timings_;
    std::unique_ptr<net::OsiStreamReceiver> receiver_;
    data::DataModel model_;
    std::optional<data::StreamId> stream_;
    quint64 generation_ = 0;  ///< Incremented per connection; notifications of older connections are dropped.
    std::atomic<bool> frame_notification_pending_ {false};
    std::optional<std::size_t> unacknowledged_frame_;  ///< Index of the shown frame not yet acknowledged.
    QTimer render_timer_;                              ///< Acknowledges a frame that is not rendered completely in time.
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_TCP_SESSION_H_
