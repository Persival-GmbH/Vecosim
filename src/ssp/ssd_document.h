// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_SSD_DOCUMENT_H_
#define VECOSIM_SSP_SSD_DOCUMENT_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cosim/run_settings.h"
#include "cosim/system_model.h"

namespace vecosim::ssp {

/// Namespace of SSD elements (SSP 1.0).
inline constexpr std::string_view kSsdNamespace = "http://ssp-standard.org/SSP1/SystemStructureDescription";
/// Namespace of the common SSP elements, e.g. `ssc:Integer` and `ssc:Annotation`.
inline constexpr std::string_view kSscNamespace = "http://ssp-standard.org/SSP1/SystemStructureCommon";
/// Namespace of SSP parameter values (`ssv:ParameterSet`).
inline constexpr std::string_view kSsvNamespace = "http://ssp-standard.org/SSP1/SystemStructureParameterValues";
/// Namespace of Vecosim's settings inside its annotations.
inline constexpr std::string_view kVecosimNamespace = "http://persival.de/vecosim/ssd/1";
/// Annotation type of Vecosim's settings.
inline constexpr std::string_view kVecosimAnnotationType = "de.persival.vecosim";

/// Component type of an FMU (the SSP default).
inline constexpr std::string_view kFmuComponentType = "application/x-fmu-sharedlibrary";
/// Component type of the built-in trace writer.
inline constexpr std::string_view kTraceWriterComponentType = "application/x-vecosim-trace-writer";
/// Component type of the built-in visualizer.
inline constexpr std::string_view kVisualizerComponentType = "application/x-vecosim-visualizer";
/// Component type of the built-in trace player.
inline constexpr std::string_view kTracePlayerComponentType = "application/x-vecosim-trace-player";
/// Component source of the built-in trace writer: a URN, so other tools do not look for a file.
inline constexpr std::string_view kTraceWriterSource = "urn:de.persival.vecosim:trace-writer";
/// Component source of the built-in visualizer.
inline constexpr std::string_view kVisualizerSource = "urn:de.persival.vecosim:visualizer";
/// Component source of the built-in trace player.
inline constexpr std::string_view kTracePlayerSource = "urn:de.persival.vecosim:trace-player";
/// The only input of a trace writer: each recorded stream has its own trace writer.
inline constexpr std::string_view kTraceWriterInput = "OSMPIn";
/// The trace writer parameter that is always a path.
inline constexpr std::string_view kTraceWriterOutputFolder = "output_folder";
/// The trace writer parameter with the file format: "osi" (binary trace, the default if not set) or "mcap".
inline constexpr std::string_view kTraceWriterFormat = "format";
/// The only output of a trace player: each played stream has its own trace player.
inline constexpr std::string_view kTracePlayerOutput = "OSMPOut";
/// The trace player parameter with the trace file to play (.osi or .mcap); always a path.
inline constexpr std::string_view kTracePlayerTraceFile = "trace_file";
/// The trace player parameter with the channel (topic) of an MCAP file to play; empty: the only OSI channel.
inline constexpr std::string_view kTracePlayerChannel = "channel";
/// Name the writer gives an `ssv:ParameterSet` that has none of another tool; not kept as foreign content when read.
inline constexpr std::string_view kDefaultParameterSetName = "parameters";

/// Number of SSD connectors of an OSMP port and of SSD connections of an OSMP connection: base.lo, base.hi and size.
inline constexpr std::size_t kOsmpPartCount = 3;

/**
 * @brief An attribute that Vecosim does not interpret, kept so that saving does not lose it.
 */
struct ForeignAttribute {
    std::string name;   ///< Attribute name without prefix, e.g. "description".
    std::string value;  ///< Value as read (unescaped).
};

/**
 * @brief An XML element that Vecosim does not interpret (another tool's annotation, connector geometry, ...), kept so
 * that saving does not lose it.
 */
struct ForeignElement {
    std::string name;  ///< Local name, e.g. "ConnectorGeometry"; decides where the element is written.
    /// The element on one line without comments, with the namespace declarations it needs that the written file does
    /// not declare at its root, e.g. `<ssc:Annotation type="..." xmlns:mc="..."><mc:Task endType="end_time"/></ssc:Annotation>`.
    std::string xml;
};

/**
 * @brief The content of one SSD element that Vecosim keeps without interpreting it. Comments are not kept; they have
 * no fixed place in a rewritten file.
 */
struct ForeignContent {
    std::vector<ForeignAttribute> attributes;  ///< Attributes without prefix, in file order; not namespace declarations, not generationDateAndTime.
    std::vector<ForeignElement> elements;      ///< Child elements in file order, without `ssd:Annotations`.
    std::vector<ForeignElement> annotations;   ///< `ssc:Annotation` elements of other types than Vecosim's (or not interpreted here), in file order.

