// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/simulation.h"

#include <algorithm>
#include <exception>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "cosim/cosim_error.h"
#include "cosim/pacer.h"
#include "cosim/run_control.h"

namespace vecosim::cosim {

namespace {

constexpr const char* kSeeNodeMessages = "See the previous messages of this node for the cause.";

std::vector<NodeInfo> DescribeNodes(const std::vector<std::unique_ptr<Node>>& nodes) {
    std::vector<NodeInfo> infos;
    infos.reserve(nodes.size());
    for (const auto& node : nodes) {
        if (!node) {
            throw std::invalid_argument("A node of a simulation must not be null.");
        }
        infos.push_back(NodeInfo {node->Name(), node->Period(), node->Inputs(), node->Outputs()});
    }
    return infos;
}

void ValidateNames(const std::vector<NodeInfo>& infos, const std::string& system_name) {
    std::set<std::string> names;
    for (const NodeInfo& info : infos) {
        if (!names.insert(info.name).second) {
            ThrowConfigurationError(system_name, "The system contains more than one node named \"" + info.name + "\".", "Give every node a unique name.");
        }
    }
}

void ValidateTimes(const RunSettings& settings, const std::string& system_name) {
    if (settings.stop_time && *settings.stop_time < settings.start_time) {
        ThrowConfigurationError(system_name, "The end time " + FormatSeconds(*settings.stop_time) + " is before the start time " + FormatSeconds(settings.start_time) + ".",
                                "Set an end time after the start time.");
    }
}

std::string StatusName(const StepStatus status) { return status == StepStatus::kFatal ? "Fatal" : "Error"; }

}  // namespace

/// State of one run: output slots, finished flags and the tick loop.
class Simulation::Runner {
   public:
    Runner(Simulation& simulation, RunControl& control)
        : simulation_(&simulation),
          nodes_(&simulation.nodes_),
          infos_(&simulation.infos_),
          plan_(&simulation.plan_),
          settings_(&simulation.settings_),
          control_(&control),
          slots_(simulation.infos_.size()),
          producer_of_input_(simulation.infos_.size()),
          event_consumers_(simulation.infos_.size()),
          finished_(simulation.infos_.size(), false),
          periods_(simulation.infos_.size()) {
        for (std::size_t node = 0; node < infos_->size(); ++node) {
            periods_[node] = (*infos_)[node].period.value_or(Rational());
            slots_[node].resize((*infos_)[node].outputs.size());
            producer_of_input_[node].resize((*infos_)[node].inputs.size());
            event_consumers_[node].resize((*infos_)[node].outputs.size());
        }
        for (const Connection& connection : simulation.connections_) {
            producer_of_input_[connection.to.node][connection.to.port] = connection.from;
            if (!(*infos_)[connection.to.node].period) {
                event_consumers_[connection.from.node][connection.from.port].push_back(connection.to);
            }
        }
        // Deterministic delivery order: by consumer element index, then input index.
        for (auto& outputs : event_consumers_) {
            for (auto& consumers : outputs) {
                std::sort(consumers.begin(), consumers.end(),
                          [](const PortIndex& lhs, const PortIndex& rhs) { return std::tie(lhs.node, lhs.port) < std::tie(rhs.node, rhs.port); });
            }
        }
        lifecycle_order_ = plan_->order;
        for (std::size_t node = 0; node < infos_->size(); ++node) {
            if (!(*infos_)[node].period) {
                lifecycle_order_.push_back(node);
            }
        }
    }

    /// Order of Initialize() and FinishInitialization(); Shutdown() runs in reverse.
    [[nodiscard]] const std::vector<std::size_t>& LifecycleOrder() const { return lifecycle_order_; }

    RunResult Execute() {
        if (const auto result = Initialize()) {
            return *result;
        }
        return Loop();
    }

   private:
    // Runs a node call; reports an exception as Error with the node as source. Returns false on failure.
    template <typename Call>
    bool Guarded(const std::size_t node, const std::string& action, Call&& call) {
        try {
            std::forward<Call>(call)();
            return true;
        } catch (const ReportedError& error) {
            Reporter().Submit(error.Report());
        } catch (const std::exception& error) {
            Reporter().Submit(report::Report {report::Severity::kError, (*infos_)[node].name, (*infos_)[node].name + " failed " + action + ": " + error.what(), kSeeNodeMessages});
        } catch (...) {
            Reporter().Submit(
                report::Report {report::Severity::kError, (*infos_)[node].name, (*infos_)[node].name + " failed " + action + " with an unknown error.", kSeeNodeMessages});
        }
        return false;
    }

