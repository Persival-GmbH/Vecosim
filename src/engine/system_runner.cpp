// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/system_runner.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <exception>
#include <map>
#include <set>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>

#include "cosim/cosim_error.h"
#include "cosim/execution_plan.h"
#include "engine/fmu_node.h"
#include "engine/run_directory.h"
#include "engine/trace_player_node.h"
#include "engine/trace_source.h"
#include "engine/trace_writer_node.h"
#include "engine/visualizer_node.h"
#include "fmi/fmu.h"
#include "fmi/fmu_archive.h"
#include "fmi/fmu_checks.h"
#include "fmi/known_fmus.h"
#include "fmi/load_error.h"
#include "fmi/model_description.h"
#include "fmi/osmp_ports.h"
#include "osi/osi_message_type.h"
#include "osi/trace_file_name.h"
#include "osi/trace_writer.h"
#include "report/report.h"
#include "ssp/ssd_document.h"

namespace vecosim::engine {

namespace {

constexpr const char* kTraceWriterName = "name";

std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

const cosim::ParameterValue* FindParameter(const cosim::NodeModel& node, const std::string_view name) {
    const auto found = std::find_if(node.parameters.begin(), node.parameters.end(), [name](const cosim::ParameterValue& parameter) { return parameter.name == name; });
    return found == node.parameters.end() ? nullptr : &*found;
}

// The index of a visualizer input "OSMPIn[n]": n - 1; no value for other names.
std::optional<std::size_t> VisualizerInputIndex(const std::string_view name) {
    constexpr std::string_view kPrefix = "OSMPIn[";
    if (name.size() <= kPrefix.size() + 1 || name.substr(0, kPrefix.size()) != kPrefix || name.back() != ']') {
        return std::nullopt;
    }
    const std::string_view digits = name.substr(kPrefix.size(), name.size() - kPrefix.size() - 1);
    std::size_t number = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), number);
    if (error != std::errc() || end != digits.data() + digits.size() || number == 0) {
        return std::nullopt;
    }
    return number - 1;
}

std::string VisualizerInputName(const std::size_t input) { return "OSMPIn[" + std::to_string(input + 1) + "]"; }

// What the 3D view can show.
bool IsVisualizable(const std::optional<osi::OsiMessageType> type) {
    return type == osi::OsiMessageType::kGroundTruth || type == osi::OsiMessageType::kSensorView || type == osi::OsiMessageType::kSensorData;
}

std::optional<std::string> StringParameter(const cosim::NodeModel& node, const std::string_view name) {
    const cosim::ParameterValue* parameter = FindParameter(node, name);
    if (parameter == nullptr || !std::holds_alternative<std::string>(parameter->value)) {
        return std::nullopt;
    }
    return std::get<std::string>(parameter->value);
}

// The value a String parameter of the FMU has in the run (fmi::StringParameterValue): the node's value, else the
// FMU's start value; no value if the FMU has no such String parameter.
std::optional<std::string> StringParameterInRun(const cosim::NodeModel& node, const fmi::ModelDescription& description, const std::string_view name) {
    const auto variable = std::find_if(description.variables.begin(), description.variables.end(), [name](const fmi::Variable& candidate) {
        return candidate.name == name && candidate.causality == fmi::Causality::kParameter && candidate.type == fmi::VariableType::kString;
    });
    if (variable == description.variables.end()) {
        return std::nullopt;
    }
    if (std::optional<std::string> value = StringParameter(node, name)) {
        return value;
    }
    return variable->start.value_or("");
}

}  // namespace

std::string SanitizeFolderName(const std::string& name) {
    std::string sanitized;
    for (const char character : name) {
        const auto byte = static_cast<unsigned char>(character);
        sanitized += byte < 0x80U && (std::isalnum(byte) != 0 || character == '-' || character == '_') ? character : '_';
    }
    return sanitized.empty() ? "node" : sanitized;
}

/// The state of Load(): the nodes built so far, keyed by their element index, and the number of Errors.
class SystemRunner::Loader {
   public:
    explicit Loader(SystemRunner& runner) : runner_(&runner), system_(&runner.system_), slots_(runner.system_.nodes.size()) {}

