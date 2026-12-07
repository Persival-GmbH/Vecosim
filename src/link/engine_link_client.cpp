// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/engine_link_client.h"

#include <chrono>
#include <exception>
#include <optional>
#include <utility>

namespace vecosim::link {

namespace {

// How long one poll of the control socket waits; also the longest delay of a command.
constexpr std::chrono::milliseconds kPoll {10};

// How long sending a command may wait while the engine's queue is full.
constexpr std::chrono::milliseconds kSendTimeout {100};

}  // namespace

EngineLinkClient::EngineLinkClient(net::SocketFactory& factory, const SessionToken token, std::string engine, Notify notify)
    : channel_(std::make_unique<GuiControlChannel>(factory, token, engine)), endpoint_(channel_->Endpoint()), engine_(std::move(engine)), notify_(std::move(notify)) {
    thread_ = std::thread([this] { Loop(); });
}

EngineLinkClient::~EngineLinkClient() {
    stop_ = true;
    thread_.join();
}

void EngineLinkClient::Send(proto::ControlMessage message) {
    const std::lock_guard lock(mutex_);
    outgoing_.push_back(std::move(message));
}

std::vector<ControlReceipt> EngineLinkClient::TakeReceipts() {
    const std::lock_guard lock(mutex_);
    std::vector<ControlReceipt> receipts;
    receipts.swap(receipts_);
    return receipts;
}

void EngineLinkClient::Push(ControlReceipt receipt) {
    bool was_empty = false;
    {
        const std::lock_guard lock(mutex_);
        was_empty = receipts_.empty();
        receipts_.push_back(std::move(receipt));
    }
    if (was_empty && notify_) {
        notify_();
    }
}

void EngineLinkClient::Loop() {
    while (!stop_) {
        ControlReceipt receipt;
        std::deque<proto::ControlMessage> outgoing;
        try {
            receipt = channel_->Receive(kPoll);
        } catch (const std::exception& error) {
            receipt.problem = report::Report {report::Severity::kError, "engine", std::string("The control channel to the engine failed: ") + error.what(),
                                              "Restart Vecosim; if this repeats, check the firewall settings for connections on 127.0.0.1."};
            stop_ = true;
        }
        if (receipt.message || receipt.problem) {
            Push(std::move(receipt));
        } else {
            ++empty_polls_;
        }
        if (channel_->HasEngine()) {
            const std::lock_guard lock(mutex_);
            outgoing.swap(outgoing_);
        }
        for (const auto& message : outgoing) {
            try {
                // A command the engine does not take is dropped: it has ended, which the GUI learns from its process.
                static_cast<void>(channel_->Send(message, kSendTimeout));
            } catch (const std::exception& error) {
                Push(ControlReceipt {std::nullopt, report::Report {report::Severity::kError, "engine", std::string("A command could not be sent to the engine: ") + error.what(),
                                                                   "Stop the run and start it again; if this repeats, restart Vecosim."}});
                break;
            }
        }
    }
}

}  // namespace vecosim::link
