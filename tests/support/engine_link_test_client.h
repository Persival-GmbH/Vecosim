// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_ENGINE_LINK_TEST_CLIENT_H_
#define VECOSIM_TESTS_SUPPORT_ENGINE_LINK_TEST_CLIENT_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "link/engine_link.h"
#include "link/gui_control_channel.h"
#include "link/session_token.h"
#include "net/message_socket.h"
#include "report/report.h"

namespace vecosim::test {

/// A message of the data channel as the test client received it.
struct EngineDataItem {
    link::proto::DataHeader header;  ///< The header.
    std::string osi;                 ///< The serialized OSI message; empty for a tick end.
};

/// @return A Load command.
inline link::proto::ControlMessage LoadCommand() {
    link::proto::ControlMessage message;
    message.mutable_load();
    return message;
}

/// @return A Run command.
inline link::proto::ControlMessage RunCommand() {
    link::proto::ControlMessage message;
    message.mutable_run();
    return message;
}

/// @return A Pause command.
inline link::proto::ControlMessage PauseCommand() {
    link::proto::ControlMessage message;
    message.mutable_pause();
    return message;
}

/// @return A Stop command.
inline link::proto::ControlMessage StopCommand() {
    link::proto::ControlMessage message;
    message.mutable_stop();
    return message;
}

/// @return A Step command: until the visualizer input received a message, or one tick without an input.
inline link::proto::ControlMessage StepCommand(const std::optional<std::uint32_t> input = std::nullopt) {
    link::proto::ControlMessage message;
    link::proto::Step& step = *message.mutable_step();
    if (input) {
        step.set_input(*input);
    }
    return message;
}

/// @return A SetPacing command.
inline link::proto::ControlMessage PacingCommand(const link::proto::Pacing pacing) {
    link::proto::ControlMessage message;
    message.mutable_set_pacing()->set_pacing(pacing);
    return message;
}

/// @return Whether the message is a StateChanged to the state.
inline bool IsState(const link::proto::ControlMessage& message, const link::proto::EngineState state) {
    return message.has_state_changed() && message.state_changed().state() == state;
}

/**
 * @brief Plays the GUI's role on the engine link in tests (Qt-free): binds the control channel (link::GuiControlChannel)
 * and the data channel on free local ports, receives on two threads of its own and records everything. Commands are
 * handed to the control thread, which owns the control socket.
 */
class EngineLinkTestClient {
   public:
    /// Binds both channels and starts receiving.
    EngineLinkTestClient() : factory_(net::CreateZmqSocketFactory()), token_(link::SessionToken::Random()) {
        control_ = std::make_unique<link::GuiControlChannel>(*factory_, token_, "vecosim-cli");
        data_ = factory_->CreateEngineSocket(net::EngineSocket::kGuiData);
        data_->Bind("tcp://127.0.0.1:*");
        control_thread_ = std::thread([this] { ControlLoop(); });
        data_thread_ = std::thread([this] { DataLoop(); });
    }

    ~EngineLinkTestClient() {
        stop_ = true;
        control_thread_.join();
        data_thread_.join();
    }

    EngineLinkTestClient(const EngineLinkTestClient&) = delete;
    EngineLinkTestClient(EngineLinkTestClient&&) = delete;
    EngineLinkTestClient& operator=(const EngineLinkTestClient&) = delete;
    EngineLinkTestClient& operator=(EngineLinkTestClient&&) = delete;

    [[nodiscard]] std::string ControlEndpoint() const { return control_->Endpoint(); }

    [[nodiscard]] std::string DataEndpoint() const { return data_->LastEndpoint(); }

    [[nodiscard]] const link::SessionToken& Token() const { return token_; }

    /// Queues a command for the engine; sent once the engine's Hello has arrived.
    void Send(link::proto::ControlMessage message) {
        const std::lock_guard lock(mutex_);
        outgoing_.push_back(std::move(message));
    }

    /// Stops or resumes reading the data channel, so the engine's queue fills up.
    void PauseData(const bool paused) { data_paused_ = paused; }

    /// Waits this long after every data message, a slow GUI.
    void SetDataDelay(const std::chrono::milliseconds delay) { data_delay_ms_ = delay.count(); }

    /// @return The control messages received so far.
    [[nodiscard]] std::vector<link::proto::ControlMessage> Messages() const {
        const std::lock_guard lock(mutex_);
        return messages_;
    }

