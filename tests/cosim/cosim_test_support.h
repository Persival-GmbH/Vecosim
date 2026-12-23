// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_COSIM_COSIM_TEST_SUPPORT_H_
#define VECOSIM_TESTS_COSIM_COSIM_TEST_SUPPORT_H_

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "cosim/clock.h"
#include "cosim/node.h"
#include "cosim/osi_buffer.h"
#include "cosim/rational.h"
#include "cosim/run_control.h"
#include "cosim/simulation.h"
#include "support/collecting_reporter.h"

namespace vecosim::cosim::test {

/// A wall clock that only moves when told to: SleepUntil() jumps to the target, Advance() simulates slow work.
class FakeClock final : public Clock {
   public:
    [[nodiscard]] TimePoint Now() const override { return now_; }

    void SleepUntil(const TimePoint time) override {
        sleeps_.push_back(time);
        now_ = std::max(now_, time);
        if (on_sleep) {
            on_sleep();
        }
    }

    /// Moves the clock forward.
    void Advance(const std::chrono::nanoseconds duration) { now_ += duration; }

    /// Time since the clock was created.
    [[nodiscard]] std::chrono::nanoseconds Elapsed() const { return now_ - TimePoint(); }

    /// All times passed to SleepUntil().
    [[nodiscard]] const std::vector<TimePoint>& Sleeps() const { return sleeps_; }

    /// Called after each sleep.
    std::function<void()> on_sleep;

   private:
    TimePoint now_;
    std::vector<TimePoint> sleeps_;
};

/// A buffer whose bytes are the given text.
inline OsiBufferPtr TextBuffer(const std::string& text, const Rational& time) { return OsiBuffer::CopyOf(text.data(), text.size(), time); }

/// The text of a buffer, or "-" for none.
inline std::string Text(const OsiBufferPtr& buffer) {
    if (!buffer) {
        return "-";
    }
    return {reinterpret_cast<const char*>(buffer->Data()), buffer->Size()};
}

/// One recorded Step() call.
struct StepCall {
    Rational time;                      ///< Communication point.
    Rational step_size;                 ///< Step size.
    std::vector<std::string> inputs;    ///< Text of each input, "-" for none.
    std::vector<OsiBufferPtr> buffers;  ///< The input buffers themselves.
};

/**
 * @brief A node that records every call in a shared log and in its own lists.
 *
 * By default each step succeeds and produces "<node>.<output>@<time>" on every output. Tests replace the behavior with
 * the public hooks. The shared log may be written from several threads (parallel execution mode); a node's own lists
 * are only written by the node's calls, which never overlap.
 */
class FakeNode final : public Node {
   public:
    FakeNode(std::string name, std::optional<Rational> period, std::vector<std::string> inputs, std::vector<std::string> outputs, std::vector<std::string>& log,
             std::mutex& log_mutex)
        : name_(std::move(name)), period_(period), inputs_(std::move(inputs)), outputs_(std::move(outputs)), log_(&log), log_mutex_(&log_mutex) {}

    [[nodiscard]] std::string Name() const override { return name_; }

    [[nodiscard]] std::vector<PortDescriptor> Inputs() const override { return Descriptors(inputs_); }

    [[nodiscard]] std::vector<PortDescriptor> Outputs() const override { return Descriptors(outputs_); }

    [[nodiscard]] std::optional<Rational> Period() const override { return period_; }

    [[nodiscard]] bool ExcludedFromParallelExecution() const override { return excluded_from_parallel; }

    void Initialize(const InitContext& context) override {
        Log("init " + name_);
        init_context = context;
        if (on_initialize) {
            on_initialize();
        }
    }

    std::vector<OsiBufferPtr> FinishInitialization(const std::vector<OsiBufferPtr>& inputs) override {
        std::string entry = "finish " + name_;
        for (const OsiBufferPtr& input : inputs) {
            entry += " " + Text(input);
        }
        Log(entry);
        if (on_finish_initialization) {
            on_finish_initialization();
        }
        return initial_outputs;
    }