    report::Reporter& Reporter() { return *simulation_->reporter_; }

    // Initialization of all nodes; a result if the run ends here.
    std::optional<RunResult> Initialize() {
        const InitContext context {settings_->start_time, settings_->stop_time};
        for (const std::size_t node : lifecycle_order_) {
            if (control_->StopRequested()) {
                return ReportInterrupted(settings_->start_time);
            }
            if (!Guarded(node, "during initialization", [&] { (*nodes_)[node]->Initialize(context); })) {
                return RunResult::kFailed;
            }
        }
        for (const std::size_t node : lifecycle_order_) {
            if (control_->StopRequested()) {
                return ReportInterrupted(settings_->start_time);
            }
            // Producers come first in execution order, so their initial outputs are already held (except over delayed
            // connections).
            const std::vector<OsiBufferPtr> inputs = CurrentInputs(node);
            std::vector<OsiBufferPtr> outputs;
            if (!Guarded(node, "at the end of initialization", [&] { outputs = (*nodes_)[node]->FinishInitialization(inputs); })) {
                return RunResult::kFailed;
            }
            // Initial outputs are held, but not delivered as messages: the producer has not stepped yet.
            if (!StoreOutputs(node, std::move(outputs))) {
                return RunResult::kFailed;
            }
        }
        return std::nullopt;
    }

    RunResult Loop() {
        Pacer pacer(*simulation_->clock_, control_->Pacing());
        std::int64_t tick = 0;
        bool stepped_any = false;
        while (true) {
            const std::optional<std::int64_t> next = NextTick(tick);
            if (!next) {
                return EndWithoutFurtherSteps(stepped_any);
            }
            tick = *next;
            const Rational time = TickTime(tick);
            if (!AwaitTick(pacer, time)) {
                return ReportInterrupted(time);
            }
            tick_deliveries_.clear();
            bool any_finished = false;
            for (const std::size_t node : plan_->order) {
                if (!FiresAt(node, tick)) {
                    continue;
                }
                if (control_->StopRequested()) {
                    return ReportInterrupted(time);
                }
                const std::optional<bool> finished = StepNode(node, time);
                if (!finished) {
                    return RunResult::kFailed;
                }
                any_finished = any_finished || *finished;
                stepped_any = true;
            }
            if (!EndTick(time)) {
                return RunResult::kFailed;
            }
            if (AllFinished() || (any_finished && settings_->end_type == EndType::kFirstComponent)) {
                return RunResult::kStoppedByComponent;
            }
            tick += 1;
        }
    }

    // Waits before a tick while paused and for the pacer; false if a stop was requested.
    bool AwaitTick(Pacer& pacer, const Rational& time) {
        while (true) {
            const TickPermission permission = control_->WaitBeforeTick(time);
            if (!permission.proceed) {
                return false;
            }
            if (permission.resumed) {
                pacer.Reset();  // no catch-up after a pause
            }
            pacer.SetMode(permission.pacing);
            if (pacer.WaitUntil(time, [this, &permission] { return control_->InterruptsWait(permission); })) {
                return true;
            }
            // A pause or a pacing change interrupted the wait: back to the start of the tick.
            if (control_->StopRequested()) {
                return false;
            }
        }
    }

    // After a complete tick: OnTickEnd() for every event-driven node that received a message, in element order, then
    // the run control's status and step target. False if a node failed.
    bool EndTick(const Rational& time) {
        std::vector<std::size_t> receivers;
        receivers.reserve(tick_deliveries_.size());
        for (const PortIndex& input : tick_deliveries_) {
            receivers.push_back(input.node);
        }
        std::sort(receivers.begin(), receivers.end());
        receivers.erase(std::unique(receivers.begin(), receivers.end()), receivers.end());
        for (const std::size_t node : receivers) {
            if (!Guarded(node, "at the end of the tick at t = " + FormatSeconds(time), [&] { (*nodes_)[node]->OnTickEnd(time); })) {
                return false;
            }
        }
        control_->AfterTick(time, simulation_->clock_->Now(), tick_deliveries_);
        return true;
    }

