// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/simulation.h"

#include <algorithm>
#include <exception>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "cosim/cosim_error.h"
#include "cosim/pacer.h"
#include "cosim/run_control.h"
#include "cosim/worker_thread.h"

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
        workers_.resize(infos_->size());
    }

    RunResult Execute() {
        if (settings_->execution == ExecutionMode::kParallel) {
            // Here rather than in the constructor, so that a thread that cannot be started is reported like any failure.
            // Nodes without a worker so far have not been initialized, so their Shutdown() on this thread is fine.
            for (const std::size_t node : plan_->order) {
                if (!(*nodes_)[node]->ExcludedFromParallelExecution()) {
                    workers_[node] = std::make_unique<WorkerThread>();
                }
            }
            ReportParallelExecution();
        }
        if (const auto result = Initialize()) {
            return *result;
        }
        return Loop();
    }

    /// Shuts every node down in reverse lifecycle order, each on its own thread.
    void ShutdownAll() noexcept {
        for (auto node = lifecycle_order_.rbegin(); node != lifecycle_order_.rend(); ++node) {
            Node& target = *(*nodes_)[*node];
            WorkerThread* worker = workers_[*node].get();
            if (worker == nullptr) {
                target.Shutdown();
                continue;
            }
            try {
                worker->Run([&target] { target.Shutdown(); });
            } catch (...) {
                // Only if the task cannot be handed over (out of memory): the node is still released, on this thread.
                target.Shutdown();
            }
        }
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

    // Makes a call of a node on the node's thread: its worker in the parallel mode, else this thread.
    void OnNodeThread(const std::size_t node, const std::function<void()>& call) {
        if (WorkerThread* worker = workers_[node].get()) {
            worker->Run(call);
        } else {
            call();
        }
    }

    void ReportParallelExecution() {
        std::string excluded;
        for (const std::size_t node : plan_->order) {
            if (!workers_[node]) {
                excluded += (excluded.empty() ? "" : ", ") + (*infos_)[node].name;
            }
        }
        std::string message = "Nodes that do not depend on each other step in parallel.";
        if (!excluded.empty()) {
            message += " Stepped alone: " + excluded + ".";
        }
        Reporter().Submit(report::Report {report::Severity::kInfo, simulation_->system_name_, std::move(message), ""});
    }

    // Initialization of all nodes; a result if the run ends here.
    std::optional<RunResult> Initialize() {
        const InitContext context {settings_->start_time, settings_->stop_time};
        for (const std::size_t node : lifecycle_order_) {
            if (control_->StopRequested()) {
                return ReportInterrupted(settings_->start_time);
            }
            if (!Guarded(node, "during initialization", [&] { OnNodeThread(node, [&] { (*nodes_)[node]->Initialize(context); }); })) {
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
            if (!Guarded(node, "at the end of initialization", [&] { OnNodeThread(node, [&] { outputs = (*nodes_)[node]->FinishInitialization(inputs); }); })) {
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
        bool waited_any = false;
        while (true) {
            const std::optional<std::int64_t> next = NextTick(tick);
            if (!next) {
                // A run without a single tick still waits once at the start time, so a run that starts paused says it is
                // ready (and waits for Play) like any other run before it ends.
                if (!waited_any && !control_->WaitBeforeTick(settings_->start_time).proceed) {
                    return ReportInterrupted(settings_->start_time);
                }
                return EndWithoutFurtherSteps(stepped_any);
            }
            tick = *next;
            const Rational time = TickTime(tick);
            waited_any = true;
            if (!AwaitTick(pacer, time)) {
                return ReportInterrupted(time);
            }
            tick_deliveries_.clear();
            TickState state;
            const std::optional<RunResult> ended = settings_->execution == ExecutionMode::kParallel ? StepLevels(tick, time, state) : StepInOrder(tick, time, state);
            if (ended) {
                return *ended;
            }
            stepped_any = stepped_any || state.stepped_any;
            const bool any_finished = state.any_finished;
            if (!EndTick(time)) {
                return RunResult::kFailed;
            }
            if (AllFinished() || (any_finished && settings_->end_type == EndType::kFirstComponent)) {
                return RunResult::kStoppedByComponent;
            }
            tick += 1;
        }
    }

    struct TickState {
        bool stepped_any = false;   // a node stepped in this tick
        bool any_finished = false;  // a node finished in this tick
    };

    // Sequential mode: the firing nodes one after another in the plan's order. A result if the run ends.
    std::optional<RunResult> StepInOrder(const std::int64_t tick, const Rational& time, TickState& state) {
        for (const std::size_t node : plan_->order) {
            if (const std::optional<RunResult> ended = StepAlone(node, tick, time, state)) {
                return ended;
            }
        }
        return std::nullopt;
    }

    // Steps a node if it fires at the tick, on its own thread and alone. A result if the run ends.
    std::optional<RunResult> StepAlone(const std::size_t node, const std::int64_t tick, const Rational& time, TickState& state) {
        if (!FiresAt(node, tick)) {
            return std::nullopt;
        }
        if (control_->StopRequested()) {
            return ReportInterrupted(time);
        }
        const std::optional<bool> finished = StepNode(node, time);
        if (!finished) {
            return RunResult::kFailed;
        }
        state.any_finished = state.any_finished || *finished;
        state.stepped_any = true;
        return std::nullopt;
    }

    // Parallel mode: level by level, the firing nodes of a level at the same time, then the excluded ones alone. A
    // result if the run ends.
    std::optional<RunResult> StepLevels(const std::int64_t tick, const Rational& time, TickState& state) {
        for (const std::vector<std::size_t>& level : plan_->levels) {
            std::vector<std::size_t> together;
            std::vector<std::size_t> alone;
            for (const std::size_t node : level) {
                if (FiresAt(node, tick)) {
                    (workers_[node] ? together : alone).push_back(node);
                }
            }
            if (together.size() == 1) {
                alone.insert(alone.begin(), together.front());  // nothing to run it with
                together.clear();
            }
            if (!together.empty()) {
                if (control_->StopRequested()) {
                    return ReportInterrupted(time);
                }
                if (const std::optional<RunResult> ended = StepTogether(together, time, state)) {
                    return ended;
                }
            }
            for (const std::size_t node : alone) {
                if (const std::optional<RunResult> ended = StepAlone(node, tick, time, state)) {
                    return ended;
                }
            }
        }
        return std::nullopt;
    }

    // Steps nodes with workers at the same time, then processes their results in the given order. A result if the run
    // ends.
    std::optional<RunResult> StepTogether(const std::vector<std::size_t>& together, const Rational& time, TickState& state) {
        // No node of a level reads an output of another one of the same level, so all inputs can be taken first.
        std::vector<std::vector<OsiBufferPtr>> inputs;
        inputs.reserve(together.size());
        for (const std::size_t node : together) {
            inputs.push_back(CurrentInputs(node));
        }
        std::vector<StepOutcome> outcomes(together.size());
        std::vector<std::exception_ptr> errors(together.size());
        std::size_t started = 0;
        try {
            for (; started < together.size(); ++started) {
                const std::size_t node = together[started];
                workers_[node]->Start(
                    [this, node, &time, &input = inputs[started], &outcome = outcomes[started]] { outcome = (*nodes_)[node]->Step(input, time, periods_[node]); });
            }
        } catch (...) {
            // A task could not be handed over (out of memory): the started steps still end before their data goes.
            WaitAll(together, started, errors);
            throw;
        }
        WaitAll(together, started, errors);

        bool failed = false;
        for (std::size_t index = 0; index < together.size(); ++index) {
            const std::size_t node = together[index];
            const std::string action = StepAction(time);
            const std::exception_ptr& error = errors[index];
            if (!Guarded(node, action, [&error] {
                    if (error) {
                        std::rethrow_exception(error);
                    }
                })) {
                failed = true;
                continue;
            }
            const std::optional<bool> finished = CompleteStep(node, time, action, std::move(outcomes[index]));
            if (!finished) {
                failed = true;
                continue;
            }
            state.any_finished = state.any_finished || *finished;
            state.stepped_any = true;
        }
        return failed ? std::optional<RunResult>(RunResult::kFailed) : std::nullopt;
    }

    // Waits for the first count steps of StepTogether() and keeps what they threw.
    void WaitAll(const std::vector<std::size_t>& together, const std::size_t count, std::vector<std::exception_ptr>& errors) {
        for (std::size_t index = 0; index < count; ++index) {
            try {
                workers_[together[index]]->Wait();
            } catch (...) {
                errors[index] = std::current_exception();
            }
        }
    }

    static std::string StepAction(const Rational& time) { return "in the step at t = " + FormatSeconds(time); }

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

    // Steps one node on its thread; returns whether it finished, or no value on failure.
    std::optional<bool> StepNode(const std::size_t node, const Rational& time) {
        const std::vector<OsiBufferPtr> inputs = CurrentInputs(node);
        StepOutcome outcome;
        const std::string action = StepAction(time);
        if (!Guarded(node, action, [&] { OnNodeThread(node, [&] { outcome = (*nodes_)[node]->Step(inputs, time, periods_[node]); }); })) {
            return std::nullopt;
        }
        return CompleteStep(node, time, action, std::move(outcome));
    }

    // Handles the outcome of a step: failure, outputs, messages, finish. Returns whether the node finished, or no value
    // on failure.
    std::optional<bool> CompleteStep(const std::size_t node, const Rational& time, const std::string& action, StepOutcome outcome) {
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
    // [node]: the worker thread that makes every call of the node in the parallel mode; null: the thread of Run().
    // Declared last, so the threads end before anything a task could use goes.
    std::vector<std::unique_ptr<WorkerThread>> workers_;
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

    // Initialize() and FinishInitialization() in lifecycle order: the plan's order, then the event-driven nodes in
    // element order; Shutdown() in reverse.

    // Shuts every node down in reverse order on every way out of this function, including exceptions.
    struct ShutdownGuard {
        ShutdownGuard(const ShutdownGuard&) = delete;
        ShutdownGuard(ShutdownGuard&&) = delete;
        ShutdownGuard& operator=(const ShutdownGuard&) = delete;
        ShutdownGuard& operator=(ShutdownGuard&&) = delete;

        ~ShutdownGuard() { runner->ShutdownAll(); }

        Runner* runner;
    };

    const ShutdownGuard guard {&runner};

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