    StepOutcome Step(const std::vector<OsiBufferPtr>& inputs, const Rational& time, const Rational& step_size) override {
        StepCall call {time, step_size, {}, inputs};
        std::string entry = "step " + name_ + " t=" + time.ToString();
        for (const OsiBufferPtr& input : inputs) {
            call.inputs.push_back(Text(input));
            entry += " " + Text(input);
        }
        Log(entry);
        steps.push_back(call);
        if (on_step) {
            return on_step(call);
        }
        return StepOutcome {StepStatus::kOk, DefaultOutputs(time)};
    }

    void OnMessage(const std::size_t input, const OsiBufferPtr& message) override {
        Log("message " + name_ + " " + std::to_string(input) + " " + Text(message));
        messages.push_back(Text(message));
        if (on_message) {
            on_message();
        }
    }

    void OnTickEnd(const Rational& time) override {
        Log("tick end " + name_ + " t=" + time.ToString());
        tick_ends.push_back(time);
        if (on_tick_end) {
            on_tick_end();
        }
    }

    void Shutdown() noexcept override {
        Log("shutdown " + name_);
        shutdown_count += 1;
    }

    /// "<node>.<output>@<time>" for every output.
    [[nodiscard]] std::vector<OsiBufferPtr> DefaultOutputs(const Rational& time) const {
        std::vector<OsiBufferPtr> outputs;
        outputs.reserve(outputs_.size());
        for (const std::string& output : outputs_) {
            outputs.push_back(TextBuffer(name_ + "." + output + "@" + time.ToString(), time));
        }
        return outputs;
    }

    /// Times of all steps.
    [[nodiscard]] std::vector<Rational> StepTimes() const {
        std::vector<Rational> times;
        times.reserve(steps.size());
        for (const StepCall& call : steps) {
            times.push_back(call.time);
        }
        return times;
    }

    std::function<StepOutcome(const StepCall&)> on_step;  ///< Replaces the default step behavior.
    std::function<void()> on_initialize;                  ///< Called in Initialize(), e.g. to throw.
    std::function<void()> on_message;                     ///< Called in OnMessage(), e.g. to throw.
    std::function<void()> on_tick_end;                    ///< Called in OnTickEnd(), e.g. to throw.
    std::function<void()> on_finish_initialization;       ///< Called in FinishInitialization(), e.g. to throw.
    std::vector<OsiBufferPtr> initial_outputs;            ///< Returned by FinishInitialization().
    std::optional<InitContext> init_context;              ///< Context of Initialize().
    std::vector<StepCall> steps;                          ///< All steps.
    std::vector<std::string> messages;                    ///< Text of all received messages.
    std::vector<Rational> tick_ends;                      ///< Times of all OnTickEnd() calls.
    int shutdown_count = 0;                               ///< Number of Shutdown() calls.
    bool excluded_from_parallel = false;                  ///< Returned by ExcludedFromParallelExecution().
    std::vector<std::thread::id> threads;                 ///< The thread of every call, in call order.

   private:
    // Appends to the shared log and records the calling thread.
    void Log(std::string entry) {
        threads.push_back(std::this_thread::get_id());
        const std::lock_guard<std::mutex> lock(*log_mutex_);
        log_->push_back(std::move(entry));
    }

    static std::vector<PortDescriptor> Descriptors(const std::vector<std::string>& names) {
        std::vector<PortDescriptor> ports;
        ports.reserve(names.size());
        for (const std::string& name : names) {
            ports.push_back(PortDescriptor {name, ""});
        }
        return ports;
    }

    std::string name_;
    std::optional<Rational> period_;
    std::vector<std::string> inputs_;
    std::vector<std::string> outputs_;
    std::vector<std::string>* log_;
    std::mutex* log_mutex_;
};

/// Builds a system of fake nodes by names and runs it.
class TestSystem {
   public:
    /// Adds a node with a period.
    FakeNode& Add(const std::string& name, const Rational& period, std::vector<std::string> inputs = {}, std::vector<std::string> outputs = {"out"}) {
        return AddNode(name, period, std::move(inputs), std::move(outputs));
    }