    /// Whether nothing is kept.
    [[nodiscard]] bool Empty() const { return attributes.empty() && elements.empty() && annotations.empty(); }
};

/// Direction of a port.
enum class PortDirection : std::uint8_t {
    kInput,   ///< Connector kind "input".
    kOutput,  ///< Connector kind "output".
};

/**
 * @brief An OSMP port of a component: one binary variable, stored in the SSD as the three `ssc:Integer` connectors
 * `<name>.base.lo`, `<name>.base.hi` and `<name>.size`, as OpenMCx and easySSP expect for FMI 2.0 FMUs.
 */
struct SsdPort {
    std::string name;                                 ///< Name of the binary variable, e.g. "OSMPSensorViewIn".
    PortDirection direction = PortDirection::kInput;  ///< Direction.
    /// Foreign content of the three connectors base.lo, base.hi and size, e.g. their `ssd:ConnectorGeometry`.
    std::array<ForeignContent, kOsmpPartCount> connectors;
};

/// Type of a parameter value (`ssv:Real`, `ssv:Integer`, `ssv:Boolean`, `ssv:String`).
enum class ParameterType : std::uint8_t {
    kReal,     ///< `ssv:Real`.
    kInteger,  ///< `ssv:Integer`.
    kBoolean,  ///< `ssv:Boolean`.
    kString,   ///< `ssv:String`.
};

/// A parameter value of a component, as written in the SSD.
struct SsdParameter {
    std::string name;                           ///< Parameter name.
    ParameterType type = ParameterType::kReal;  ///< Value type.
    /// The value as written in the file ("135", "1e-3", "true"), so that saving keeps it unchanged. A path
    /// parameter holds the absolute path (generic format, forward slashes).
    std::string value;
    bool is_path = false;                            ///< Listed as a path in Vecosim's annotation: FMI 2.0 cannot mark them; only for String parameters.
    ForeignContent foreign;                          ///< Foreign content of the `ssv:Parameter` element, e.g. its description.
    std::vector<ForeignAttribute> value_attributes;  ///< Other attributes of the value element, e.g. the unit of an `ssv:Real`.
};

/// `ssd:ElementGeometry` of a component, as written in the file.
struct SsdGeometry {
    std::string x1;                            ///< Left.
    std::string y1;                            ///< Top.
    std::string x2;                            ///< Right.
    std::string y2;                            ///< Bottom.
    std::vector<ForeignAttribute> attributes;  ///< Other attributes, e.g. iconFixedAspectRatio.
};

/// A component: an FMU or a built-in node.
struct SsdComponent {
    std::string name;                              ///< Unique name within the system.
    cosim::NodeKind kind = cosim::NodeKind::kFmu;  ///< FMU or built-in.
    std::string source;                            ///< Absolute FMU path (generic format) for FMUs; empty for built-ins.
    std::vector<SsdPort> ports;                    ///< OSMP ports in file order.
    std::optional<SsdGeometry> geometry;           ///< Canvas position.
    std::vector<SsdParameter> parameters;          ///< Parameter values in file order.
    std::optional<std::string> step_size;          ///< Step size as written ("1/30", "0.05"); none: the FMU's default.
    /// Visualizer only: the input that is the ground-truth source, e.g. "OSMPIn[2]" (`groundTruthInput` in Vecosim's
    /// annotation); none: the first SensorView input, else the first input.
    std::optional<std::string> ground_truth_input;
    /// Stepped alone in the parallel execution mode (`excludeFromParallelExecution="true"` in Vecosim's annotation).
    bool exclude_from_parallel = false;
    /// Foreign content of the `ssd:Component` element: attributes such as description, other tools' annotations (e.g.
    /// OpenMCx's `com.avl.model.connect.ssp.component`, whose deltaTime follows the step size, see SetOpenMcxStepSize()).
    ForeignContent foreign;
    std::vector<ForeignElement> other_connectors;  ///< Connectors that are not OSMP ports (ignored), written after the ports.
    ForeignContent parameter_binding;              ///< Foreign content of the first `ssd:ParameterBinding`, e.g. an `ssd:ParameterMapping`.
    /// Foreign content of the first `ssv:ParameterSet`, e.g. its name and generationTool; the name is written instead of
    /// the default kDefaultParameterSetName, which is not kept.
    ForeignContent parameter_set;
};

/// `ssd:DefaultExperiment` with Vecosim's settings.
struct SsdExperiment {
    std::optional<std::string> start_time;          ///< startTime as written.
    std::optional<std::string> stop_time;           ///< stopTime as written.
    std::optional<cosim::EndType> end_type;         ///< End type.
    std::optional<cosim::PacingMode> pacing;        ///< Pacing mode; none: not stored, the GUI's last choice applies.
    std::optional<cosim::ExecutionMode> execution;  ///< Execution mode; none: not stored, sequential.
    /// Foreign content of `ssd:DefaultExperiment`, e.g. OpenMCx's `com.avl.model.connect.ssp.task` annotation, whose
    /// endType follows the end type (SetOpenMcxEndType()).
    ForeignContent foreign;
};

/**
 * @brief One OSMP connection with the foreign content of its three SSD connections.
 */
struct SsdConnection : cosim::ModelConnection {
    /// Foreign content of the SSD connections of base.lo, base.hi and size, e.g. suppressUnitConversion or
    /// `ssd:ConnectionGeometry`. A new connection has none.
    std::array<ForeignContent, kOsmpPartCount> parts;

