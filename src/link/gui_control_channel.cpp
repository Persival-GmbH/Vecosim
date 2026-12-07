// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/gui_control_channel.h"

#include <utility>
#include <vector>

#include "link/engine_link.h"

namespace vecosim::link {

namespace {

constexpr const char* kEngineSource = "engine";

// Messages on the control socket: the peer's routing ID and one control message.
constexpr std::size_t kControlParts = 2;

}  // namespace

GuiControlChannel::GuiControlChannel(net::SocketFactory& factory, SessionToken token, std::string engine)
    : socket_(factory.CreateEngineSocket(net::EngineSocket::kGuiControl)), token_(token), engine_(std::move(engine)) {
    socket_->Bind("tcp://127.0.0.1:*");
}

std::string GuiControlChannel::Endpoint() const { return socket_->LastEndpoint(); }

ControlReceipt GuiControlChannel::Receive(const std::chrono::milliseconds timeout) {
    const std::optional<std::vector<std::string>> parts = socket_->ReceiveParts(timeout);
    if (!parts) {
        return {};
    }
    if (parts->size() != kControlParts) {
        return {std::nullopt, StrayPeerWarning()};
    }
    const std::string& peer = parts->front();
    const std::string& bytes = parts->back();
    if (!engine_peer_) {
        return FromUnknownPeer(peer, bytes);
    }
    if (peer != *engine_peer_) {
        return {std::nullopt, StrayPeerWarning()};
    }
    std::optional<proto::ControlMessage> message = DecodeControlMessage(bytes);
    if (!message) {
        return {std::nullopt, report::Report {report::Severity::kError, kEngineSource, "The engine \"" + engine_ + "\" sent a message that cannot be read.",
                                              "The engine does not belong to this Vecosim; reinstall Vecosim."}};
    }
    return {std::move(message), std::nullopt};
}

bool GuiControlChannel::Send(const proto::ControlMessage& message, const std::chrono::milliseconds timeout) {
    if (!engine_peer_) {
        return false;
    }
    const std::string bytes = Encode(message);
    return socket_->SendParts({*engine_peer_, bytes}, timeout);
}

ControlReceipt GuiControlChannel::FromUnknownPeer(const std::string& peer, const std::string& bytes) {
    std::optional<proto::ControlMessage> message = DecodeControlMessage(bytes);
    if (!message || message->body_case() != proto::ControlMessage::kHello || !token_.Matches(message->hello().token())) {
        return {std::nullopt, StrayPeerWarning()};
    }
    // The token proves that this is the engine of this run, whatever its version.
    engine_peer_ = peer;
    std::optional<report::Report> problem = CheckHello(message->hello(), token_, engine_);
    return {std::move(message), std::move(problem)};
}

report::Report GuiControlChannel::StrayPeerWarning() const {
    return report::Report {
        report::Severity::kWarning, kEngineSource, "A message from another program on the engine's control port was ignored.",
        "Another program on this computer connected to the port of the engine \"" + engine_ + "\"; the simulation is not affected. If this repeats, find and close that program."};
}

}  // namespace vecosim::link
