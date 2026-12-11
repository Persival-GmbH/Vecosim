// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_TRACE_PLAYER_NODE_H_
#define VECOSIM_ENGINE_TRACE_PLAYER_NODE_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cosim/node.h"
#include "cosim/rational.h"
#include "engine/trace_source.h"
#include "report/reporter.h"

namespace vecosim::engine {

/**
 * @brief The built-in trace player: a node without inputs and with one output, `OSMPOut`, that plays the messages of
 * an OSI trace file, like an FMU that sends recorded data.
 *
 * The messages keep their content, including their timestamps. The first message is sent at the start time of the
 * run; each later message when the simulation time has advanced by the difference of its timestamp to that of the
 * first message. In every step the node sends the latest message that is due (a message whose time has passed is
 * skipped if a later one is also due, and a message is sent again while the next is not due yet, as FMUs hold their
 * outputs). The step in which the last message is sent finishes the node.
 *
 * Without a configured step size, the node steps at the interval of the trace: the median interval between the
 * timestamps of the first messages, so one message is sent per step. A trace without increasing timestamps (e.g. all
 * zero) is played one message per step at the configured step size, else at cosim::DefaultStepSize(). A message whose
 * timestamp is missing or earlier than that of the message before is played together with the one before, and this is
 * reported once.
 */
class TracePlayerNode final : public cosim::Node {
   public:
    /// Number of messages read ahead to find the interval of a trace.
    static constexpr std::size_t kIntervalSampleSize = 16;

    /**
     * @brief Creates the node and reads the first messages to find their timing.
     * @param name Node name, the source of its reports.
     * @param source The messages to play.
     * @param step_size The configured step size; no value: the interval of the trace.
     * @param reporter Receives the node's reports; must outlive the node.
     * @throws osi::TraceError if the trace has no messages, or a message cannot be read or is malformed.
     */
    TracePlayerNode(std::string name, std::unique_ptr<TraceSource> source, const std::optional<cosim::Rational>& step_size, report::Reporter& reporter);

    [[nodiscard]] std::string Name() const override { return name_; }

    [[nodiscard]] std::vector<cosim::PortDescriptor> Inputs() const override { return {}; }

    /// @return The output `OSMPOut` with the message type of the trace.
    [[nodiscard]] std::vector<cosim::PortDescriptor> Outputs() const override;

    /// @return The configured step size, else the interval of the trace.
    [[nodiscard]] std::optional<cosim::Rational> Period() const override { return period_; }

    /// Takes the start time, to which the first message is aligned.
    void Initialize(const cosim::InitContext& context) override;

    /// @return The first message as the initial output.
    std::vector<cosim::OsiBufferPtr> FinishInitialization(const std::vector<cosim::OsiBufferPtr>& inputs) override;

    /// Sends the latest message due at the time; finishes with the last message. @throws cosim::RuntimeError if the
    /// trace cannot be read further.
    cosim::StepOutcome Step(const std::vector<cosim::OsiBufferPtr>& inputs, const cosim::Rational& time, const cosim::Rational& step_size) override;

    /// Reports how many messages were played.
    void Shutdown() noexcept override;

    /// @return Whether the messages are played by their timestamps (true) or one per step (false).
    [[nodiscard]] bool PlaysByTimestamps() const { return by_timestamps_; }

   private:
    struct Pending {
        std::string data;
        cosim::Rational time;  // play time relative to the start of the run
    };

    struct Read {
        std::string data;
        std::optional<std::int64_t> timestamp;  // nanoseconds
    };

    std::optional<Read> ReadNext();
    void ChooseTiming(const std::vector<Read>& sample, const std::optional<cosim::Rational>& step_size);
    void Enqueue(Read message);
    void Refill();
    [[noreturn]] void Fail(const std::string& message) const;

    std::string name_;
    std::unique_ptr<TraceSource> source_;
    report::Reporter* reporter_;
    cosim::Rational period_;
    bool by_timestamps_ = false;
    std::int64_t first_timestamp_ = 0;
    std::int64_t last_timestamp_ = 0;
    cosim::Rational last_time_;       // play time of the message enqueued last
    std::size_t read_count_ = 0;      // messages read from the source
    std::size_t enqueued_count_ = 0;  // messages given a play time
    std::size_t played_count_ = 0;    // messages sent
    bool exhausted_ = false;
    bool reported_out_of_order_ = false;
    std::deque<Pending> pending_;
    cosim::Rational start_time_;
    cosim::OsiBufferPtr current_;
};

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_TRACE_PLAYER_NODE_H_