    RunResult EndWithoutFurtherSteps(const bool stepped_any) {
        if (!stepped_any) {
            Reporter().Submit(report::Report {
                report::Severity::kWarning, simulation_->system_name_,
                "No node was stepped: the end time " + FormatSeconds(settings_->stop_time.value_or(Rational())) + " is before the end of the first step of every node.",
                "Set an end time of at least the start time plus the step size."});
        }
        return RunResult::kCompleted;
    }

    [[nodiscard]] Rational TickTime(const std::int64_t tick) const { return settings_->start_time + plan_->base_period * Rational(tick); }

    // A node steps at time only if its step ends at or before the stop time.
    [[nodiscard]] bool StepEndsInTime(const std::size_t node, const Rational& time) const { return !settings_->stop_time || time + periods_[node] <= *settings_->stop_time; }

    [[nodiscard]] bool FiresAt(const std::size_t node, const std::int64_t tick) const {
        return !finished_[node] && tick % plan_->ticks_per_step[node] == 0 && StepEndsInTime(node, TickTime(tick));
    }

    // The first tick at or after from on which an unfinished node can step, if any.
    [[nodiscard]] std::optional<std::int64_t> NextTick(const std::int64_t from) const {
        std::optional<std::int64_t> next;
        for (const std::size_t node : plan_->order) {
            if (finished_[node]) {
                continue;
            }
            const std::int64_t ticks = plan_->ticks_per_step[node];
            const std::int64_t remainder = from % ticks;
            const std::int64_t distance = remainder == 0 ? 0 : ticks - remainder;
            if (from > std::numeric_limits<std::int64_t>::max() - distance) {
                throw RationalOverflow("The tick counter of the simulation overflowed.");
            }
            const std::int64_t candidate = from + distance;
            if ((!next || candidate < *next) && StepEndsInTime(node, TickTime(candidate))) {
                next = candidate;
            }
        }
        return next;
    }

    [[nodiscard]] bool AllFinished() const {
        return std::all_of(plan_->order.begin(), plan_->order.end(), [this](const std::size_t node) { return finished_[node]; });
    }

    // The held value of every input of a node (hold-last-value); null for unconnected or still empty inputs.
    [[nodiscard]] std::vector<OsiBufferPtr> CurrentInputs(const std::size_t node) const {
        std::vector<OsiBufferPtr> inputs((*infos_)[node].inputs.size());
        for (std::size_t input = 0; input < inputs.size(); ++input) {
            if (const auto& producer = producer_of_input_[node][input]) {
                inputs[input] = slots_[producer->node][producer->port];
            }
        }
        return inputs;
    }

    // Steps one node; returns whether it finished, or no value on failure.
    std::optional<bool> StepNode(const std::size_t node, const Rational& time) {
        const std::vector<OsiBufferPtr> inputs = CurrentInputs(node);
        StepOutcome outcome;
        const std::string action = "in the step at t = " + FormatSeconds(time);
        if (!Guarded(node, action, [&] { outcome = (*nodes_)[node]->Step(inputs, time, periods_[node]); })) {
            return std::nullopt;
        }
        if (outcome.status == StepStatus::kError || outcome.status == StepStatus::kFatal) {
            Reporter().Submit(report::Report {report::Severity::kError, (*infos_)[node].name,
                                              (*infos_)[node].name + " failed " + action + " (status " + StatusName(outcome.status) + ").", kSeeNodeMessages});
            return std::nullopt;
        }
        if (!StoreOutputs(node, std::move(outcome.outputs)) || !DeliverMessages(node)) {
            return std::nullopt;
        }
        if (outcome.status != StepStatus::kFinished) {
            return false;
        }
        finished_[node] = true;
        Reporter().Submit(
            report::Report {report::Severity::kInfo, (*infos_)[node].name, (*infos_)[node].name + " has finished at t = " + FormatSeconds(time + periods_[node]) + ".", ""});
        return true;
    }

    // Replaces the node's output slots; an empty vector clears them all.
    bool StoreOutputs(const std::size_t node, std::vector<OsiBufferPtr> outputs) {
        std::vector<OsiBufferPtr>& slots = slots_[node];
        if (outputs.empty()) {
            std::fill(slots.begin(), slots.end(), nullptr);
            return true;
        }
        if (outputs.size() != slots.size()) {
            Reporter().Submit(report::Report {report::Severity::kError, (*infos_)[node].name,
                                              (*infos_)[node].name + " returned " + std::to_string(outputs.size()) + " outputs instead of " + std::to_string(slots.size()) + ".",
                                              "This is an internal error of the node; please report it."});
            return false;
        }
        slots = std::move(outputs);
        return true;
    }