    void Load() {
        for (std::size_t index = 0; index < system_->nodes.size(); ++index) {
            const cosim::NodeModel& model = system_->nodes[index];
            if (model.kind == cosim::NodeKind::kFmu) {
                LoadFmu(index, model);
            } else if (model.kind == cosim::NodeKind::kTracePlayer) {
                LoadTracePlayer(index, model);
            } else if (model.kind == cosim::NodeKind::kVisualizer) {
                if (runner_->options_.headless || !runner_->options_.visualizer_sink) {
                    slots_[index].skipped = true;
                    Submit({report::Severity::kInfo, model.name,
                            runner_->options_.headless ? "The visualizer is skipped in a headless run." : "The visualizer is skipped: this run has no link to the 3D view.", ""});
                } else {
                    visualizer_ = index;
                }
            }
        }
        CheckInstantiatedOnlyOnce();
        ResolveConnections();
        CreateTraceWriters();
        CreateVisualizer();
        ReportUnconnectedInputs();
        ReportUnconnectedPlayers();
        if (errors_ > 0) {
            ThrowSummary();
        }
        BuildSimulation();
    }

   private:
    struct Slot {
        std::unique_ptr<cosim::Node> node;
        std::vector<fmi::OsmpPort> ports;  // FMU: input and output ports in the node's order
        std::string guid;
        bool once_per_process = false;
        bool skipped = false;                      // visualizer, or trace writer without producer
        bool failed = false;                       // an FMU that could not be loaded
        std::optional<cosim::PortIndex> producer;  // trace writer: its producer, by element index and output index
        std::vector<bool> connected_inputs;
    };

    void Submit(const report::Report& report) {
        if (report.severity == report::Severity::kError) {
            ++errors_;
        }
        runner_->reporter_->Submit(report);
    }

    void Error(const std::string& source, std::string message, std::string hint) { Submit({report::Severity::kError, source, std::move(message), std::move(hint)}); }

