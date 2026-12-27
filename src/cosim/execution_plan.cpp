// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/execution_plan.h"

#include <algorithm>
#include <functional>
#include <map>
#include <utility>

#include <queue>

#include "cosim/cosim_error.h"

namespace vecosim::cosim {

namespace {

std::string PortName(const std::vector<PortDescriptor>& ports, const std::size_t index) { return ports[index].name; }

void ValidatePeriods(const std::vector<NodeInfo>& nodes, const std::string& system_name) {
    bool any_period = false;
    for (const NodeInfo& node : nodes) {
        if (!node.period) {
            continue;
        }
        any_period = true;
        if (*node.period <= Rational()) {
            ThrowConfigurationError(node.name, "The step size " + node.period->ToString() + " is not positive.", "Set a positive step size, e.g. 1/30 or 0.05.");
        }
    }
    if (!any_period) {
        ThrowConfigurationError(system_name, "The system has no node with a step size, so nothing would run.", "Add at least one FMU to the system.");
    }
}

void ValidateConnection(const std::vector<NodeInfo>& nodes, const Connection& connection, const std::string& system_name) {
    if (connection.from.node >= nodes.size() || connection.to.node >= nodes.size()) {
        ThrowConfigurationError(system_name, "A connection refers to a node that does not exist.", "Remove the connection or add the node.");
    }
    const NodeInfo& producer = nodes[connection.from.node];
    const NodeInfo& consumer = nodes[connection.to.node];
    if (connection.from.port >= producer.outputs.size()) {
        ThrowConfigurationError(producer.name, "A connection starts at an output of " + producer.name + " that does not exist.", "Connect an existing output port of the node.");
    }
    if (connection.to.port >= consumer.inputs.size()) {
        ThrowConfigurationError(consumer.name, "A connection ends at an input of " + consumer.name + " that does not exist.", "Connect an existing input port of the node.");
    }
    if (!producer.period) {
        ThrowConfigurationError(producer.name, producer.name + " has no step size and cannot produce messages.", "Connect the input to an output of an FMU.");
    }
    const std::string& produced = producer.outputs[connection.from.port].message_type;
    const std::string& consumed = consumer.inputs[connection.to.port].message_type;
    if (!produced.empty() && !consumed.empty() && produced != consumed) {
        ThrowConfigurationError(consumer.name, "The connection " + DescribeConnection(nodes, connection) + " joins a " + produced + " output to a " + consumed + " input.",
                                "Connect outputs only to inputs of the same OSI message type.");
    }
}

// Every input has at most one producer.
void ValidateNoFanIn(const std::vector<NodeInfo>& nodes, const std::vector<Connection>& connections) {
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> producer_of_input;
    for (std::size_t index = 0; index < connections.size(); ++index) {
        const Connection& connection = connections[index];
        const auto [entry, inserted] = producer_of_input.emplace(std::make_pair(connection.to.node, connection.to.port), index);
        if (!inserted) {
            const NodeInfo& consumer = nodes[connection.to.node];
            const Connection& first = connections[entry->second];
            ThrowConfigurationError(consumer.name,
                                    "The input " + consumer.name + "." + PortName(consumer.inputs, connection.to.port) + " has more than one producer (" +
                                        nodes[first.from.node].name + "." + PortName(nodes[first.from.node].outputs, first.from.port) + " and " + nodes[connection.from.node].name +
                                        "." + PortName(nodes[connection.from.node].outputs, connection.from.port) + ").",
                                    "Connect each input to exactly one output; record or show further streams with further inputs or nodes.");
        }
    }
}

// ValidatePeriods() has ensured that at least one node has a positive period.
Rational BasePeriod(const std::vector<NodeInfo>& nodes, const std::string& system_name) {
    Rational base;  // zero until the first period
    try {
        for (const NodeInfo& node : nodes) {
            if (const auto& period = node.period) {
                base = base == Rational() ? *period : Gcd(base, *period);
            }
        }
    } catch (const RationalOverflow&) {
        ThrowConfigurationError(system_name, "The step sizes of the system have no common base clock that can be represented exactly.",
                                "Choose step sizes with a common base, e.g. multiples of 1 ms or fractions such as 1/30 and 1/60.");
    }
    return base;
}

// Outgoing connections of every node, in the order the depth-first search follows them.
std::vector<std::vector<std::size_t>> OutgoingConnections(const std::size_t node_count, const std::vector<Connection>& connections) {
    std::vector<std::vector<std::size_t>> outgoing(node_count);
    for (std::size_t index = 0; index < connections.size(); ++index) {
        outgoing[connections[index].from.node].push_back(index);
    }
    for (auto& list : outgoing) {
        std::stable_sort(list.begin(), list.end(), [&](const std::size_t lhs, const std::size_t rhs) { return connections[lhs].to.node < connections[rhs].to.node; });
    }
    return outgoing;
}

// Roots of the depth-first search: nodes without connected inputs first, then all others, each in element order.
std::vector<std::size_t> SearchRoots(const std::size_t node_count, const std::vector<Connection>& connections) {
    std::vector<bool> has_input(node_count, false);
    for (const Connection& connection : connections) {
        has_input[connection.to.node] = true;
    }
    std::vector<std::size_t> roots;
    for (std::size_t node = 0; node < node_count; ++node) {
        if (!has_input[node]) {
            roots.push_back(node);
        }
    }
    for (std::size_t node = 0; node < node_count; ++node) {
        if (has_input[node]) {
            roots.push_back(node);
        }
    }
    return roots;
}

// Connections that reach a node on the current search path (back edges), found by an iterative depth-first search.
std::vector<std::size_t> FindDelayedConnections(const std::size_t node_count, const std::vector<Connection>& connections) {
    enum class Mark : std::uint8_t { kNew, kOnPath, kDone };
    const std::vector<std::vector<std::size_t>> outgoing = OutgoingConnections(node_count, connections);
    std::vector<Mark> marks(node_count, Mark::kNew);
    std::vector<std::size_t> delayed;

    struct Frame {
        std::size_t node;
        std::size_t next_edge;
    };

    for (const std::size_t root : SearchRoots(node_count, connections)) {
        if (marks[root] != Mark::kNew) {
            continue;
        }
        std::vector<Frame> path {Frame {root, 0}};
        marks[root] = Mark::kOnPath;
        while (!path.empty()) {
            Frame& frame = path.back();
            if (frame.next_edge == outgoing[frame.node].size()) {
                marks[frame.node] = Mark::kDone;
                path.pop_back();
                continue;
            }
            const std::size_t connection = outgoing[frame.node][frame.next_edge++];
            const std::size_t target = connections[connection].to.node;
            if (marks[target] == Mark::kOnPath) {
                delayed.push_back(connection);
            } else if (marks[target] == Mark::kNew) {
                marks[target] = Mark::kOnPath;
                path.push_back(Frame {target, 0});  // invalidates frame, which is not used afterwards
            }
        }
    }
    std::sort(delayed.begin(), delayed.end());
    return delayed;
}

// Kahn's algorithm over the nodes with a period, without the delayed connections; ties by lowest element index.
// Fills plan.order and plan.levels.
void SortTopologically(const std::vector<NodeInfo>& nodes, const std::vector<Connection>& connections, const std::vector<bool>& is_delayed, ExecutionPlan& plan) {
    std::vector<std::size_t> pending_inputs(nodes.size(), 0);
    std::vector<std::vector<std::size_t>> successors(nodes.size());
    for (std::size_t index = 0; index < connections.size(); ++index) {
        if (!is_delayed[index]) {
            successors[connections[index].from.node].push_back(connections[index].to.node);
            pending_inputs[connections[index].to.node] += 1;
        }
    }
    std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
    for (std::size_t node = 0; node < nodes.size(); ++node) {
        if (pending_inputs[node] == 0) {
            ready.push(node);
        }
    }
    std::vector<std::size_t> level(nodes.size(), 0);
    while (!ready.empty()) {
        const std::size_t node = ready.top();
        ready.pop();
        if (nodes[node].period) {
            plan.order.push_back(node);
        }
        for (const std::size_t successor : successors[node]) {
            level[successor] = std::max(level[successor], level[node] + 1);
            if (--pending_inputs[successor] == 0) {
                ready.push(successor);
            }
        }
    }
    // Only producers have successors, and every producer has a period, so the levels of the nodes with a period have
    // no gaps.
    for (const std::size_t node : plan.order) {
        if (plan.levels.size() <= level[node]) {
            plan.levels.resize(level[node] + 1);
        }
        plan.levels[level[node]].push_back(node);
    }
}

}  // namespace

ExecutionPlan BuildExecutionPlan(const std::vector<NodeInfo>& nodes, const std::vector<Connection>& connections, report::Reporter& reporter, const std::string& system_name) {
    ValidatePeriods(nodes, system_name);
    for (const Connection& connection : connections) {
        ValidateConnection(nodes, connection, system_name);
    }
    ValidateNoFanIn(nodes, connections);

    ExecutionPlan plan;
    plan.base_period = BasePeriod(nodes, system_name);
    plan.ticks_per_step.resize(nodes.size(), 0);
    try {
        for (std::size_t node = 0; node < nodes.size(); ++node) {
            if (const auto& period = nodes[node].period) {
                // An integer by construction of the greatest common divisor.
                plan.ticks_per_step[node] = (*period / plan.base_period).Numerator();
            }
        }
    } catch (const RationalOverflow&) {
        ThrowConfigurationError(system_name, "The step sizes of the system differ too much to share one base clock.",
                                "Choose step sizes with a common base whose ratios fit into 64 bits, e.g. 1 ms and 10 s instead of 1 ns and 1e12 s.");
    }

    plan.delayed_connections = FindDelayedConnections(nodes.size(), connections);
    std::vector<bool> is_delayed(connections.size(), false);
    for (const std::size_t index : plan.delayed_connections) {
        is_delayed[index] = true;
        const Connection& connection = connections[index];
        const std::string& producer = nodes[connection.from.node].name;
        const std::string& consumer = nodes[connection.to.node].name;
        std::string message = "The connection ";
        message += DescribeConnection(nodes, connection);
        message += " closes a cycle; ";
        message += consumer;
        message += " receives the output of ";
        message += producer;
        message += "'s previous step.";
        reporter.Submit(report::Report {report::Severity::kInfo, consumer, std::move(message), ""});
    }
    SortTopologically(nodes, connections, is_delayed, plan);
    return plan;
}

std::string DescribeConnection(const std::vector<NodeInfo>& nodes, const Connection& connection) {
    const NodeInfo& producer = nodes[connection.from.node];
    const NodeInfo& consumer = nodes[connection.to.node];
    return producer.name + "." + PortName(producer.outputs, connection.from.port) + " -> " + consumer.name + "." + PortName(consumer.inputs, connection.to.port);
}

}  // namespace vecosim::cosim