    // Event-driven consumers receive every new message of the producer once.
    bool DeliverMessages(const std::size_t producer) {
        for (std::size_t output = 0; output < slots_[producer].size(); ++output) {
            const OsiBufferPtr& message = slots_[producer][output];
            if (!message) {
                continue;
            }
            for (const PortIndex& consumer : event_consumers_[producer][output]) {
                // No stop check here: a step's messages are delivered completely, so no trace loses its last message.
                if (!Guarded(consumer.node, "while receiving a message", [&] { (*nodes_)[consumer.node]->OnMessage(consumer.port, message); })) {
                    return false;
                }
                tick_deliveries_.push_back(consumer);
            }
        }
        return true;
    }

    RunResult ReportInterrupted(const Rational& time) {
        Reporter().Submit(report::Report {report::Severity::kInfo, simulation_->system_name_, "The simulation was stopped at t = " + FormatSeconds(time) + ".", ""});
        return RunResult::kInterrupted;
    }

    // Pointers rather than references, so the class keeps normal assignment semantics; all point into the simulation
    // (or to the caller's run control), which outlives the runner.
    Simulation* simulation_;
    std::vector<std::unique_ptr<Node>>* nodes_;
    const std::vector<NodeInfo>* infos_;
    const ExecutionPlan* plan_;
    const RunSettings* settings_;
    RunControl* control_;
    std::vector<std::vector<OsiBufferPtr>> slots_;                          // [node][output]: latest message
    std::vector<std::vector<std::optional<PortIndex>>> producer_of_input_;  // [node][input]
    std::vector<std::vector<std::vector<PortIndex>>> event_consumers_;      // [node][output]: event-driven inputs
    std::vector<bool> finished_;
    std::vector<Rational> periods_;  // [node]: the period; zero for event-driven nodes
    std::vector<std::size_t> lifecycle_order_;
    std::vector<PortIndex> tick_deliveries_;  // event-driven inputs that received a message in the current tick
};

Simulation::Simulation(std::vector<std::unique_ptr<Node>> nodes, std::vector<Connection> connections, const RunSettings& settings, report::Reporter& reporter, Clock& clock,
                       std::string system_name)
    : nodes_(std::move(nodes)),
      infos_(DescribeNodes(nodes_)),
      connections_(std::move(connections)),
      settings_(settings),
      reporter_(&reporter),
      clock_(&clock),
      system_name_(std::move(system_name)) {
    ValidateNames(infos_, system_name_);
    ValidateTimes(settings_, system_name_);
    plan_ = BuildExecutionPlan(infos_, connections_, *reporter_, system_name_);
}

RunResult Simulation::Run(const std::atomic<bool>& stop_requested) {
    RunControl control(settings_.pacing, stop_requested);
    return Run(control);
}

RunResult Simulation::Run(RunControl& control) {
    if (has_run_) {
        throw std::logic_error("A simulation can only be run once.");
    }
    has_run_ = true;
    Runner runner(*this, control);  // if this throws, no node has been initialized yet

    // Shuts every node down in reverse order on every way out of this function, including exceptions.
    struct ShutdownGuard {
        ShutdownGuard(const ShutdownGuard&) = delete;
        ShutdownGuard(ShutdownGuard&&) = delete;
        ShutdownGuard& operator=(const ShutdownGuard&) = delete;
        ShutdownGuard& operator=(ShutdownGuard&&) = delete;

        ~ShutdownGuard() {
            for (auto node = order->rbegin(); node != order->rend(); ++node) {
                (*nodes)[*node]->Shutdown();
            }
        }

        const std::vector<std::size_t>* order;
        std::vector<std::unique_ptr<Node>>* nodes;
    };

    const ShutdownGuard guard {&runner.LifecycleOrder(), &nodes_};

    try {
        return runner.Execute();
    } catch (const std::exception& error) {
        // Not from a node call (those are guarded): e.g. a simulation time that no longer fits.
        reporter_->Submit(report::Report {report::Severity::kError, system_name_, std::string("The simulation failed: ") + error.what(), ""});
    } catch (...) {
        reporter_->Submit(report::Report {report::Severity::kError, system_name_, "The simulation failed with an unknown error.", ""});
    }
    return RunResult::kFailed;
}

}  // namespace vecosim::cosim