    void LoadFmu(const std::size_t index, const cosim::NodeModel& model) {
        Slot& slot = slots_[index];
        slot.failed = true;
        try {
            const std::filesystem::path folder = runner_->run_directory_ / (std::to_string(index) + "_" + SanitizeFolderName(model.name));
            fmi::FmuArchive archive = fmi::FmuArchive::Extract(model.source, folder);
            fmi::ModelDescription description = fmi::ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());
            std::vector<fmi::OsmpPort> ports = fmi::FindOsmpPorts(description, *runner_->reporter_, archive.Source());
            const std::size_t errors_before = errors_;
            for (const report::Report& report : fmi::CheckOsmpFmu(description, ports, archive.Source())) {
                Submit(report);
            }
            for (const report::Report& report : CheckParameters(description, model.parameters, model.name)) {
                Submit(report);
            }
            const auto value_of = [&model, &description](const std::string_view name) { return StringParameterInRun(model, description, name); };
            for (const fmi::KnownFmuProblem& problem : fmi::CheckKnownFmuParameters(description.model_name, value_of)) {
                Submit({problem.severity, model.name, problem.message, problem.hint});
            }
            const std::optional<cosim::Rational> period = PeriodOf(model, description);
            if (errors_ > errors_before || !period) {
                return;
            }
            slot.guid = description.guid;
            slot.once_per_process = description.co_simulation && description.co_simulation->can_be_instantiated_only_once_per_process;
            std::vector<fmi::OsmpPort> node_ports;
            for (const fmi::OsmpPort& port : ports) {
                if (port.kind == fmi::OsmpPortKind::kInput || port.kind == fmi::OsmpPortKind::kOutput) {
                    node_ports.push_back(port);
                }
            }
            std::unique_ptr<fmi::Fmu> fmu = fmi::LoadFmu(std::move(archive), std::move(description), model.name, *runner_->reporter_);
            slot.node = std::make_unique<FmuNode>(
                FmuNodeParts {model.name, std::move(fmu), std::move(ports), model.parameters, *period, runner_->options_.fmu_debug_logging, model.exclude_from_parallel},
                *runner_->reporter_);
            slot.ports = std::move(node_ports);
            slot.failed = false;
        } catch (const fmi::LoadError& error) {
            Submit(error.Report());
        } catch (const std::exception& error) {
            Error(model.name, std::string("The FMU cannot be loaded: ") + error.what(), "Check the FMU file " + model.source.u8string() + ".");
        }
    }

    // A trace player is opened while loading, so that a missing or unreadable trace is reported before the run.
    void LoadTracePlayer(const std::size_t index, const cosim::NodeModel& model) {
        Slot& slot = slots_[index];
        slot.failed = true;
        const std::optional<std::string> trace_file = StringParameter(model, ssp::kTracePlayerTraceFile);
        if (!trace_file || trace_file->empty()) {
            Error(model.name, "The trace player has no trace file.", "Set its parameter trace_file to an OSI trace file (.osi or .mcap).");
            return;
        }
        const std::filesystem::path path = std::filesystem::u8path(*trace_file);
        try {
            std::unique_ptr<TraceSource> source = OpenTraceSource(path, StringParameter(model, ssp::kTracePlayerChannel).value_or(""));
            fmi::OsmpPort output;
            output.name = std::string(ssp::kTracePlayerOutput);
            output.kind = fmi::OsmpPortKind::kOutput;
            output.message_type = std::string(osi::ToString(source->MessageType()));
            output.osi_version = source->OsiVersion();
            slot.node = std::make_unique<TracePlayerNode>(model.name, std::move(source), model.step_size, *runner_->reporter_);
            slot.ports = {std::move(output)};
            slot.failed = false;
        } catch (const std::exception& error) {
            Error(model.name, std::string("The trace file cannot be played: ") + error.what(), "Check the trace player's parameters trace_file and channel.");
        }
    }

    std::optional<cosim::Rational> PeriodOf(const cosim::NodeModel& model, const fmi::ModelDescription& description) {
        std::optional<cosim::Rational> fmu_default;
        if (const auto& text = description.default_experiment.step_size) {
            try {
                fmu_default = cosim::Rational::Parse(*text);
            } catch (const std::exception&) {
                fmu_default.reset();
            }
            if (!fmu_default) {
                Submit({report::Severity::kWarning, model.name, "The FMU's default step size " + Quoted(*text) + " cannot be used.",
                        "Set the node's step size in the system; until then " + cosim::FormatSeconds(cosim::DefaultStepSize()) + " is used."});
            }
        }
        try {
            return cosim::ResolvePeriod(model.step_size, fmu_default);
        } catch (const std::exception& error) {
            Error(model.name, std::string("The step size cannot be determined: ") + error.what(), "Set a positive step size for the node.");
            return std::nullopt;
        }
    }

    // An FMU that can be instantiated only once per process must not be used twice; FMUs are identified by GUID.
    void CheckInstantiatedOnlyOnce() {
        std::map<std::string, std::vector<std::string>> users;
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            if (slots_[index].node && slots_[index].once_per_process) {
                users[slots_[index].guid].push_back(system_->nodes[index].name);
            }
        }
        for (const auto& [guid, names] : users) {
            if (names.size() < 2) {
                continue;
            }
            std::string list;
            for (const std::string& name : names) {
                list += (list.empty() ? "" : ", ") + name;
            }
            Error(names.front(), "The nodes " + list + " are instances of the same FMU, which can be instantiated only once per process.",
                  "Keep one instance of this FMU in the system.");
        }
    }

    [[nodiscard]] std::optional<std::size_t> NodeIndex(const std::string& name) const {
        for (std::size_t index = 0; index < system_->nodes.size(); ++index) {
            if (system_->nodes[index].name == name) {
                return index;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] static std::optional<std::size_t> FindPort(const Slot& slot, const std::string& name, const fmi::OsmpPortKind kind) {
        std::size_t position = 0;
        for (const fmi::OsmpPort& port : slot.ports) {
            if (port.kind != kind) {
                continue;
            }
            if (port.name == name) {
                return position;
            }
            ++position;
        }
        return std::nullopt;
    }

    // The output with the given index among the outputs of an FMU slot; the index comes from FindPort().
    [[nodiscard]] static const fmi::OsmpPort& OutputPort(const Slot& slot, const std::size_t output) {
        std::size_t position = 0;
        for (const fmi::OsmpPort& port : slot.ports) {
            if (port.kind == fmi::OsmpPortKind::kOutput && position++ == output) {
                return port;
            }
        }
        throw std::logic_error("An output index refers to no output.");
    }

    void ResolveConnections() {
        for (Slot& slot : slots_) {
            const std::size_t inputs = slot.node ? slot.node->Inputs().size() : 0;
            slot.connected_inputs.assign(inputs, false);
        }
        for (const cosim::ModelConnection& connection : system_->connections) {
            ResolveConnection(connection);
        }
    }

    void ResolveConnection(const cosim::ModelConnection& connection) {
        const std::string description = connection.from.node + "." + connection.from.port + " -> " + connection.to.node + "." + connection.to.port;
        const std::optional<std::size_t> from = NodeIndex(connection.from.node);
        const std::optional<std::size_t> to = NodeIndex(connection.to.node);
        if (!from || !to) {
            Error(system_->name, "The connection " + description + " refers to an unknown node.", "Connect existing nodes only.");
            return;
        }
        const Slot& producer = slots_[*from];
        Slot& consumer = slots_[*to];
        if (producer.skipped || consumer.skipped || producer.failed || consumer.failed) {
            return;  // skipped visualizer, or an FMU whose problems have been reported
        }
        const cosim::NodeKind producer_kind = system_->nodes[*from].kind;
        const bool has_outputs = producer_kind == cosim::NodeKind::kFmu || producer_kind == cosim::NodeKind::kTracePlayer;
        const std::optional<std::size_t> output = has_outputs ? FindPort(producer, connection.from.port, fmi::OsmpPortKind::kOutput) : std::nullopt;
        if (!output && producer_kind == cosim::NodeKind::kTracePlayer) {
            Error(connection.from.node,
                  "The connection " + description + " starts at " + Quoted(connection.from.port) + ", but a trace player only has the output " +
                      Quoted(std::string(ssp::kTracePlayerOutput)) + ".",
                  "Connect the trace player's output OSMPOut.");
            return;
        }
        if (!output) {
            Error(connection.from.node,
                  "The connection " + description + " starts at " + Quoted(connection.from.port) + ", which is not an OSMP output of " + connection.from.node + ".",
                  "Connect an OSMP output of the FMU (e.g. OSMPSensorDataOut).");
            return;
        }
        const cosim::PortIndex source {*from, *output};
        connections_.push_back({source, *to, connection.to.port, description});
        if (system_->nodes[*to].kind == cosim::NodeKind::kVisualizer) {
            AddVisualizedStream(connection, source, description);
            return;
        }
        if (system_->nodes[*to].kind == cosim::NodeKind::kTraceWriter) {
            if (connection.to.port != ssp::kTraceWriterInput) {
                Error(connection.to.node,
                      "The connection " + description + " ends at " + Quoted(connection.to.port) + ", but a trace writer only has the input " +
                          Quoted(std::string(ssp::kTraceWriterInput)) + ".",
                      "Connect the stream to the input OSMPIn; use one trace writer per stream.");
            } else if (consumer.producer) {
                Error(connection.to.node, "The trace writer " + connection.to.node + " has more than one producer (" + description + ").",
                      "Use one trace writer per recorded stream.");
            } else {
                consumer.producer = source;
            }
            return;
        }
        if (system_->nodes[*to].kind == cosim::NodeKind::kTracePlayer) {
            Error(connection.to.node, "The connection " + description + " ends at the trace player " + connection.to.node + ", which has no inputs.",
                  "Remove the connection; a trace player only sends messages.");
            return;
        }
        const std::optional<std::size_t> input = FindPort(consumer, connection.to.port, fmi::OsmpPortKind::kInput);
        if (!input) {
            Error(connection.to.node, "The connection " + description + " ends at " + Quoted(connection.to.port) + ", which is not an OSMP input of " + connection.to.node + ".",
                  "Connect an OSMP input of the FMU (e.g. OSMPSensorViewIn).");
            return;
        }
        consumer.connected_inputs.at(*input) = true;
    }

    void CreateTraceWriters() {
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            const cosim::NodeModel& model = system_->nodes[index];
            if (model.kind != cosim::NodeKind::kTraceWriter) {
                continue;
            }
            Slot& slot = slots_[index];
            if (!slot.producer) {
                slot.skipped = true;
                Submit({report::Severity::kWarning, model.name, "The trace writer has no input connection and records nothing.", "Connect an OSMP output to its input OSMPIn."});
                continue;
            }
            CreateTraceWriter(model, *slot.producer, slot);
        }
    }

    void CreateTraceWriter(const cosim::NodeModel& model, const cosim::PortIndex& producer_output, Slot& slot) {
        const fmi::OsmpPort& port = OutputPort(slots_[producer_output.node], producer_output.port);
        const std::string& producer_name = system_->nodes[producer_output.node].name;
        const std::optional<osi::OsiMessageType> type = osi::MessageTypeFromName(port.message_type);
        if (!type) {
            Error(model.name, "The trace writer cannot record " + producer_name + "." + port.name + ": its OSI message type " + Quoted(port.message_type) + " is unknown.",
                  "Record an output that declares a known OSI message type (e.g. SensorView or SensorData).");
            return;
        }
        std::filesystem::path folder;
        if (runner_->options_.output_directory) {
            folder = *runner_->options_.output_directory;
        } else if (const auto configured = StringParameter(model, ssp::kTraceWriterOutputFolder)) {
            folder = std::filesystem::u8path(*configured);
        } else {
            Error(model.name, "The trace writer has no output folder.", "Set its parameter output_folder, or give an output folder for all trace writers.");
            return;
        }
        const std::string format_name = StringParameter(model, ssp::kTraceWriterFormat).value_or("");
        const std::optional<osi::TraceFileFormat> format = format_name.empty() ? osi::TraceFileFormat::kBinary : osi::TraceFileFormatFromName(format_name);
        if (!format) {
            Error(model.name, "The trace writer has the unknown format " + Quoted(format_name) + ".", R"(Set its parameter format to "osi" or "mcap".)");
            return;
        }
        TraceWriterSettings settings;
        settings.folder = std::filesystem::absolute(folder);
        settings.file_name = osi::TraceFileNameParts {
            timestamp_, *type, port.osi_version, osi::ProtobufVersion(), std::nullopt, StringParameter(model, kTraceWriterName).value_or(model.name + "_" + producer_name),
            *format};
        settings.topic = producer_name + "." + port.name;
        // Two writers with the same file name apart from the timestamp would replace each other's file.
        if (!trace_outputs_.emplace(*type, *format, osi::SanitizeTraceNamePart(settings.file_name.custom)).second) {
            Error(model.name, "Another trace writer records " + std::string(osi::ToString(*type)) + " messages under the name " + Quoted(settings.file_name.custom) + ".",
                  "Give every trace writer of the same message type its own name.");
            return;
        }
        auto node = std::make_unique<TraceWriterNode>(model.name, std::move(settings), *runner_->reporter_);
        writers_.push_back(node.get());
        slot.node = std::move(node);
    }

    // An output connected to the visualizer becomes a stream of the 3D view.
    void AddVisualizedStream(const cosim::ModelConnection& connection, const cosim::PortIndex& source, const std::string& description) {
        const std::optional<std::size_t> input = VisualizerInputIndex(connection.to.port);
        if (!input) {
            Error(connection.to.node,
                  "The connection " + description + " ends at " + Quoted(connection.to.port) + R"(, but a visualizer only has inputs "OSMPIn[1]", "OSMPIn[2]" and so on.)",
                  "Connect the stream to the next free input OSMPIn[n].");
            return;
        }
        const fmi::OsmpPort& port = OutputPort(slots_[source.node], source.port);
        if (!IsVisualizable(osi::MessageTypeFromName(port.message_type))) {
            const std::string type = port.message_type.empty() ? "no OSI message type" : port.message_type + " messages";
            Error(connection.to.node, "The visualizer cannot show " + connection.from.node + "." + connection.from.port + ", which sends " + type + ".",
                  "The visualizer shows GroundTruth, SensorView and SensorData; connect this output to a trace writer instead.");
            return;
        }
        streams_.push_back(VisualizedStream {*input, connection.from.node, port.name, port.message_type, port.osi_version});
    }

    void CreateVisualizer() {
        if (!visualizer_) {
            return;
        }
        const cosim::NodeModel& model = system_->nodes[*visualizer_];
        if (streams_.empty()) {
            slots_[*visualizer_].skipped = true;
            Submit({report::Severity::kWarning, model.name, "The visualizer has no connected inputs and shows nothing.",
                    "Connect the outputs to show (GroundTruth, SensorView or SensorData) to the visualizer's inputs OSMPIn[n]."});
            return;
        }
        std::sort(streams_.begin(), streams_.end(), [](const VisualizedStream& lhs, const VisualizedStream& rhs) { return lhs.input < rhs.input; });
        std::vector<cosim::PortDescriptor> inputs(streams_.back().input + 1);
        for (std::size_t input = 0; input < inputs.size(); ++input) {
            inputs[input].name = VisualizerInputName(input);
        }
        for (const VisualizedStream& stream : streams_) {
            inputs[stream.input].message_type = stream.message_type;
        }
        ResolveGroundTruthInput(model);
        SystemRunner* runner = runner_;
        std::unique_ptr<VisualizerSink> sink;
        try {
            sink = runner->options_.visualizer_sink();
        } catch (const std::exception& error) {
            Error(model.name, std::string("The link to the 3D view cannot be opened: ") + error.what(), "Start the simulation again in the GUI.");
            return;
        }
        VisualizerNodeParts parts {model.name,
                                   inputs,
                                   std::move(sink),
                                   runner->options_.visualizer_limits,
                                   [runner] { return runner->control_ != nullptr && runner->control_->StopRequested(); },
                                   [runner] { return runner->control_ != nullptr ? runner->control_->Status().ticks : std::uint64_t {0}; }};
        slots_[*visualizer_].node = std::make_unique<VisualizerNode>(std::move(parts), *runner->reporter_);
        runner->visualizer_inputs_ = inputs.size();
        runner->streams_ = streams_;
    }

    // The ground-truth source from the SSD, else the first SensorView input, else the first input.
    void ResolveGroundTruthInput(const cosim::NodeModel& model) {
        const auto connected = [this](const std::size_t input) {
            return std::any_of(streams_.begin(), streams_.end(), [input](const VisualizedStream& stream) { return stream.input == input; });
        };
        if (model.ground_truth_input) {
            const std::optional<std::size_t> input = VisualizerInputIndex(*model.ground_truth_input);
            if (input && connected(*input)) {
                runner_->ground_truth_input_ = input;
                return;
            }
            Submit({report::Severity::kWarning, model.name, "The ground-truth input " + Quoted(*model.ground_truth_input) + " of the visualizer is not connected.",
                    "Connect it, or choose a connected input as the ground-truth source; until then the first SensorView input is used."});
        }
        const auto sensor_view = std::find_if(streams_.begin(), streams_.end(), [](const VisualizedStream& stream) { return stream.message_type == "SensorView"; });
        runner_->ground_truth_input_ = sensor_view != streams_.end() ? sensor_view->input : streams_.front().input;
    }

    void ReportUnconnectedInputs() {
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            const Slot& slot = slots_[index];
            if (!slot.node || system_->nodes[index].kind != cosim::NodeKind::kFmu) {
                continue;
            }
            const std::vector<cosim::PortDescriptor> inputs = slot.node->Inputs();
            for (std::size_t input = 0; input < inputs.size(); ++input) {
                if (slot.connected_inputs.at(input)) {
                    continue;
                }
                // A closed-loop input (TrafficUpdate, TrafficCommandUpdate) is optional.
                if (fmi::IsOptionalInputType(inputs[input].message_type)) {
                    Submit({report::Severity::kInfo, system_->nodes[index].name,
                            "The input " + inputs[input].name + " is not connected; it is optional (" + inputs[input].message_type + ", closed loop).", ""});
                } else {
                    Submit({report::Severity::kWarning, system_->nodes[index].name, "The input " + inputs[input].name + " is not connected; the FMU receives no messages there.",
                            "Connect an output to it, unless the FMU works without this input."});
                }
            }
        }
    }

    void ReportUnconnectedPlayers() {
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            if (!slots_[index].node || system_->nodes[index].kind != cosim::NodeKind::kTracePlayer) {
                continue;
            }
            const bool connected = std::any_of(connections_.begin(), connections_.end(), [index](const ResolvedConnection& connection) { return connection.from.node == index; });
            if (!connected) {
                Submit({report::Severity::kWarning, system_->nodes[index].name, "The trace player is not connected; it plays its trace to nobody.",
                        "Connect its output OSMPOut to an input, a trace writer or the visualizer."});
            }
        }
    }

    [[noreturn]] void ThrowSummary() const {
        const report::Report summary {report::Severity::kError, system_->name,
                                      "The system cannot run: " + std::to_string(errors_) + (errors_ == 1 ? " error was" : " errors were") + " found while loading it.",
                                      "Fix the errors reported above."};
        runner_->reporter_->Submit(summary);
        throw cosim::ConfigurationError(summary);
    }

    void BuildSimulation() {
        std::vector<std::size_t> position(slots_.size(), slots_.size());
        std::vector<std::unique_ptr<cosim::Node>> nodes;
        for (std::size_t index = 0; index < slots_.size(); ++index) {
            if (slots_[index].node) {
                position[index] = nodes.size();
                nodes.push_back(std::move(slots_[index].node));
            }
        }
        std::vector<cosim::Connection> connections;
        for (const ResolvedConnection& connection : connections_) {
            const std::size_t consumer = position[connection.to_node];
            if (consumer == slots_.size()) {
                continue;
            }
            const std::vector<cosim::PortDescriptor> inputs = nodes[consumer]->Inputs();
            const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const cosim::PortDescriptor& port) { return port.name == connection.to_port; });
            if (input == inputs.end()) {
                continue;  // reported while resolving
            }
            connections.push_back(cosim::Connection {cosim::PortIndex {position[connection.from.node], connection.from.port},
                                                     cosim::PortIndex {consumer, static_cast<std::size_t>(input - inputs.begin())}});
        }
        try {
            runner_->simulation_ =
                std::make_unique<cosim::Simulation>(std::move(nodes), std::move(connections), runner_->settings_, *runner_->reporter_, runner_->clock_, system_->name);
        } catch (const cosim::ConfigurationError& error) {
            Submit(error.Report());
            throw;
        }
        // Only now that the simulation owns the writers, so the pointers never outlive them.
        runner_->trace_writers_ = writers_;
        runner_->base_period_ = runner_->simulation_->Plan().base_period;
        if (visualizer_ && position[*visualizer_] != slots_.size()) {
            runner_->visualizer_position_ = position[*visualizer_];
        }
    }

    struct ResolvedConnection {
        cosim::PortIndex from;  // element index, output index
        std::size_t to_node;    // element index
        std::string to_port;
        std::string description;
    };

    SystemRunner* runner_;
    const cosim::SystemModel* system_;
    std::vector<Slot> slots_;
    std::vector<ResolvedConnection> connections_;
    std::vector<const TraceWriterNode*> writers_;
    std::optional<std::size_t> visualizer_;  // element index of a visualizer that is not skipped
    std::vector<VisualizedStream> streams_;
    std::set<std::tuple<osi::OsiMessageType, osi::TraceFileFormat, std::string>> trace_outputs_;  // (type, format, sanitized custom part) of every writer
    std::string timestamp_ = osi::FormatTraceTimestamp(std::chrono::system_clock::now());
    std::size_t errors_ = 0;
};

