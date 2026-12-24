// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_ENGINE_STREAM_RECEIVER_H_
#define VECOSIM_LINK_ENGINE_STREAM_RECEIVER_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "osi_sensordata.pb.h"

#include "cosim/rational.h"
#include "link/engine_link.pb.h"
#include "link/session_token.h"
#include "net/message_socket.h"
#include "net/osi_decoding.h"
#include "osi/message_arena_pool.h"
#include "osi/osi_message_type.h"
#include "report/reporter.h"

namespace vecosim::link {

/// The newest message of one visualizer input, decoded and normalized.
struct LiveFrame {
    cosim::Rational time;                          ///< Simulation time the message belongs to (FrameHeader.time).
    std::uint64_t tick = 0;                        ///< The tick that delivered it.
    std::shared_ptr<const osi3::SensorData> data;  ///< The normalized message; shared, immutable.
};

/// One received message: the visualizer input (StreamInfo.input) and the message.
struct InputFrame {
    std::uint32_t input = 0;  ///< The visualizer input.
    LiveFrame frame;          ///< The message.
};

/**
 * @brief What changed since the last update: the messages of the complete ticks since then (the newest
 * complete frame set is drawn, data::DataModel::AddFrame() keeps the streams in step).
 */
struct FrameSetUpdate {
    std::uint64_t tick = 0;                     ///< The last complete tick.
    cosim::Rational time;                       ///< Its simulation time (TickEnd.time).
    std::map<std::uint32_t, LiveFrame> frames;  ///< The newest message per visualizer input (StreamInfo.input).

    /// Every message tick by tick, within a tick in the order of the inputs, at most EngineStreamReceiver::kMaximumUpdateMessages: while the GUI does
    /// not take the update, the oldest are dropped (the newest of every input stays in `frames`).
    std::vector<InputFrame> messages;
};

/**
 * @brief The GUI's end of the engine's data channel on threads of its own.
 *
 * Owns the bound PULL socket. The receive thread reads every message (nothing is dropped on the way) and checks
 * its header and session token. The OSI messages are decoded and normalized on kDecodeThreads worker threads
 * into arenas of a osi::MessageArenaPool per stream, so a large message does not hold up the next one. The decoded
 * messages are then applied strictly in receive order: the OSI version is checked once per stream, and the
 * messages of a tick are collected until its TickEnd, so the GUI only sees complete ticks. Complete ticks are merged
 * into one waiting update, which the GUI takes with TakeUpdate(); a slow GUI thus draws the newest complete frame set
 * without a backlog.
 *
 * At most kMaximumInFlightMessages messages are received but not yet applied; while that many are, the receive thread
 * reads nothing more, so the socket's high water mark makes the engine wait (lossless).
 *
 * A message that cannot be used is dropped with a Warning (deduplicated by the reporter): a header that is too
 * large or cannot be read, a wrong token, a wrong number of parts, an unknown input, or an OSI message that cannot be
 * decoded. Messages of a tick without TickEnd (interrupted by a stop or a failure) are discarded.
 */
class EngineStreamReceiver {
   public:
    /// Called on one of the receiver's threads, possibly concurrently, when an update is waiting and none was before,
    /// and when the channel failed; must be thread-safe and must not block.
    using Notify = std::function<void()>;

    /// Decodes and normalizes one OSI message of a stream into its pool (net::Decode()); called on the worker threads.
    using Decoder = std::function<std::variant<net::DecodedMessage, net::DecodeError>(std::string_view bytes, osi::OsiMessageType type, osi::MessageArenaPool& pool)>;

    /// Most messages an update keeps (FrameSetUpdate::messages); bounds the memory while the GUI thread is busy.
    static constexpr std::size_t kMaximumUpdateMessages = 64;

    /// Largest data header accepted; real headers have a few dozen bytes.
    static constexpr std::size_t kMaximumHeaderSize = 1024;

    /// Number of worker threads that decode OSI messages, so this many messages can be decoded at the same time.
    static constexpr std::size_t kDecodeThreads = 2;

    /// Most messages (frames and tick ends) received but not yet applied; bounds the memory and keeps backpressure.
    static constexpr std::size_t kMaximumInFlightMessages = 4;

    /**
     * @brief Starts receiving.
     * @param socket The bound data socket (net::EngineSocket::kGuiData); used by the receive thread only from now on.
     * @param token The session token of this run.
     * @param reporter Receives the problems.
     * @param notify Called when an update is waiting.
     * @param decoder Decodes the OSI messages; net::Decode() if empty. Replaced in tests.
     */
    EngineStreamReceiver(std::unique_ptr<net::MessageSocket> socket, SessionToken token, std::shared_ptr<report::Reporter> reporter, Notify notify, Decoder decoder = {});

