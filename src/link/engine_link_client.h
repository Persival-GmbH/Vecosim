// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_LINK_ENGINE_LINK_CLIENT_H_
#define VECOSIM_LINK_ENGINE_LINK_CLIENT_H_

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "link/engine_link.pb.h"
#include "link/gui_control_channel.h"
#include "link/session_token.h"
#include "net/message_socket.h"

namespace vecosim::link {

/**
 * @brief The GUI's control channel on a thread of its own: receives the engine's messages into a queue
 * and sends the commands handed to it. Qt-free; the GUI takes the received messages on its own thread.
 *
 * The thread owns the GuiControlChannel (ZeroMQ sockets belong to one thread). Commands given before the engine's Hello
 * arrived are kept and sent once it is known. A command the engine does not take (it is gone) is dropped: the end of the
 * engine process tells the GUI what happened.
 */
class EngineLinkClient {
   public:
    /// Called on the link thread when a receipt was queued and none was waiting before; must not block.
    using Notify = std::function<void()>;

    /**
     * @brief Binds the control channel on a free local port and starts the link thread.
     * @param factory Creates the socket; must outlive the client.
     * @param token The session token of this run.
     * @param engine Path of the engine executable, for the messages.
     * @param notify Called when receipts are waiting (TakeReceipts()).
     * @throws net::SocketError if the socket cannot be bound.
     */
    EngineLinkClient(net::SocketFactory& factory, SessionToken token, std::string engine, Notify notify);

    /// Stops the link thread and closes the socket.
    ~EngineLinkClient();
    EngineLinkClient(const EngineLinkClient&) = delete;
    EngineLinkClient(EngineLinkClient&&) = delete;
    EngineLinkClient& operator=(const EngineLinkClient&) = delete;
    EngineLinkClient& operator=(EngineLinkClient&&) = delete;

    /// @return The bound endpoint, passed to the engine (`--control`).
    [[nodiscard]] const std::string& Endpoint() const { return endpoint_; }

    /**
     * @brief Queues a command for the engine. Thread-safe.
     * @param message The command.
     */
    void Send(proto::ControlMessage message);

    /// @return The receipts (messages and problems) received since the last call, in order. Thread-safe.
    [[nodiscard]] std::vector<ControlReceipt> TakeReceipts();

    /**
     * @brief Counts the polls of the link thread that found nothing to receive. Once it has grown by two after the engine
     * process ended, every message the engine sent before has been received (so Finished is not taken for a crash).
     * @return The count. Thread-safe.
     */
    [[nodiscard]] std::uint64_t EmptyPolls() const { return empty_polls_; }

   private:
    void Loop();
    void Push(ControlReceipt receipt);

    std::unique_ptr<GuiControlChannel> channel_;  // link thread only after construction
    std::string endpoint_;
    std::string engine_;
    Notify notify_;
    std::mutex mutex_;
    std::deque<proto::ControlMessage> outgoing_;
    std::vector<ControlReceipt> receipts_;
    std::atomic<std::uint64_t> empty_polls_ {0};
    std::atomic<bool> stop_ {false};
    std::thread thread_;
};

}  // namespace vecosim::link

#endif  // VECOSIM_LINK_ENGINE_LINK_CLIENT_H_
