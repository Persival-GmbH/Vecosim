// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_NET_MESSAGE_SOCKET_H_
#define VECOSIM_NET_MESSAGE_SOCKET_H_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "net/tcp_connection_settings.h"

namespace vecosim::net {

/**
 * @brief Error of a message socket, e.g. an invalid endpoint.
 */
class SocketError : public std::runtime_error {
   public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief The sockets of the link between the GUI and the engine process. The GUI binds both channels on
 * a random local port, the engine connects to them.
 */
enum class EngineSocket : std::uint8_t {
    /// Control channel, GUI side: ZMQ_ROUTER. Every received message starts with the routing ID of its peer, and every
    /// sent message must start with the routing ID of the receiving peer; sending to an unknown peer fails. So the GUI
    /// answers only the engine it has verified, and a stray local peer never receives its commands.
    kGuiControl,
    kEngineControl,  ///< Control channel, engine side: ZMQ_DEALER; status out, commands in, both at any time.
    kGuiData,        ///< Data channel, GUI side: ZMQ_PULL without conflation, so no message is lost.
    kEngineData,     ///< Data channel, engine side: ZMQ_PUSH; sending waits while the GUI is behind.
};

/**
 * @brief A ZeroMQ-style message socket; implemented with ZeroMQ, mocked in tests. Used from one thread only.
 *
 * The TCP input connects to a sender and receives single-part messages. The engine link (EngineSocket) also
 * binds, sends, and sends and receives multi-part messages.
 */
class MessageSocket {
   public:
    MessageSocket() = default;
    virtual ~MessageSocket() = default;
    MessageSocket(const MessageSocket&) = delete;
    MessageSocket(MessageSocket&&) = delete;
    MessageSocket& operator=(const MessageSocket&) = delete;
    MessageSocket& operator=(MessageSocket&&) = delete;

    /**
     * @brief Connects to a sender. Connecting is asynchronous: an unreachable sender is not an error, the socket keeps
     * trying in the background.
     * @param endpoint ZeroMQ endpoint, e.g. "tcp://127.0.0.1:3456".
     * @throws SocketError if the endpoint is invalid.
     */
    virtual void Connect(const std::string& endpoint) = 0;

    /**
     * @brief Binds to a local endpoint; the actual endpoint is then available from LastEndpoint().
     * @param endpoint ZeroMQ endpoint, e.g. "tcp://127.0.0.1:*" for a free port chosen by the operating system.
     * @throws SocketError if the endpoint is invalid or cannot be bound.
     */
    virtual void Bind(const std::string& endpoint) = 0;

    /// @return The endpoint of the last Bind() with the actual port, e.g. "tcp://127.0.0.1:41234"; empty if none.
    [[nodiscard]] virtual std::string LastEndpoint() const = 0;

    /**
     * @brief Sends a message without waiting.
     * @param message The message.
     * @return False if the message cannot be sent now or the socket type does not send.
     */
    virtual bool Send(std::string_view message) = 0;

    /**
     * @brief Waits for the next message.
     * @param timeout Maximum waiting time.
     * @return The message, or no value if none arrived within the timeout.
     * @throws SocketError if receiving fails.
     */
    virtual std::optional<std::string> Receive(std::chrono::milliseconds timeout) = 0;

    /**
     * @brief Sends a multi-part message, which the peer receives completely or not at all; waits while it cannot be sent
     * (e.g. at the high water mark).
     * @param parts The parts, at least one.
     * @param timeout Maximum waiting time.
     * @return False if the message could not be sent within the timeout, the socket type does not send, or (for the GUI's
     *         control socket) the routing ID in the first part names no connected peer.
     * @throws SocketError if sending fails otherwise.
     */
    virtual bool SendParts(const std::vector<std::string_view>& parts, std::chrono::milliseconds timeout) = 0;

    /**
     * @brief Waits for the next message with all its parts.
     * @param timeout Maximum waiting time.
     * @return The parts, or no value if no message arrived within the timeout or the message had more parts than the
     *         socket accepts (it is dropped).
     * @throws SocketError if receiving fails.
     */
    virtual std::optional<std::vector<std::string>> ReceiveParts(std::chrono::milliseconds timeout) = 0;
};

/**
 * @brief Creates message sockets for a message pattern. Must outlive the sockets it created.
 */
class SocketFactory {
   public:
    SocketFactory() = default;
    virtual ~SocketFactory() = default;
    SocketFactory(const SocketFactory&) = delete;
    SocketFactory(SocketFactory&&) = delete;
    SocketFactory& operator=(const SocketFactory&) = delete;
    SocketFactory& operator=(SocketFactory&&) = delete;

    /**
     * @brief Creates an unconnected socket.
     * @param pattern The message pattern; Vecosim's side of it.
     * @return The socket.
     */
    virtual std::unique_ptr<MessageSocket> Create(MessagePattern pattern) = 0;

    /**
     * @brief Creates an unbound, unconnected socket of the engine link.
     * @param socket Which socket.
     * @return The socket.
     */
    virtual std::unique_ptr<MessageSocket> CreateEngineSocket(EngineSocket socket) = 0;
};

/**
 * @brief Creates the ZeroMQ socket factory. It holds one ZeroMQ context.
 *
 * - Push/pull: a ZMQ_PULL socket with ZMQ_CONFLATE, so it keeps only the newest message while Vecosim is busy and the
 *   sender is never blocked.
 * - Client/server: a ZMQ_REQ socket; Vecosim sends kReadyRequest and receives one message per reply.
 *
 * Both sockets use ZMQ_LINGER 0, so closing never waits for unsent requests.
 *
 * Engine link sockets (EngineSocket): ZMQ_ROUTER (GUI, with ZMQ_ROUTER_MANDATORY) and ZMQ_DEALER (engine)
 * for control; ZMQ_PUSH and ZMQ_PULL for data, each with a high water mark of kEngineDataHighWaterMark messages and
 * without conflation, so a full receiver makes the sender wait instead of losing messages. The GUI's sockets
 * use ZMQ_LINGER 0, so the GUI never waits for a dead engine; the engine's sockets linger up to kEngineLinger, so its
 * last messages reach the GUI before it exits.
 *
 * Received message parts larger than 1 GiB are refused (ZMQ_MAXMSGSIZE), on the control channel larger than 1 MiB. An
 * engine link socket also drops received messages with more parts than its protocol has (kMaximumEngineMessageParts,
 * and one more for the routing ID of the GUI's control socket), so a stray local peer cannot make it collect unbounded
 * multi-part messages; ReceiveParts() then returns no value, as on a timeout.
 *
 * @return The factory.
 * @throws SocketError if ZeroMQ cannot be initialized.
 */
std::unique_ptr<SocketFactory> CreateZmqSocketFactory();

/// High water mark of both ends of the engine's data channel. ZeroMQ counts message parts, so a two-part
/// message takes two of them.
inline constexpr int kEngineDataHighWaterMark = 4;

/// Most parts of a message on the engine link: a data header and the OSI message.
inline constexpr std::size_t kMaximumEngineMessageParts = 2;

/// How long the engine's sockets try to deliver unsent messages when they are closed.
inline constexpr std::chrono::milliseconds kEngineLinger {2000};

}  // namespace vecosim::net

#endif  // VECOSIM_NET_MESSAGE_SOCKET_H_