    SsdConnection() = default;

    /**
     * @brief A connection without foreign content.
     * @param from_port The producing output.
     * @param to_port The consuming input.
     */
    SsdConnection(cosim::PortRef from_port, cosim::PortRef to_port);

    /**
     * @brief A connection without foreign content.
     * @param connection The connection.
     */
    SsdConnection(
        cosim::ModelConnection connection);  // NOLINT(google-explicit-constructor,hicpp-explicit-conversions): a plain connection is an SSD connection without foreign content.
};

/**
 * @brief An SSD connection that Vecosim ignores but keeps, e.g. one between OSMP configuration variables:
 * written back unchanged, renamed with its components, and removed with them.
 */
struct SsdIgnoredConnection {
    std::string start_element;    ///< startElement.
    std::string start_connector;  ///< startConnector.
    std::string end_element;      ///< endElement.
    std::string end_connector;    ///< endConnector.
    ForeignContent foreign;       ///< Other attributes and child elements.
};

/**
 * @brief The subset of an SSD that Vecosim supports, without loss: what is needed to write an unchanged system back
 * byte for byte.
 *
 * In contrast to cosim::SystemModel, numbers keep their text and every component keeps its ports, so this is what an
 * editor works on; ToSystemModel() derives the model the scheduler runs. Paths are absolute in memory and relative to
 * the SSD in the file, so a system can be saved to another folder; a file that refers to files outside its
 * folder by absolute path keeps them absolute (absolute_outside_paths).
 */
struct SsdDocument {
    std::string name;                                       ///< System name.
    std::vector<SsdComponent> components;                   ///< Components in element order.
    std::vector<SsdConnection> connections;                 ///< OSMP connections by port name, in file order.
    std::vector<SsdIgnoredConnection> ignored_connections;  ///< Connections Vecosim ignores, kept for other tools.
    SsdExperiment experiment;                               ///< Default experiment.
    /// Foreign content of the root element: attributes such as generationTool (kept, not replaced by Vecosim),
    /// elements such as `ssd:Units`, and other tools' annotations (e.g. easySSP's).
    ForeignContent root_foreign;
    /// Foreign content of `ssd:System`: attributes such as description, elements such as `ssd:SystemGeometry`, and
    /// annotations. An `ssd:ParameterBindings` of the system without any parameter is dropped.
    ForeignContent system_foreign;
    /// The file had XML comments, which are not kept: the first save says so once. Not compared by
    /// operator==.
    bool had_comments = false;
    /// FMU sources and path parameters outside the SSD folder are written as absolute paths, paths inside it relative:
    /// set when the file referred to a file outside its folder by an absolute path, e.g. a copy of an example
    /// system, so that saving keeps the file's style. Not compared by operator==.
    bool absolute_outside_paths = false;
};

/// Equality of foreign attributes.
bool operator==(const ForeignAttribute& lhs, const ForeignAttribute& rhs);
/// Equality of foreign elements.
bool operator==(const ForeignElement& lhs, const ForeignElement& rhs);
/// Equality of foreign content.
bool operator==(const ForeignContent& lhs, const ForeignContent& rhs);
/// Equality of ports, including their foreign content.
bool operator==(const SsdPort& lhs, const SsdPort& rhs);
/// Equality of parameters, including their foreign content.
bool operator==(const SsdParameter& lhs, const SsdParameter& rhs);
/// Equality of geometries, as written.
bool operator==(const SsdGeometry& lhs, const SsdGeometry& rhs);
/// Equality of components, including their foreign content.
bool operator==(const SsdComponent& lhs, const SsdComponent& rhs);
/// Equality of experiments, including their foreign content.
bool operator==(const SsdExperiment& lhs, const SsdExperiment& rhs);
/// Equality of connections, including their foreign content.
bool operator==(const SsdConnection& lhs, const SsdConnection& rhs);
/// Equality of ignored connections.
bool operator==(const SsdIgnoredConnection& lhs, const SsdIgnoredConnection& rhs);
/// Equality of documents, all content including foreign content; SsdDocument::had_comments and
/// SsdDocument::absolute_outside_paths are not compared.
bool operator==(const SsdDocument& lhs, const SsdDocument& rhs);

/// Inequality of documents, the negation of operator==.
inline bool operator!=(const SsdDocument& lhs, const SsdDocument& rhs) { return !(lhs == rhs); }

/**
 * @brief Returns the SSD component type of a node kind.
 * @param kind The node kind.
 * @return E.g. kTraceWriterComponentType.
 */
std::string_view ComponentType(cosim::NodeKind kind);

/**
 * @brief Returns the component source of a built-in node kind.
 * @param kind kTraceWriter, kVisualizer or kTracePlayer.
 * @return The URN; empty for kFmu.
 */
std::string_view BuiltInSource(cosim::NodeKind kind);

/**
 * @brief Returns the parameter of a built-in node kind that is always a path.
 * @param kind The node kind.
 * @return kTraceWriterOutputFolder, kTracePlayerTraceFile, or empty for kFmu and kVisualizer.
 */
std::string_view BuiltInPathParameter(cosim::NodeKind kind);

/**
 * @brief Returns the text of an end type in Vecosim's annotation.
 * @param end_type The end type.
 * @return "end-time" or "first-component".
 */
std::string_view EndTypeText(cosim::EndType end_type);

/**
 * @brief Parses the end type of Vecosim's annotation.
 * @param text "end-time" or "first-component".
 * @return The end type, or no value for other text.
 */
std::optional<cosim::EndType> ParseEndType(std::string_view text);

/**
 * @brief Returns the text of a pacing mode in Vecosim's annotation.
 * @param pacing The pacing mode.
 * @return "real-time-limited" or "unlimited".
 */
std::string_view PacingText(cosim::PacingMode pacing);

/**
 * @brief Parses the pacing mode of Vecosim's annotation.
 * @param text "real-time-limited" or "unlimited".
 * @return The pacing mode, or no value for other text.
 */
std::optional<cosim::PacingMode> ParsePacing(std::string_view text);

/**
 * @brief Returns the text of an execution mode in Vecosim's annotation.
 * @param execution The execution mode.
 * @return "sequential" or "parallel".
 */
std::string_view ExecutionText(cosim::ExecutionMode execution);

/**
 * @brief Parses the execution mode of Vecosim's annotation.
 * @param text "sequential" or "parallel".
 * @return The execution mode, or no value for other text.
 */
std::optional<cosim::ExecutionMode> ParseExecution(std::string_view text);

/**
 * @brief Checks whether a port name is an OSMP configuration variable such as "OSMPSensorViewInConfig" or
 * "OSMPSensorViewInConfigRequest[2]", whose connections the engine handles itself.
 * @param port The port name.
 * @return True for configuration variables.
 */
bool IsConfigurationPort(std::string_view port);

/// Annotation type of OpenMCx's run settings on `ssd:DefaultExperiment` (`Task` with endType and deltaTime).
inline constexpr std::string_view kOpenMcxTaskType = "com.avl.model.connect.ssp.task";
/// Annotation type of OpenMCx's settings of a component (`Component` with deltaTime).
inline constexpr std::string_view kOpenMcxComponentType = "com.avl.model.connect.ssp.component";

/**
 * @brief Updates the step size in a component's OpenMCx annotation, where the reader may have taken it from, so that
 * OpenMCx and Vecosim see the same system. Only an existing deltaTime attribute is changed; without
 * one nothing is added.
 * @param component The component; changed in place.
 * @param step_size The new step size as written; no value removes the attribute, so OpenMCx's common step size applies.
 * @return True if an annotation was changed.
 */
bool SetOpenMcxStepSize(SsdComponent& component, const std::optional<std::string>& step_size);

/**
 * @brief Updates the end type in the experiment's OpenMCx task annotation ("end_time" or "first_component"), if it
 * has an endType attribute; nothing is added otherwise.
 * @param experiment The experiment; changed in place.
 * @param end_type The new end type.
 * @return True if an annotation was changed.
 */
bool SetOpenMcxEndType(SsdExperiment& experiment, cosim::EndType end_type);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_SSD_DOCUMENT_H_
