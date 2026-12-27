// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_NODE_H_
#define VECOSIM_COSIM_NODE_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "cosim/osi_buffer.h"
#include "cosim/rational.h"

namespace vecosim::cosim {

/// A port of a node.
struct PortDescriptor {
    std::string name;  ///< Port name, e.g. "OSMPSensorViewIn".
    /// OSI message name, e.g. "SensorView"; empty if the node accepts or produces any message. Connections between two
    /// ports with different non-empty types are rejected.
    std::string message_type;
};

/// Times passed to a node during initialization.
struct InitContext {
    Rational start_time;                ///< Simulation time of the first step.
    std::optional<Rational> stop_time;  ///< End time, if any; FMUs receive it in fmi2SetupExperiment.
};

/// Result of one step of a node.
enum class StepStatus : std::uint8_t {
    kOk,        ///< The step succeeded.
    kWarning,   ///< The step succeeded with a problem the node has reported as Warning (FMI fmi2Warning); the run goes on.
    kFinished,  ///< The step succeeded and the node has finished; it is not stepped again, its last outputs are held.
    kError,     ///< The step failed (FMI fmi2Error, or fmi2Discard without terminating); the run stops cleanly.
    kFatal,     ///< The node failed irreparably (FMI fmi2Fatal); the run stops cleanly, the node is only shut down.
};

/// What a node returns from a step.
struct StepOutcome {
    StepStatus status = StepStatus::kOk;  ///< Result of the step.
    /// New value of every output port, in the order of Node::Outputs(); null: the node produced no message this step
    /// (the output is empty until it produces one). An empty vector means that no output produced a message.
    std::vector<OsiBufferPtr> outputs;
};

/**
 * @brief A node of a running system, as the scheduler sees it: an FMU (B3, B4), a trace writer (B6) or the visualizer
 * link.
 *
 * Nodes with a period are stepped on the ticks of their period and read their inputs with hold-last-value.
 * Nodes without a period are event-driven built-ins: they have no outputs and receive each message
 * through OnMessage() exactly once, right after its producer stepped, and OnTickEnd() after each tick with messages.
 *
 * In the sequential execution mode every call comes from the thread that runs Simulation::Run(). In the parallel
 * mode, every call of a node with a period that is not excluded from it comes from a worker thread of its own, the
 * same one from Initialize() to Shutdown(), and Step() may run at the same time as Step() of other nodes; all other
 * nodes are called from the thread of Simulation::Run(). Initialize(), FinishInitialization(), Step() and
 * OnMessage() may throw; a RuntimeError carries a complete report, any other exception is reported with its what().
 * The run then stops cleanly.
 */
class Node {
   public:
    Node() = default;
    virtual ~Node() = default;
    Node(const Node&) = delete;
    Node(Node&&) = delete;
    Node& operator=(const Node&) = delete;
    Node& operator=(Node&&) = delete;

    /// @return The unique node name, used as the source of reports.
    [[nodiscard]] virtual std::string Name() const = 0;

    /// @return The input ports; their indices are used in connections and in Step().
    [[nodiscard]] virtual std::vector<PortDescriptor> Inputs() const = 0;

    /// @return The output ports; their indices are used in connections and in StepOutcome::outputs.
    [[nodiscard]] virtual std::vector<PortDescriptor> Outputs() const = 0;

    /// @return The step size; no value for an event-driven built-in.
    [[nodiscard]] virtual std::optional<Rational> Period() const = 0;

    /**
     * @return Whether the node is stepped alone, never at the same time as another node, also in the parallel execution
     * mode; e.g. an FMU that is not thread-safe. Such a node is called from the thread of Simulation::Run().
     */
    [[nodiscard]] virtual bool ExcludedFromParallelExecution() const { return false; }

    /**
     * @brief Prepares the node: for an FMU instantiate, set parameters, set up the experiment and enter the
     * initialization mode; for a trace writer open its file.
     * @param context Start and stop time.
     */
    virtual void Initialize(const InitContext& context) = 0;

    /**
     * @brief Ends the initialization (FMI: exit initialization mode), called in execution order.
     * @param inputs The initial value of every input, in the order of Inputs(): the initial outputs of producers that
     *        come earlier in execution order; null otherwise. Valid until the call returns.
     * @return The initial value of every output in the order of Outputs(), or an empty vector if there are none. Initial
     *         values are held for consumers (relevant for delayed connections at the first tick), but they are
     *         not delivered to event-driven nodes, because the producer has not stepped yet.
     */
    virtual std::vector<OsiBufferPtr> FinishInitialization(const std::vector<OsiBufferPtr>& inputs) = 0;

    /**
     * @brief Performs one step from time to time + step_size. Only called for nodes with a period.
     * @param inputs The current value of every input, in the order of Inputs(); null: empty. The buffers stay
     *        valid until the call returns.
     * @param time Simulation time at the start of the step (communication point).
     * @param step_size The node's period.
     * @return Status and new outputs.
     */
    virtual StepOutcome Step(const std::vector<OsiBufferPtr>& inputs, const Rational& time, const Rational& step_size) = 0;

    /**
     * @brief Receives a message for an event-driven node, once per step of its producer. Only called for nodes
     * without a period.
     * @param input Index of the input in Inputs().
     * @param message The message; never null.
     */
    virtual void OnMessage(std::size_t input, const OsiBufferPtr& message) {
        static_cast<void>(input);
        static_cast<void>(message);
    }

    /**
     * @brief Ends a tick for an event-driven node: called once after every complete tick in which it received at least
     * one message through OnMessage(), and never otherwise. Only called for nodes without a period. May throw like
     * OnMessage().
     * @param time Simulation time of the tick.
     */
    virtual void OnTickEnd(const Rational& time) { static_cast<void>(time); }

    /**
     * @brief Releases everything (FMU: terminate if initialized, free; trace writer: flush and close). Called exactly
     * once for every node at the end of Simulation::Run(), whatever happened before, also if Initialize() was never
     * called or failed. Not called for nodes of a simulation that is never run (or whose construction failed);
     * those were never initialized, and their destructor releases what the constructor acquired. Problems are reported
     * by the node itself as Warnings.
     */
    virtual void Shutdown() noexcept = 0;
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_NODE_H_
