// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_VISUALIZER_NODE_H_
#define VECOSIM_ENGINE_VISUALIZER_NODE_H_

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "cosim/node.h"
#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "report/reporter.h"

namespace vecosim::engine {

/// One item for the 3D view: a message on a visualizer input, or the end of a tick.
struct VisualizerItem {
    /// Index of the visualizer input (OSMPIn[input + 1]); no value for the end of a tick.
    std::optional<std::size_t> input;
    /// Message: the time it belongs to, the end of its producer's step (cosim::OsiBuffer::Time()); end of a tick: the
    /// simulation time of the tick.
    cosim::Rational time;
    std::uint64_t tick = 0;       ///< The tick, counted from 1 (completed ticks, as cosim::RunStatus::ticks).
    cosim::OsiBufferPtr message;  ///< The message; null for the end of a tick.
};

/**
 * @brief Where the visualizer node sends its items: the engine link's data channel, mocked in tests. Called from the
 * node's send thread only.
 */
class VisualizerSink {
   public:
    VisualizerSink() = default;
    virtual ~VisualizerSink() = default;
    VisualizerSink(const VisualizerSink&) = delete;
    VisualizerSink(VisualizerSink&&) = delete;
    VisualizerSink& operator=(const VisualizerSink&) = delete;
    VisualizerSink& operator=(VisualizerSink&&) = delete;

    /**
     * @brief Sends an item, waiting while the receiver is behind.
     * @param item The item.
     * @param timeout Maximum waiting time.
     * @return False if the item could not be sent within the timeout; it is sent again later.
     * @throws std::exception if the link failed for good.
     */
    virtual bool Send(const VisualizerItem& item, std::chrono::milliseconds timeout) = 0;
};

/// Limits of the visualizer node's queue: it waits when either is reached.
struct VisualizerQueueLimits {
    std::size_t messages = 8;                        ///< Queued messages; tick ends do not count.
    std::size_t bytes = std::size_t {256} << 20;     ///< Bytes of the queued messages; a single larger message is still queued.
    std::chrono::milliseconds drain_timeout {2000};  ///< How long Shutdown() tries to send what is queued.
};

/// What a VisualizerNode is made of.
struct VisualizerNodeParts {
    std::string name;                                ///< Node name, the source of its reports.
    std::vector<cosim::PortDescriptor> inputs;       ///< The inputs OSMPIn[1], OSMPIn[2], ...
    std::unique_ptr<VisualizerSink> sink;            ///< Where the items go; not null.
    VisualizerQueueLimits limits;                    ///< Queue limits.
    std::function<bool()> stop_requested;            ///< Whether the run is to stop; ends a wait for queue space. Any thread.
    std::function<std::uint64_t()> completed_ticks;  ///< Ticks completed before the current one (cosim::RunStatus::ticks).
};

/**
 * @brief The built-in visualizer: an event-driven node that forwards every message on its inputs, and
 * the end of every tick with messages, to the GUI's 3D view.
 *
 * OnMessage() and OnTickEnd() put the items into a bounded queue; a send thread of the node takes them out and sends
 * them in order. When the queue is full (VisualizerQueueLimits), the engine thread waits, so no message is lost and the
 * simulation slows down to what the GUI receives; a stop request ends the wait, and the item is dropped.
 * Shutdown() sends what is queued, for at most the drain timeout, then ends the send thread.
 *
 * Messages are sent in the order of OnMessage() calls, which is the topological order within a tick, followed
 * by the end of the tick. Items are numbered with completed_ticks() + 1, the number of the tick once it is complete.
 *
 * A sink that fails for good is reported once as an Error; the next OnMessage() or OnTickEnd() then throws, so the run
 * stops.
 */
class VisualizerNode final : public cosim::Node {
   public:
    /**
     * @brief Creates the node; the send thread starts in Initialize().
     * @param parts Name, inputs, sink, limits and the run's state.
     * @param reporter Receives the node's reports; must outlive the node.
     * @throws std::invalid_argument if the sink or a callback is missing.
     */
    VisualizerNode(VisualizerNodeParts parts, report::Reporter& reporter);

    /// Ends the send thread if Shutdown() was not called.
    ~VisualizerNode() override;

    VisualizerNode(const VisualizerNode&) = delete;
    VisualizerNode(VisualizerNode&&) = delete;
    VisualizerNode& operator=(const VisualizerNode&) = delete;
    VisualizerNode& operator=(VisualizerNode&&) = delete;

    [[nodiscard]] std::string Name() const override { return name_; }

    [[nodiscard]] std::vector<cosim::PortDescriptor> Inputs() const override { return inputs_; }

    [[nodiscard]] std::vector<cosim::PortDescriptor> Outputs() const override { return {}; }

    [[nodiscard]] std::optional<cosim::Rational> Period() const override { return std::nullopt; }

    /// Starts the send thread.
    void Initialize(const cosim::InitContext& context) override;

    /// @return Nothing: the node has no outputs.
    std::vector<cosim::OsiBufferPtr> FinishInitialization(const std::vector<cosim::OsiBufferPtr>& inputs) override;

    /// Never called: the node has no period.
    cosim::StepOutcome Step(const std::vector<cosim::OsiBufferPtr>& inputs, const cosim::Rational& time, const cosim::Rational& step_size) override;

    /// Queues the message; waits while the queue is full.
    void OnMessage(std::size_t input, const cosim::OsiBufferPtr& message) override;

    /// Queues the end of the tick.
    void OnTickEnd(const cosim::Rational& time) override;

    /// Sends what is queued (at most the drain timeout), then ends the send thread.
    void Shutdown() noexcept override;

   private:
    void Enqueue(VisualizerItem item);
    void SendLoop() noexcept;
    bool SendFront(const VisualizerItem& item);
    void StopSending() noexcept;
    [[noreturn]] void ThrowLinkFailure() const;

    std::string name_;
    std::vector<cosim::PortDescriptor> inputs_;
    std::unique_ptr<VisualizerSink> sink_;
    VisualizerQueueLimits limits_;
    std::function<bool()> stop_requested_;
    std::function<std::uint64_t()> completed_ticks_;
    report::Reporter* reporter_;

    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<VisualizerItem> queue_;  // guarded by mutex_
    std::size_t queued_messages_ = 0;   // guarded by mutex_
    std::size_t queued_bytes_ = 0;      // guarded by mutex_
    bool abort_ = false;                // guarded by mutex_: the send thread ends at once
    bool failed_ = false;               // guarded by mutex_: the sink failed for good
    std::thread sender_;
};

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_VISUALIZER_NODE_H_