    /// Stops the threads, abandons the messages not yet applied, and closes the socket.
    ~EngineStreamReceiver();
    EngineStreamReceiver(const EngineStreamReceiver&) = delete;
    EngineStreamReceiver(EngineStreamReceiver&&) = delete;
    EngineStreamReceiver& operator=(const EngineStreamReceiver&) = delete;
    EngineStreamReceiver& operator=(EngineStreamReceiver&&) = delete;

    /// @return The bound endpoint, passed to the engine (`--data`).
    [[nodiscard]] const std::string& Endpoint() const { return endpoint_; }

    /**
     * @brief Sets the streams of the run (Loaded.streams); messages of other inputs are dropped. Thread-safe.
     * @param streams The streams.
     */
    void SetStreams(const std::vector<proto::StreamInfo>& streams);

    /// @return The waiting update, or no value. Thread-safe.
    [[nodiscard]] std::optional<FrameSetUpdate> TakeUpdate();

    /// @return Whether the data channel failed; nothing is received any more. True only once the Error is reported, so a
    /// caller that sees it finds the report. Thread-safe.
    [[nodiscard]] bool Failed() const { return failure_reported_; }

    /// @return When the last message arrived; the start time before the first. Thread-safe.
    [[nodiscard]] std::chrono::steady_clock::time_point LastMessageTime() const;

   private:
    struct Stream {
        std::string name;  // producer node and port, the source of reports
        osi::OsiMessageType type = osi::OsiMessageType::kSensorData;
        net::VersionCheck version_check;
        std::shared_ptr<osi::MessageArenaPool> pool;  // learns the size of this stream's messages
    };

    // A received message that is not applied yet: a frame, decoded by a worker, or a tick end.
    struct Pending {
        enum class State : std::uint8_t { kWaiting, kDecoding, kReady };
        State state = State::kReady;
        bool tick_end = false;
        std::uint32_t input = 0;
        std::uint64_t tick = 0;
        cosim::Rational time;
        std::string name;
        osi::OsiMessageType type = osi::OsiMessageType::kSensorData;
        std::shared_ptr<osi::MessageArenaPool> pool;
        std::string bytes;
        std::variant<net::DecodedMessage, net::DecodeError> decoded = net::DecodeError::kEmpty;
    };

    void Loop();
    void DecodeLoop();
    void Handle(std::vector<std::string>& parts);
    void HandleFrame(const proto::FrameHeader& header, std::string bytes);
    void HandleTickEnd(const proto::TickEnd& tick_end);
    void Enqueue(std::unique_ptr<Pending> pending);
    void ApplyReady(std::unique_lock<std::mutex>& lock);
    void Apply(Pending& pending);
    void ApplyFrame(Pending& pending);
    void ApplyTickEnd(const Pending& pending);
    void Fail(const std::string& what) noexcept;
    void Warn(const std::string& message, const std::string& hint);

    std::unique_ptr<net::MessageSocket> socket_;  // receive thread only after construction
    std::string endpoint_;
    SessionToken token_;
    std::shared_ptr<report::Reporter> reporter_;
    Notify notify_;
    Decoder decoder_;

    mutable std::mutex mutex_;
    std::map<std::uint32_t, Stream> streams_;
    std::optional<FrameSetUpdate> update_;
    std::chrono::steady_clock::time_point last_message_;

    // The messages not yet applied, in receive order, guarded by queue_mutex_. A worker decodes a message outside the
    // lock while it is kDecoding; the elements stay in place until they are applied.
    std::mutex queue_mutex_;
    std::condition_variable work_;   // a message waits for a worker, or stop
    std::condition_variable space_;  // a message was applied, or stop
    std::deque<std::unique_ptr<Pending>> queue_;
    std::size_t in_flight_ = 0;  // received but not applied yet: queued or being applied
    bool applying_ = false;      // one thread at a time applies, so the messages are applied in order
    bool stop_ = false;

    // Only the thread that applies (applying_): the messages of the tick being received.
    std::uint64_t collecting_tick_ = 0;
    std::map<std::uint32_t, LiveFrame> collecting_;

    std::atomic<bool> failed_ {false};            ///< Set first, to stop receiving and applying at once.
    std::atomic<bool> failure_reported_ {false};  ///< Set after the Error is reported; what Failed() returns.
    std::thread thread_;
    std::vector<std::thread> workers_;
};

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_ENGINE_STREAM_RECEIVER_H_