    /// Adds an event-driven node with the given inputs and no outputs.
    FakeNode& AddBuiltIn(const std::string& name, std::vector<std::string> inputs = {"in"}) { return AddNode(name, std::nullopt, std::move(inputs), {}); }

    /// Connects an output to an input, by names.
    void Connect(const std::string& from_node, const std::string& from_port, const std::string& to_node, const std::string& to_port) {
        const std::size_t producer = IndexOf(from_node);
        const std::size_t consumer = IndexOf(to_node);
        connections_.push_back(Connection {PortIndex {producer, PortOf(raw_[producer]->Outputs(), from_port)}, PortIndex {consumer, PortOf(raw_[consumer]->Inputs(), to_port)}});
    }

    /// Creates the simulation (moving the nodes into it); throws what the constructor throws.
    Simulation& Build(const RunSettings& settings) {
        simulation_ = std::make_unique<Simulation>(std::move(nodes_), connections_, settings, reporter.reporter, clock, "system");
        return *simulation_;
    }

    /// Builds and runs the simulation.
    RunResult Run(const RunSettings& settings) { return Build(settings).Run(stop); }

    /// Builds and runs the simulation under a run control.
    RunResult Run(const RunSettings& settings, RunControl& control) { return Build(settings).Run(control); }

    /// Element index of a node, by name.
    [[nodiscard]] std::size_t IndexOf(const std::string& name) const {
        for (std::size_t index = 0; index < raw_.size(); ++index) {
            if (raw_[index]->Name() == name) {
                return index;
            }
        }
        throw std::invalid_argument("unknown node " + name);
    }

    /// Reports with the given severity whose message contains text.
    [[nodiscard]] std::vector<report::Report> ReportsWith(const report::Severity severity, const std::string& text) const {
        std::vector<report::Report> found;
        for (const report::Report& report : reporter.sink->Reports()) {
            if (report.severity == severity && report.message.find(text) != std::string::npos) {
                found.push_back(report);
            }
        }
        return found;
    }

    std::vector<std::string> log;                ///< Calls of all nodes, in order.
    std::mutex log_mutex;                        ///< Guards the log while a parallel run writes it.
    vecosim::test::CollectingReporter reporter;  ///< Collects the reports.
    FakeClock clock;                             ///< Wall clock for pacing.
    std::atomic<bool> stop {false};              ///< Stop flag passed to Run().

   private:
    FakeNode& AddNode(const std::string& name, const std::optional<Rational>& period, std::vector<std::string> inputs, std::vector<std::string> outputs) {
        auto node = std::make_unique<FakeNode>(name, period, std::move(inputs), std::move(outputs), log, log_mutex);
        raw_.push_back(node.get());
        nodes_.push_back(std::move(node));
        return *raw_.back();
    }

    static std::size_t PortOf(const std::vector<PortDescriptor>& ports, const std::string& name) {
        for (std::size_t index = 0; index < ports.size(); ++index) {
            if (ports[index].name == name) {
                return index;
            }
        }
        throw std::invalid_argument("unknown port " + name);
    }

    std::vector<std::unique_ptr<Node>> nodes_;
    std::vector<FakeNode*> raw_;
    std::vector<Connection> connections_;
    std::unique_ptr<Simulation> simulation_;
};

/// Settings without pacing and with an optional stop time.
inline RunSettings Unpaced(const std::optional<Rational>& stop_time, const EndType end_type = EndType::kFirstComponent) {
    RunSettings settings;
    settings.stop_time = stop_time;
    settings.end_type = end_type;
    settings.pacing = PacingMode::kUnlimited;
    return settings;
}

/// Unpaced() in the parallel execution mode.
inline RunSettings UnpacedParallel(const std::optional<Rational>& stop_time, const EndType end_type = EndType::kFirstComponent) {
    RunSettings settings = Unpaced(stop_time, end_type);
    settings.execution = ExecutionMode::kParallel;
    return settings;
}

}  // namespace vecosim::cosim::test

#endif  // VECOSIM_TESTS_COSIM_COSIM_TEST_SUPPORT_H_
