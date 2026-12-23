// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/execution_plan.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "support/collecting_reporter.h"

namespace vecosim::cosim {
namespace {

using vecosim::test::CollectingReporter;

std::vector<PortDescriptor> Ports(const std::vector<std::string>& names, const std::string& message_type = "") {
    std::vector<PortDescriptor> ports;
    ports.reserve(names.size());
    for (const std::string& name : names) {
        ports.push_back(PortDescriptor {name, message_type});
    }
    return ports;
}

NodeInfo Fmu(const std::string& name, const Rational& period, const std::vector<std::string>& inputs = {}, const std::vector<std::string>& outputs = {"out"}) {
    return NodeInfo {name, period, Ports(inputs), Ports(outputs)};
}

NodeInfo BuiltIn(const std::string& name) { return NodeInfo {name, std::nullopt, Ports({"in"}), {}}; }

Connection Link(const std::size_t from_node, const std::size_t from_port, const std::size_t to_node, const std::size_t to_port) {
    return Connection {PortIndex {from_node, from_port}, PortIndex {to_node, to_port}};
}

ExecutionPlan Build(const std::vector<NodeInfo>& nodes, const std::vector<Connection>& connections) {
    CollectingReporter reporter;
    return BuildExecutionPlan(nodes, connections, reporter.reporter, "system");
}

// Returns the report of the ConfigurationError thrown by BuildExecutionPlan.
report::Report ConfigurationErrorOf(const std::vector<NodeInfo>& nodes, const std::vector<Connection>& connections) {
    try {
        Build(nodes, connections);
    } catch (const ConfigurationError& error) {
        return error.Report();
    }
    ADD_FAILURE() << "no ConfigurationError";
    return {};
}

// 30 Hz, 10 Hz and 50 Hz run on a 150 Hz base clock.
TEST(ExecutionPlanTest, BaseClockIsTheGreatestCommonDivisorOfThePeriods) {
    const ExecutionPlan plan = Build({Fmu("a", Rational(1, 30)), Fmu("b", Rational(1, 10)), Fmu("c", Rational(1, 50))}, {});

    EXPECT_EQ(plan.base_period, Rational(1, 150));
    EXPECT_EQ(plan.ticks_per_step, (std::vector<std::int64_t> {5, 15, 3}));
}

TEST(ExecutionPlanTest, BaseClockOfThirtyHertzTenHertzAndOneThirdSecond) {
    const ExecutionPlan plan = Build({Fmu("a", Rational(1, 30)), Fmu("b", Rational(1, 10)), Fmu("c", Rational(1, 3))}, {});

    EXPECT_EQ(plan.base_period, Rational(1, 30));
    EXPECT_EQ(plan.ticks_per_step, (std::vector<std::int64_t> {1, 3, 10}));
}

TEST(ExecutionPlanTest, EventDrivenNodesHaveNoTicksAndAreNotInTheOrder) {
    const ExecutionPlan plan = Build({BuiltIn("writer"), Fmu("a", Rational(1, 10))}, {Link(1, 0, 0, 0)});

    EXPECT_EQ(plan.base_period, Rational(1, 10));
    EXPECT_EQ(plan.ticks_per_step, (std::vector<std::int64_t> {0, 1}));
    EXPECT_EQ(plan.order, (std::vector<std::size_t> {1}));
}

// Producers come before consumers, whatever the element order.
TEST(ExecutionPlanTest, OrdersProducersBeforeConsumers) {
    // sink <- sensor <- source, declared consumer first
    const ExecutionPlan plan =
        Build({Fmu("sink", Rational(1, 10), {"in"}, {}), Fmu("sensor", Rational(1, 10), {"in"}), Fmu("source", Rational(1, 10))}, {Link(2, 0, 1, 0), Link(1, 0, 0, 0)});

    EXPECT_EQ(plan.order, (std::vector<std::size_t> {2, 1, 0}));
    EXPECT_TRUE(plan.delayed_connections.empty());
}

TEST(ExecutionPlanTest, BreaksTiesByElementOrder) {
    // Two sources and a diamond: d consumes b and c, which both consume a.
    const ExecutionPlan plan = Build(
        {Fmu("d", Rational(1, 10), {"x", "y"}, {}), Fmu("c", Rational(1, 10), {"in"}), Fmu("b", Rational(1, 10), {"in"}), Fmu("a", Rational(1, 10)), Fmu("e", Rational(1, 10))},
        {Link(3, 0, 1, 0), Link(3, 0, 2, 0), Link(2, 0, 0, 0), Link(1, 0, 0, 1)});

    EXPECT_EQ(plan.order, (std::vector<std::size_t> {3, 1, 2, 0, 4}));
}

// One output may feed several inputs.
TEST(ExecutionPlanTest, AllowsFanOut) {
    const ExecutionPlan plan = Build({Fmu("source", Rational(1, 10)), Fmu("a", Rational(1, 10), {"in"}), Fmu("b", Rational(1, 10), {"in"}), BuiltIn("writer")},
                                     {Link(0, 0, 1, 0), Link(0, 0, 2, 0), Link(0, 0, 3, 0)});

    EXPECT_EQ(plan.order, (std::vector<std::size_t> {0, 1, 2}));
}

// An input accepts exactly one producer.
TEST(ExecutionPlanTest, RejectsFanIn) {
    const report::Report report = ConfigurationErrorOf({Fmu("a", Rational(1, 10)), Fmu("b", Rational(1, 10)), BuiltIn("writer")}, {Link(0, 0, 2, 0), Link(1, 0, 2, 0)});

    EXPECT_EQ(report.severity, report::Severity::kError);
    EXPECT_EQ(report.source, "writer");
    EXPECT_NE(report.message.find("writer.in"), std::string::npos);
    EXPECT_NE(report.message.find("a.out"), std::string::npos);
    EXPECT_NE(report.message.find("b.out"), std::string::npos);
    EXPECT_FALSE(report.hint.empty());
}

TEST(ExecutionPlanTest, RejectsConnectionsToUnknownNodesOrPorts) {
    const std::vector<NodeInfo> nodes {Fmu("a", Rational(1, 10)), Fmu("b", Rational(1, 10), {"in"})};

    EXPECT_EQ(ConfigurationErrorOf(nodes, {Link(0, 0, 5, 0)}).source, "system");
    EXPECT_EQ(ConfigurationErrorOf(nodes, {Link(0, 1, 1, 0)}).source, "a");
    EXPECT_EQ(ConfigurationErrorOf(nodes, {Link(0, 0, 1, 1)}).source, "b");
}

// Built-ins only consume.
TEST(ExecutionPlanTest, RejectsEventDrivenProducers) {
    NodeInfo writer = BuiltIn("writer");
    writer.outputs = Ports({"out"});
    const report::Report report = ConfigurationErrorOf({Fmu("a", Rational(1, 10), {"in"}), writer}, {Link(1, 0, 0, 0)});

    EXPECT_EQ(report.source, "writer");
    EXPECT_FALSE(report.hint.empty());
}

TEST(ExecutionPlanTest, RejectsDifferentMessageTypesButAcceptsUntypedPorts) {
    const std::vector<NodeInfo> nodes {NodeInfo {"view", Rational(1, 10), {}, Ports({"out"}, "SensorView")}, NodeInfo {"data", Rational(1, 10), Ports({"in"}, "SensorData"), {}},
                                       NodeInfo {"any", std::nullopt, Ports({"in"}), {}}};

    const report::Report report = ConfigurationErrorOf(nodes, {Link(0, 0, 1, 0)});
    EXPECT_NE(report.message.find("SensorView"), std::string::npos);
    EXPECT_NE(report.message.find("SensorData"), std::string::npos);
    EXPECT_NO_THROW(Build(nodes, {Link(0, 0, 2, 0)}));
    const NodeInfo view_consumer {"sensor", Rational(1, 10), Ports({"in"}, "SensorView"), {}};
    EXPECT_NO_THROW(Build({nodes[0], view_consumer}, {Link(0, 0, 1, 0)}));
}

TEST(ExecutionPlanTest, RejectsInvalidPeriods) {
    EXPECT_EQ(ConfigurationErrorOf({Fmu("a", Rational())}, {}).source, "a");
    EXPECT_EQ(ConfigurationErrorOf({Fmu("a", Rational(-1, 10))}, {}).source, "a");
    EXPECT_EQ(ConfigurationErrorOf({BuiltIn("writer")}, {}).source, "system");
    EXPECT_EQ(ConfigurationErrorOf({}, {}).source, "system");
}

// Step sizes without a representable common base are a configuration error with a hint.
TEST(ExecutionPlanTest, RejectsStepSizesWithoutARepresentableBaseClock) {
    constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
    const report::Report report = ConfigurationErrorOf({Fmu("a", Rational(1, kMax)), Fmu("b", Rational(1, kMax - 1))}, {});

    EXPECT_EQ(report.source, "system");
    EXPECT_NE(report.hint.find("common base"), std::string::npos);
}

TEST(ExecutionPlanTest, RejectsStepSizesWhoseRatioDoesNotFit) {
    // gcd is 1 ns, so the long period would need 1e21 base ticks.
    const report::Report report = ConfigurationErrorOf({Fmu("fast", Rational(1, 1'000'000'000)), Fmu("slow", Rational(1'000'000'000'000))}, {});

    EXPECT_EQ(report.source, "system");
    EXPECT_FALSE(report.hint.empty());
}

// esmini -> sensor -> driver -> esmini. No node is free of inputs, so the search starts at the first element and
// the connection back into it closes the cycle.
TEST(ExecutionPlanTest, BreaksACycleAtTheConnectionBackToTheFirstElement) {
    CollectingReporter reporter;
    const std::vector<NodeInfo> nodes {Fmu("esmini", Rational(1, 100), {"TrafficUpdateIn"}, {"SensorViewOut"}),
                                       Fmu("sensor", Rational(1, 100), {"SensorViewIn"}, {"SensorDataOut"}),
                                       Fmu("driver", Rational(1, 100), {"SensorDataIn"}, {"TrafficUpdateOut"})};
    const std::vector<Connection> connections {Link(0, 0, 1, 0), Link(1, 0, 2, 0), Link(2, 0, 0, 0)};

    const ExecutionPlan plan = BuildExecutionPlan(nodes, connections, reporter.reporter, "system");

    EXPECT_EQ(plan.delayed_connections, (std::vector<std::size_t> {2}));
    EXPECT_EQ(plan.order, (std::vector<std::size_t> {0, 1, 2}));
    const auto reports = reporter.sink->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kInfo);
    EXPECT_EQ(reports[0].source, "esmini");
    EXPECT_NE(reports[0].message.find("driver.TrafficUpdateOut -> esmini.TrafficUpdateIn"), std::string::npos);
}

TEST(ExecutionPlanTest, CycleBreakingFollowsTheElementOrder) {
    // The same cycle with the driver declared first: now the connection into the driver is delayed.
    const ExecutionPlan plan = Build({Fmu("driver", Rational(1, 100), {"in"}), Fmu("esmini", Rational(1, 100), {"in"}), Fmu("sensor", Rational(1, 100), {"in"})},
                                     {Link(1, 0, 2, 0), Link(2, 0, 0, 0), Link(0, 0, 1, 0)});

    EXPECT_EQ(plan.delayed_connections, (std::vector<std::size_t> {1}));
    EXPECT_EQ(plan.order, (std::vector<std::size_t> {0, 1, 2}));
}

TEST(ExecutionPlanTest, SearchStartsAtNodesWithoutInputs) {
    // b <-> c is a cycle fed by a source declared last; the search enters the cycle from the source at b, so the
    // connection back from c into b is delayed although c comes first in element order.
    const ExecutionPlan plan = Build({Fmu("c", Rational(1, 10), {"in"}), Fmu("b", Rational(1, 10), {"from_source", "from_c"}), Fmu("source", Rational(1, 10))},
                                     {Link(0, 0, 1, 1), Link(1, 0, 0, 0), Link(2, 0, 1, 0)});

    EXPECT_EQ(plan.delayed_connections, (std::vector<std::size_t> {0}));
    EXPECT_EQ(plan.order, (std::vector<std::size_t> {2, 1, 0}));
}

TEST(ExecutionPlanTest, DelaysASelfConnection) {
    const ExecutionPlan plan = Build({Fmu("loop", Rational(1, 10), {"in"})}, {Link(0, 0, 0, 0)});

    EXPECT_EQ(plan.delayed_connections, (std::vector<std::size_t> {0}));
    EXPECT_EQ(plan.order, (std::vector<std::size_t> {0}));
}

TEST(ExecutionPlanTest, DelaysEveryConnectionThatClosesACycle) {
    // a -> b over two ports and b -> a: one back edge; plus a second cycle b -> c -> b.
    const ExecutionPlan plan = Build({Fmu("a", Rational(1, 10), {"in"}, {"x", "y"}), Fmu("b", Rational(1, 10), {"x", "y", "from_c"}, {"out"}), Fmu("c", Rational(1, 10), {"in"})},
                                     {Link(0, 0, 1, 0), Link(0, 1, 1, 1), Link(1, 0, 0, 0), Link(1, 0, 2, 0), Link(2, 0, 1, 2)});

    EXPECT_EQ(plan.delayed_connections, (std::vector<std::size_t> {2, 4}));
    EXPECT_EQ(plan.order, (std::vector<std::size_t> {0, 1, 2}));
}

// The plan and its reports depend only on the system.
TEST(ExecutionPlanTest, IsDeterministic) {
    const std::vector<NodeInfo> nodes {Fmu("a", Rational(1, 30), {"in"}), Fmu("b", Rational(1, 10), {"in"}), Fmu("c", Rational(1, 50), {"in"}), BuiltIn("w")};
    const std::vector<Connection> connections {Link(0, 0, 1, 0), Link(1, 0, 2, 0), Link(2, 0, 0, 0), Link(1, 0, 3, 0)};
    CollectingReporter first_reporter;
    CollectingReporter second_reporter;

    const ExecutionPlan first = BuildExecutionPlan(nodes, connections, first_reporter.reporter, "system");
    const ExecutionPlan second = BuildExecutionPlan(nodes, connections, second_reporter.reporter, "system");

    EXPECT_EQ(first.base_period, second.base_period);
    EXPECT_EQ(first.order, second.order);
    EXPECT_EQ(first.ticks_per_step, second.ticks_per_step);
    EXPECT_EQ(first.delayed_connections, second.delayed_connections);
    ASSERT_EQ(first_reporter.sink->Reports().size(), second_reporter.sink->Reports().size());
    EXPECT_EQ(first_reporter.sink->Reports()[0].message, second_reporter.sink->Reports()[0].message);
}

TEST(ExecutionPlanTest, DescribesConnections) {
    EXPECT_EQ(DescribeConnection({Fmu("camera", Rational(1, 30), {}, {"SensorDataOut"}), BuiltIn("writer")}, Link(0, 0, 1, 0)), "camera.SensorDataOut -> writer.in");
}

// Levels group the nodes that do not depend on each other: two sensors on one source share a level, a consumer of
// both is one level further, and an independent source is on the first level.
TEST(ExecutionPlanTest, LevelsGroupNodesByTheirLongestChainOfConnections) {
    // 0: fusion (a, b), 1: sensor a (view), 2: source, 3: sensor b (view), 4: other source, 5: writer
    const ExecutionPlan plan = Build({Fmu("fusion", Rational(1, 10), {"a", "b"}), Fmu("a", Rational(1, 10), {"view"}), Fmu("source", Rational(1, 10)),
                                      Fmu("b", Rational(1, 20), {"view"}), Fmu("other", Rational(1, 10)), BuiltIn("writer")},
                                     {Link(2, 0, 1, 0), Link(2, 0, 3, 0), Link(1, 0, 0, 0), Link(3, 0, 0, 1), Link(0, 0, 5, 0)});

    EXPECT_EQ(plan.order, (std::vector<std::size_t> {2, 1, 3, 0, 4}));
    EXPECT_EQ(plan.levels, (std::vector<std::vector<std::size_t>> {{2, 4}, {1, 3}, {0}}));
}

// A chain that is longer on one path puts the node after the longest path.
TEST(ExecutionPlanTest, ALevelFollowsTheLongestPath) {
    // source -> a -> b -> sink, source -> sink
    const ExecutionPlan plan = Build({Fmu("source", Rational(1)), Fmu("a", Rational(1), {"in"}), Fmu("b", Rational(1), {"in"}), Fmu("sink", Rational(1), {"x", "y"})},
                                     {Link(0, 0, 1, 0), Link(1, 0, 2, 0), Link(2, 0, 3, 0), Link(0, 0, 3, 1)});

    EXPECT_EQ(plan.levels, (std::vector<std::vector<std::size_t>> {{0}, {1}, {2}, {3}}));
}

// The consumer of a delayed connection comes on a lower level than its producer, as in the order.
TEST(ExecutionPlanTest, TheConsumerOfADelayedConnectionHasALowerLevel) {
    // driver -> esmini (delayed back edge) and esmini -> driver
    const ExecutionPlan plan = Build({Fmu("esmini", Rational(1), {"in"}), Fmu("driver", Rational(1), {"in"})}, {Link(0, 0, 1, 0), Link(1, 0, 0, 0)});

    EXPECT_EQ(plan.delayed_connections, (std::vector<std::size_t> {1}));
    EXPECT_EQ(plan.levels, (std::vector<std::vector<std::size_t>> {{0}, {1}}));
}

}  // namespace
}  // namespace vecosim::cosim