SystemRunner::SystemRunner(cosim::SystemModel system, EngineOptions options, report::Reporter& reporter)
    : system_(std::move(system)), options_(std::move(options)), reporter_(&reporter) {}

SystemRunner::~SystemRunner() {
    trace_writers_.clear();
    simulation_.reset();
    RemoveRunDirectory();
}

void SystemRunner::Load() {
    if (thread_) {
        throw std::logic_error("A system runner can only load its system once.");
    }
    thread_ = std::this_thread::get_id();
    try {
        settings_ = cosim::ResolveRunSettings(system_, options_.overrides, options_.headless);
        if (options_.headless && !settings_.stop_time) {
            // A run without a GUI has nobody to stop it, so a CI job could hang.
            report::Report report {report::Severity::kError, system_.name, "The system has no end time, so a run without a GUI would never end.",
                                   "Set the stop time of the system's DefaultExperiment, or give an end time (vecosim-cli --end-time)."};
            reporter_->Submit(report);
            throw cosim::ConfigurationError(std::move(report));
        }
        const std::filesystem::path parent = options_.temporary_directory.empty() ? std::filesystem::temp_directory_path() : options_.temporary_directory;
        try {
            run_directory_ = CreateRunDirectory(parent);
        } catch (const cosim::ConfigurationError& error) {
            reporter_->Submit(error.Report());
            throw;
        }
        Loader(*this).Load();
        loaded_ = true;
    } catch (const cosim::ConfigurationError&) {
        RemoveRunDirectory();
        throw;
    } catch (const std::exception& error) {
        RemoveRunDirectory();
        report::Report report {report::Severity::kError, system_.name, std::string("The system cannot be loaded: ") + error.what(), "Check the system and its FMUs."};
        reporter_->Submit(report);
        throw cosim::ConfigurationError(std::move(report));
    }
}

