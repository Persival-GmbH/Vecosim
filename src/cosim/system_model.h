// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_SYSTEM_MODEL_H_
#define VECOSIM_COSIM_SYSTEM_MODEL_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "cosim/rational.h"
#include "cosim/run_settings.h"

namespace vecosim::cosim {

/// Kind of a node of a system.
enum class NodeKind : std::uint8_t {
    kFmu,          ///< An FMU, stepped at its own rate.
    kTraceWriter,  ///< Built-in, event-driven: writes one input stream to an OSI trace file.
    kVisualizer,   ///< Built-in, event-driven: forwards its input streams to the 3D view.
    kTracePlayer,  ///< Built-in, stepped like an FMU: plays the messages of an OSI trace file on its one output.
};

/// A port of a node, by names, as stored in the SSD.
struct PortRef {
    std::string node;  ///< Node name.
    std::string port;  ///< Port name, e.g. "OSMPSensorViewOut".
};

/// A connection from an output to an input (one OSMP link).
struct ModelConnection {
    PortRef from;  ///< The producing output.
    PortRef to;    ///< The consuming input.
};

/// A parameter value set on a node (FMU parameter or built-in setting).
struct ParameterValue {
    std::string name;                                             ///< Parameter name.
    std::variant<double, std::int32_t, bool, std::string> value;  ///< Typed value.
    bool is_path = false;                                         ///< A path relative to the SSD in the file, absolute in memory.
};

/// Position of a node on the orchestration canvas, kept for a stable round trip.
struct Geometry {
    double x1 = 0.0;  ///< Left.
    double y1 = 0.0;  ///< Top.
    double x2 = 0.0;  ///< Right.
    double y2 = 0.0;  ///< Bottom.
};

/// A node of a system as stored in the SSD.
struct NodeModel {
    std::string name;                        ///< Unique name within the system.
    NodeKind kind = NodeKind::kFmu;          ///< Kind.
    std::filesystem::path source;            ///< FMU file (absolute in memory); empty for built-ins.
    std::optional<Rational> step_size;       ///< Configured period; see ResolvePeriod().
    std::vector<ParameterValue> parameters;  ///< Parameter values.
    std::optional<Geometry> geometry;        ///< Canvas position.
    /// Visualizer only: the input that is the ground-truth source, e.g. "OSMPIn[2]"; none: the default.
    std::optional<std::string> ground_truth_input;
    /// Stepped alone, never at the same time as another node, also in the parallel execution mode.
    bool exclude_from_parallel = false;
};

/// A co-simulation system in memory, independent of the SSP file format.
struct SystemModel {
    std::string name;                                      ///< System name.
    std::vector<NodeModel> nodes;                          ///< Nodes in element order; the order is part of the determinism.
    std::vector<ModelConnection> connections;              ///< Connections in file order.
    Rational start_time;                                   ///< DefaultExperiment startTime.
    std::optional<Rational> stop_time;                     ///< DefaultExperiment stopTime.
    EndType end_type = EndType::kFirstComponent;           ///< End type.
    std::optional<PacingMode> pacing;                      ///< Stored pacing mode, if any.
    ExecutionMode execution = ExecutionMode::kSequential;  ///< Execution mode.
};

/// Settings given on the command line; each one overrides the system's value.
struct RunOverrides {
    std::optional<Rational> stop_time;       ///< --end-time.
    std::optional<EndType> end_type;         ///< End type option.
    std::optional<PacingMode> pacing;        ///< --pacing.
    std::optional<ExecutionMode> execution;  ///< --execution.
};

/// The step size of an FMU without a configured or declared step size: 100 ms.
Rational DefaultStepSize();

/**
 * @brief The period an FMU node is stepped with.
 * @param configured The step size configured in the system, if any.
 * @param fmu_default The FMU's DefaultExperiment stepSize, if any (parsed exactly with Rational::Parse).
 * @return The configured step size, else the FMU's default, else DefaultStepSize(). Values that are not positive are
 *         skipped.
 */
Rational ResolvePeriod(const std::optional<Rational>& configured, const std::optional<Rational>& fmu_default);

/**
 * @brief Resolves the settings of a run with the precedence command line > system > default (also for the execution
 * mode).
 *
 * Exception: headless runs ignore the pacing mode stored in the system and run Unlimited unless the command line says
 * otherwise, because pacing is a viewing preference of the GUI.
 *
 * @param system The system.
 * @param overrides Values from the command line.
 * @param headless Whether the run has no GUI.
 * @return The settings.
 */
RunSettings ResolveRunSettings(const SystemModel& system, const RunOverrides& overrides, bool headless);

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_SYSTEM_MODEL_H_
