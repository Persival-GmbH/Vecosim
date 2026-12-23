// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_EXECUTION_PLAN_H_
#define VECOSIM_COSIM_EXECUTION_PLAN_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "cosim/node.h"
#include "cosim/rational.h"
#include "report/reporter.h"

namespace vecosim::cosim {

/// What the planner needs to know about a node.
struct NodeInfo {
    std::string name;                     ///< Node name, for reports.
    std::optional<Rational> period;       ///< Step size; no value for an event-driven built-in.
    std::vector<PortDescriptor> inputs;   ///< Input ports.
    std::vector<PortDescriptor> outputs;  ///< Output ports.
};

/// A port of a node, by indices.
struct PortIndex {
    std::size_t node = 0;  ///< Index of the node.
    std::size_t port = 0;  ///< Index of the port among the node's inputs or outputs.
};

/// A connection from an output to an input, by indices.
struct Connection {
    PortIndex from;  ///< The producing output.
    PortIndex to;    ///< The consuming input.
};

/// The static schedule of a system: a pure function of its nodes and connections.
struct ExecutionPlan {
    Rational base_period;  ///< Greatest common divisor of all periods.
    /// Nodes with a period in execution order within a tick: producers before consumers, ties broken by element
    /// order.
    std::vector<std::size_t> order;
    /// Per node: its period in base ticks; the node fires on tick k if k is a multiple. 0 for event-driven nodes.
    std::vector<std::int64_t> ticks_per_step;
    /// Indices of the connections that close a cycle, ascending. Their consumer steps before their producer in a
    /// tick and so receives the producer's output of its previous step.
    std::vector<std::size_t> delayed_connections;
    /// The nodes of `order` grouped by level, each level in execution order. A node's level is the length of the
    /// longest chain of connections (without the delayed ones) that leads to it, so a node only depends on nodes of
    /// lower levels within a tick: the nodes of one level can step at the same time (ExecutionMode::kParallel).
    std::vector<std::vector<std::size_t>> levels;
};

/**
 * @brief Builds the execution plan of a system.
 *
 * - **Base clock:** gcd of all periods; each period is an integer number of base ticks.
 * - **Cycles:** depth-first search over the connection graph. The roots are first the nodes without connected
 *   inputs, then all others, each group in element order; the connections of a node are followed in the order of their
 *   consumers' element index, then of their index in `connections`. A connection that reaches a node still on the
 *   search path closes a cycle and is delayed (including a node connected to itself). Each delayed connection is
 *   reported once as Info. The rule depends only on the element order and the graph, so it is the same in every run.
 * - **Order:** the remaining graph is sorted topologically; among nodes that are ready at the same time the one
 *   with the lowest element index goes first.
 * - **Levels:** the nodes of the order grouped by their longest chain of non-delayed connections from a node without
 *   such inputs. The consumer of a delayed connection always has a lower level than its producer (or is the producer),
 *   so stepping level by level gives every node the same inputs as stepping in order.
 *
 * @param nodes The nodes in element order.
 * @param connections The connections.
 * @param reporter Receives an Info per delayed connection.
 * @param system_name Report source for problems not tied to one node.
 * @return The plan.
 * @throws ConfigurationError if a connection refers to an unknown node or port, joins ports of different message types,
 *         starts at an event-driven node or ends at an input that already has a producer (no fan-in); if a
 *         period is not positive; if no node has a period; or if the base period cannot be represented.
 */
ExecutionPlan BuildExecutionPlan(const std::vector<NodeInfo>& nodes, const std::vector<Connection>& connections, report::Reporter& reporter, const std::string& system_name);

/**
 * @brief Describes a connection for messages, e.g. "camera.OSMPSensorDataOut -> writer.OSMPIn".
 * @param nodes The nodes.
 * @param connection A valid connection between them.
 * @return The description.
 */
std::string DescribeConnection(const std::vector<NodeInfo>& nodes, const Connection& connection);

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_EXECUTION_PLAN_H_