cosim::RunResult SystemRunner::Run(const std::atomic<bool>& stop_requested) {
    cosim::RunControl control(settings_.pacing, stop_requested);
    return Run(control);
}

cosim::RunResult SystemRunner::Run(cosim::RunControl& control) {
    if (!loaded_ || has_run_) {
        throw std::logic_error("A system runner runs once, after a successful Load().");
    }
    if (thread_ != std::this_thread::get_id()) {
        throw std::logic_error("A system must be run on the thread that loaded it.");
    }
    has_run_ = true;
    control_ = &control;
    try {
        const cosim::RunResult result = simulation_->Run(control);
        ReleaseSimulation();
        control_ = nullptr;
        return result;
    } catch (...) {
        // Frees the FMUs on this thread also when the run fails unexpectedly.
        ReleaseSimulation();
        control_ = nullptr;
        throw;
    }
}

std::optional<cosim::PortIndex> SystemRunner::VisualizerInputPort(const std::size_t input) const {
    if (!visualizer_position_ || input >= visualizer_inputs_) {
        return std::nullopt;
    }
    return cosim::PortIndex {*visualizer_position_, input};
}

void SystemRunner::ReleaseSimulation() noexcept {
    // Every node has been shut down by Simulation::Run(): the FMUs are freed, the trace files closed. The trace
    // paths are kept; the nodes and with them the unpacked FMUs go now.
    try {
        trace_paths_ = TracePaths();
    } catch (...) {
        // Out of memory: the paths are lost, the files are not.
        trace_paths_.clear();
    }
    trace_writers_.clear();
    simulation_.reset();
    RemoveRunDirectory();
}

std::vector<std::filesystem::path> SystemRunner::TracePaths() const {
    if (has_run_ && !simulation_) {
        return trace_paths_;
    }
    std::vector<std::filesystem::path> paths;
    paths.reserve(trace_writers_.size());
    for (const TraceWriterNode* writer : trace_writers_) {
        paths.push_back(writer->TracePath());
    }
    return paths;
}

void SystemRunner::RemoveRunDirectory() noexcept {
    if (run_directory_.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::remove_all(run_directory_, error);
    if (error) {
        try {
            reporter_->Submit(report::Report {report::Severity::kWarning, run_directory_.u8string(),
                                              "The temporary folder of the run cannot be removed: " + report::ErrorText(error) + ".",
                                              "Remove it yourself once Vecosim has exited."});
        } catch (...) {
            // Reporting is best effort here; the folder stays.
            static_cast<void>(0);
        }
    }
    run_directory_.clear();
}

}  // namespace vecosim::engine