    /// @return The problems the control channel reported (stray peers, version mismatch).
    [[nodiscard]] std::vector<report::Report> Problems() const {
        const std::lock_guard lock(mutex_);
        return problems_;
    }

    /// @return The data messages received so far.
    [[nodiscard]] std::vector<EngineDataItem> Data() const {
        const std::lock_guard lock(mutex_);
        return data_items_;
    }

    /**
     * @brief Waits for a control message.
     * @param predicate Which message.
     * @param timeout Maximum waiting time.
     * @return The first received message that matches, or no value.
     */
    std::optional<link::proto::ControlMessage> WaitFor(const std::function<bool(const link::proto::ControlMessage&)>& predicate,
                                                       const std::chrono::milliseconds timeout = kDefaultTimeout) {
        std::unique_lock lock(mutex_);
        std::optional<link::proto::ControlMessage> found;
        changed_.wait_for(lock, timeout, [&] {
            for (const auto& message : messages_) {
                if (predicate(message)) {
                    found = message;
                    return true;
                }
            }
            return false;
        });
        return found;
    }

    /// Waits for a StateChanged to a state.
    std::optional<link::proto::ControlMessage> WaitForState(const link::proto::EngineState state, const std::chrono::milliseconds timeout = kDefaultTimeout) {
        return WaitFor([state](const auto& message) { return IsState(message, state); }, timeout);
    }

    /// Waits for Finished.
    std::optional<link::proto::Finished> WaitForFinished(const std::chrono::milliseconds timeout = kDefaultTimeout) {
        const auto message = WaitFor([](const auto& item) { return item.has_finished(); }, timeout);
        return message ? std::optional<link::proto::Finished>(message->finished()) : std::nullopt;
    }

    /**
     * @brief Waits until the data messages fulfill a condition.
     * @param predicate The condition on all data messages so far.
     * @param timeout Maximum waiting time.
     * @return Whether the condition was fulfilled in time.
     */
    bool WaitForData(const std::function<bool(const std::vector<EngineDataItem>&)>& predicate, const std::chrono::milliseconds timeout = kDefaultTimeout) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, timeout, [&] { return predicate(data_items_); });
    }

    /// Default waiting time of the Wait functions.
    static constexpr std::chrono::milliseconds kDefaultTimeout {20000};

   private:
    static constexpr std::chrono::milliseconds kPoll {10};

    void ControlLoop() {
        while (!stop_) {
            const link::ControlReceipt receipt = control_->Receive(kPoll);
            std::vector<link::proto::ControlMessage> outgoing;
            {
                const std::lock_guard lock(mutex_);
                if (receipt.message) {
                    messages_.push_back(*receipt.message);
                }
                if (receipt.problem) {
                    problems_.push_back(*receipt.problem);
                }
                if (control_->HasEngine()) {
                    outgoing.assign(outgoing_.begin(), outgoing_.end());
                    outgoing_.clear();
                }
            }
            changed_.notify_all();
            for (const auto& message : outgoing) {
                control_->Send(message, kPoll);
            }
        }
    }

    void DataLoop() {
        while (!stop_) {
            if (data_paused_) {
                std::this_thread::sleep_for(kPoll);
                continue;
            }
            auto parts = data_->ReceiveParts(kPoll);
            if (!parts) {
                continue;
            }
            EngineDataItem item;
            const auto header = link::DecodeDataHeader(parts->front());
            if (!header) {
                continue;
            }
            item.header = *header;
            if (parts->size() > 1) {
                item.osi = std::move(parts->back());
            }
            {
                const std::lock_guard lock(mutex_);
                data_items_.push_back(std::move(item));
            }
            changed_.notify_all();
            std::this_thread::sleep_for(std::chrono::milliseconds(data_delay_ms_.load()));
        }
    }

    std::unique_ptr<net::SocketFactory> factory_;
    link::SessionToken token_;
    std::unique_ptr<link::GuiControlChannel> control_;  // control thread only, after construction
    std::unique_ptr<net::MessageSocket> data_;          // data thread only, after construction
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<link::proto::ControlMessage> outgoing_;
    std::vector<link::proto::ControlMessage> messages_;
    std::vector<report::Report> problems_;
    std::vector<EngineDataItem> data_items_;
    std::atomic<bool> stop_ {false};
    std::atomic<bool> data_paused_ {false};
    std::atomic<std::int64_t> data_delay_ms_ {0};
    std::thread control_thread_;
    std::thread data_thread_;
};

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_ENGINE_LINK_TEST_CLIENT_H_
