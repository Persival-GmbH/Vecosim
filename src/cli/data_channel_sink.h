// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_CLI_DATA_CHANNEL_SINK_H_
#define VECOSIM_CLI_DATA_CHANNEL_SINK_H_

#include <chrono>
#include <memory>

#include "engine/visualizer_node.h"
#include "link/session_token.h"
#include "net/message_socket.h"

namespace vecosim::cli {

/**
 * @brief The visualizer node's link to the GUI: sends its items on the data channel, a message as a DataHeader
 * with a FrameHeader followed by the OSI bytes as they are (no re-serialization), the end of a tick as a DataHeader with a
 * TickEnd. Every header carries the session token.
 */
class DataChannelSink final : public engine::VisualizerSink {
   public:
    /**
     * @param socket The engine's data socket (net::EngineSocket::kEngineData), connected to the GUI.
     * @param token The session token of the run.
     */
    DataChannelSink(std::unique_ptr<net::MessageSocket> socket, const link::SessionToken& token) : socket_(std::move(socket)), token_(token) {}

    /// @copydoc engine::VisualizerSink::Send
    bool Send(const engine::VisualizerItem& item, std::chrono::milliseconds timeout) override;

   private:
    std::unique_ptr<net::MessageSocket> socket_;
    link::SessionToken token_;
};

}  // namespace vecosim::cli

#endif  // VECOSIM_CLI_DATA_CHANNEL_SINK_H_
