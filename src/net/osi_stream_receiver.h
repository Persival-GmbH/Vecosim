// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_NET_OSI_STREAM_RECEIVER_H_
#define VECOSIM_NET_OSI_STREAM_RECEIVER_H_

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "data/data_model.h"
#include "net/message_socket.h"
#include "net/osi_decoding.h"
#include "net/tcp_connection_settings.h"
#include "osi/message_arena_pool.h"
#include "report/reporter.h"

namespace vecosim::net {

/**
 * @brief State of a TCP input.
 */
enum class ReceiverState : std::uint8_t {
    kConnecting,  ///< The socket is being set up.
    kWaiting,     ///< Connected (asynchronously); no message received yet.
    kReceiving,   ///< Messages arrive.
    kNoData,      ///< No message arrived for the no-data timeout (ReceiverTimings).
    kFailed       ///< The socket cannot be set up, e.g. because of an invalid endpoint; the receiver has stopped.
};

/**
 * @brief Returns the status bar text of a TCP input state, e.g. "TCP connected to socket tcp://127.0.0.1:3456".
 * @param state The state.
 * @param endpoint The ZeroMQ endpoint.
 * @return The text.
 */
std::string StatusText(ReceiverState state, const std::string& endpoint);

/**
 * @brief Timings of the receiver; shortened in tests.
 */
struct ReceiverTimings {
    /// After this time without a message, a warning is reported; in client/server mode the socket is also reset.
    std::chrono::milliseconds no_data_timeout {std::chrono::seconds(5)};
    /// Longest wait for a message before the receiver checks whether it shall stop.
    std::chrono::milliseconds poll_interval {100};
};

/**
 * @brief Notifications of the receiver. Called on the receiver thread; they must return quickly and not call back into
 * the receiver, except TakeFrame() and Acknowledge().
 */
struct ReceiverCallbacks {
    std::function<void(ReceiverState)> state_changed;  ///< The state changed.
    std::function<void()> frame_available;             ///< A new frame can be taken with TakeFrame().
};

/**
 * @brief Receives OSI messages over TCP on its own thread.
 *
 * Wire format: one single-part ZeroMQ message is one serialized OSI message of the configured type, without a header.
 * Vecosim always connects; the sender binds. The receiver holds at most one frame: it fetches the next message only
 * after the consumer took the previous frame with TakeFrame(), so a slow consumer never builds a backlog.
 *
 * - Push/pull: while the consumer is busy, the socket keeps only the newest message, so the newest frame is shown and
 *   stale ones are skipped.
 * - Client/server: one "ready" request per frame, so the sender runs in lockstep and every frame is shown. The next
 *   request is sent only after the consumer took the frame and called Acknowledge(), e.g. once the frame was rendered
 *   completely; the receiver may wait for that as long as it takes. The no-data timeout only runs while a request is
 *   outstanding. A request socket cannot recover from a lost reply, so it is replaced after the no-data timeout (and
 *   every timeout after that): a sender that takes longer than the timeout for a message sees a new connection with a
 *   new request.
 *
 * Messages are normalized into SensorData on arenas of the receiver's osi::MessageArenaPool. The OSI version of the first message, and of the first message after
 * a pause, is checked. Unreadable messages, the pause of a stream and its resumption are reported through the
 * reporter; repeats are counted by the reporter. The frame time is the OSI timestamp relative to
 * the first message (it restarts when the timestamps jump back), or the receive time if the messages have no timestamp.
 * Frame indices count from 0 for the first frame.
 */
class OsiStreamReceiver {
   public:
    /**
     * @brief Starts receiving on a new thread.
     * @param settings Address, port, message type and pattern.
     * @param reporter Receives all problems.
     * @param socket_factory Creates the socket; owned by the receiver.
     * @param callbacks Notifications.
     * @param timings Timeouts.
     */
    OsiStreamReceiver(TcpConnectionSettings settings, std::shared_ptr<report::Reporter> reporter, std::unique_ptr<SocketFactory> socket_factory, ReceiverCallbacks callbacks,
                      ReceiverTimings timings = {});

    /// Stops the thread and closes the socket; waits up to one poll interval (ReceiverTimings) for the thread.
    ~OsiStreamReceiver();

    OsiStreamReceiver(const OsiStreamReceiver&) = delete;
    OsiStreamReceiver(OsiStreamReceiver&&) = delete;
    OsiStreamReceiver& operator=(const OsiStreamReceiver&) = delete;
    OsiStreamReceiver& operator=(OsiStreamReceiver&&) = delete;

    /**
     * @brief Takes the latest frame, which lets the receiver fetch the next message. Thread-safe.
     * @return The frame, or no value if there is no new frame.
     */
    std::optional<data::Frame> TakeFrame();

    /**
     * @brief Confirms that the consumer is done with the frame it took last, which lets the receiver request the next
     * message in client/server mode. Not needed in push/pull mode, where it has no effect. Thread-safe.
     */
    void Acknowledge();

    /// @return The settings the receiver was started with.
    [[nodiscard]] const TcpConnectionSettings& Settings() const;

   private:
    void Run();
    void Receive();
    std::unique_ptr<MessageSocket> ConnectSocket();
    bool WaitUntilReadyForNext();
    bool HandleMessage(const std::string& message, bool resumes_after_silence);
    void SetState(ReceiverState state);
    void Report(report::Severity severity, const std::string& message, const std::string& hint) const;

    TcpConnectionSettings settings_;
    std::string endpoint_;
    std::shared_ptr<report::Reporter> reporter_;
    std::unique_ptr<SocketFactory> socket_factory_;
    ReceiverCallbacks callbacks_;
    ReceiverTimings timings_;

    // Receiver thread only
    std::optional<ReceiverState> state_;
    VersionCheck version_check_;
    std::shared_ptr<osi::MessageArenaPool> pool_ = osi::MessageArenaPool::Create();  // the frames hold it
    std::optional<std::int64_t> time_origin_;
    std::chrono::steady_clock::time_point receive_origin_;
    std::size_t next_index_ = 0;

    // Shared with the consumer, guarded by mutex_
    std::mutex mutex_;
    std::condition_variable frame_taken_;
    std::optional<data::Frame> frame_;
    bool acknowledged_ = false;  ///< The consumer is done with the last frame (client/server mode).
    bool stop_ = false;

    std::thread thread_;  ///< Last member: started after all others are initialized.
};

}  // namespace vecosim::net

#endif  // VECOSIM_NET_OSI_STREAM_RECEIVER_H_
