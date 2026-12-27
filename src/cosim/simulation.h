// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_SIMULATION_H_
#define VECOSIM_COSIM_SIMULATION_H_

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cosim/clock.h"
#include "cosim/execution_plan.h"
#include "cosim/node.h"
#include "cosim/run_control.h"
#include "cosim/run_settings.h"
#include "report/reporter.h"

namespace vecosim::cosim {

/// How a run ended.
enum class RunResult : std::uint8_t {
    kCompleted,           ///< The end time was reached: no node can step again without passing it.
    kStoppedByComponent,  ///< Nodes finished: the first one with end type First component, or all of them.
    kInterrupted,         ///< A stop was requested (by the user).
    kFailed,              ///< A node failed or the run could not continue; the problem has been reported.
};

/**
 * @brief The co-simulation master loop.
 *
 * Time advances in ticks of the base period; tick k is at `start + k * base_period`, computed exactly.
 * On each tick the nodes whose period is a multiple of the tick step in the plan's order, each tick
 * completing before the next one starts (no pipelining). A node steps at t only if `t + period <= stop_time`, so
 * no node is ever stepped beyond the end time.
 *
 * **Data flow:** every output has a slot holding its latest message. A stepping consumer receives the current slot
 * value of each connected input (hold-last-value): within a tick, producers step first, so it receives their
 * message of this tick; across rates it receives the message of the producer's latest step. Before a producer's first
 * output the input is null (empty). A delayed connection gives the value from before the producer's step in
 * this tick. A producer that steps replaces all its slots, so an output it leaves null becomes empty. Event-driven
 * nodes receive each non-null message once, right after its producer stepped; a producer that did not step
 * sends nothing.
 *
 * **Lifecycle:** Run() initializes all nodes (Initialize() in plan order, then the event-driven nodes in element
 * order; FinishInitialization() in the same order), runs the ticks and finally calls Shutdown() on every node in
 * reverse order, whatever happened. A failing node (StepStatus kError or kFatal, or an exception) is reported
 * as Error and stops the run with kFailed; kWarning goes on. The stop flag is checked before every node call.
 *
 * **Tick end:** after a complete tick, every event-driven node that received a message in it gets Node::OnTickEnd(),
 * in element order. A tick that is interrupted by a stop or ends with a failure has no tick end.
 *
 * **Execution mode:** in RunSettings::execution. Sequential: the nodes of a tick step one after another in the plan's
 * order, all on the thread of Run(). Parallel: the tick goes through the plan's levels; the firing nodes of a level
 * step at the same time, each on a worker thread of its own that makes all its calls from Initialize() to
 * Shutdown(), and nodes excluded from parallel execution (Node::ExcludedFromParallelExecution()) step after them one at
 * a time on the thread of Run(). Every node receives the same inputs in both modes, because within a tick a node
 * only depends on nodes of lower levels (ExecutionPlan::levels); deterministic nodes therefore produce the same
 * outputs. The results of a level are processed in the plan's order after all its nodes have stepped: outputs are
 * stored, messages delivered to the event-driven nodes, and failed steps reported. What a node reports itself during
 * its step (e.g. an FMU's log messages) arrives while it steps, so reports of nodes of one level may interleave. A failure stops the run after the level,
 * so other nodes of the level have stepped as well. Event-driven nodes receive the same messages in both modes, but
 * the messages of different producers may come in another order within a tick. The stop flag is checked before
 * every level instead of before every node.
 *
 * **Run control:** Run(RunControl&) pauses, resumes, steps and changes the pacing between two
 * ticks; see RunControl. Pausing changes nothing but wall-clock timing: the node calls are the same.
 */
class Simulation {
   public:
    /**
     * @brief Prepares a run and builds its execution plan.
     * @param nodes The nodes in element order; must not be null.
     * @param connections Connections between them, by indices.
     * @param settings End time, end type and pacing.
     * @param reporter Receives all reports; must outlive the simulation.
     * @param clock Wall clock for pacing; must outlive the simulation.
     * @param system_name Report source for problems of the whole system.
     * @throws ConfigurationError if the system cannot run (see BuildExecutionPlan(); also a stop time before the start
     *         time or duplicate node names).
     */
    Simulation(std::vector<std::unique_ptr<Node>> nodes, std::vector<Connection> connections, const RunSettings& settings, report::Reporter& reporter, Clock& clock,
               std::string system_name);

    /**
     * @brief Runs the simulation on the calling thread, which makes every node call in the sequential execution mode
     * (see the class description for the parallel mode). Call it once.
     * @param stop_requested Set from any thread to stop the run cleanly at the next node call.
     * @return How the run ended.
     * @throws std::logic_error if called a second time.
     */
    RunResult Run(const std::atomic<bool>& stop_requested);

    /**
     * @brief Runs the simulation under a run control on the calling thread, which makes every node call in the
     * sequential execution mode.
     * The pacing of the run control applies, not the one of the settings. Call it once.
     * @param control Pause, resume, step, stop and pacing from any thread; must outlive the call.
     * @return How the run ended.
     * @throws std::logic_error if called a second time.
     */
    RunResult Run(RunControl& control);

    /// @return The execution plan.
    [[nodiscard]] const ExecutionPlan& Plan() const { return plan_; }

   private:
    class Runner;

    std::vector<std::unique_ptr<Node>> nodes_;
    std::vector<NodeInfo> infos_;
    std::vector<Connection> connections_;
    RunSettings settings_;
    report::Reporter* reporter_;
    Clock* clock_;
    std::string system_name_;
    ExecutionPlan plan_;
    bool has_run_ = false;
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_SIMULATION_H_
