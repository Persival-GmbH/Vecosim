// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_GUI_CONTROL_CHANNEL_H_
#define VECOSIM_LINK_GUI_CONTROL_CHANNEL_H_

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "link/engine_link.pb.h"
#include "link/session_token.h"
#include "net/message_socket.h"
#include "report/report.h"

namespace vecosim::link {

/// What GuiControlChannel::Receive() returns: a message of the engine, a problem to report, both or neither.
struct ControlReceipt {
    std::optional<proto::ControlMessage> message;  ///< A message of the verified engine.
    std::optional<report::Report> problem;         ///< A Warning (stray peer) or an Error (engine unusable, protocol error).
};

/**
 * @brief The GUI's end of the control channel: a bound ZeroMQ ROUTER socket that talks to exactly one
 * engine.
 *
 * Any local process can connect to the bound port. The channel therefore accepts nothing but a Hello with the session
 * token of this run until the engine is known; the sender of that Hello becomes the engine, and from then on messages of
 * other peers are ignored and commands go to the engine only (ZeroMQ routing IDs). Ignored messages are returned as a
 * Warning, which the caller reports (the reporter counts repeats). Used from one thread only.
 */
class GuiControlChannel {
   public:
    /**
     * @brief Binds the control socket on a free local port (`tcp://127.0.0.1:*`).
     * @param factory Creates the socket; must outlive the channel.
     * @param token The session token of this run.
     * @param engine Path of the engine executable, for the messages.
     * @throws net::SocketError if the socket cannot be bound.
     */
    GuiControlChannel(net::SocketFactory& factory, SessionToken token, std::string engine);

    /// @return The bound endpoint with its port, passed to the engine (`--control`).
    [[nodiscard]] std::string Endpoint() const;

    /// @return Whether the engine's Hello has been received, so that Send() can reach it.
    [[nodiscard]] bool HasEngine() const { return engine_peer_.has_value(); }

    /**
     * @brief Waits for the next message.
     *
     * - Before the engine is known, only a Hello with this run's token is accepted. Its sender becomes the engine; if its
     *   protocol version differs (CheckHello()), the Hello comes with an Error. Anything else is ignored with a Warning.
     * - Afterwards, messages of the engine are returned; one that cannot be read comes as an Error (a protocol error that
     *   ends the run). Messages of other peers are ignored with a Warning.
     *
     * @param timeout Maximum waiting time.
     * @return The receipt; empty if nothing arrived within the timeout.
     * @throws net::SocketError if receiving fails.
     */
    ControlReceipt Receive(std::chrono::milliseconds timeout);

    /**
     * @brief Sends a command to the engine.
     * @param message The command.
     * @param timeout Maximum waiting time while the engine's queue is full.
     * @return False if the engine is not known yet, no longer connected, or does not take the message within the timeout.
     * @throws net::SocketError if sending fails otherwise.
     */
    bool Send(const proto::ControlMessage& message, std::chrono::milliseconds timeout);

   private:
    [[nodiscard]] ControlReceipt FromUnknownPeer(const std::string& peer, const std::string& bytes);
    [[nodiscard]] report::Report StrayPeerWarning() const;

    std::unique_ptr<net::MessageSocket> socket_;
    SessionToken token_;
    std::string engine_;
    std::optional<std::string> engine_peer_;  // routing ID of the engine
};

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_GUI_CONTROL_CHANNEL_H_
