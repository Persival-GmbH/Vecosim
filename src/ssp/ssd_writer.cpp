// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_writer.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

#include "cosim/cosim_error.h"
#include "report/report.h"
#include "ssp/ssd_paths.h"

namespace vecosim::ssp {

namespace {

constexpr std::array<std::string_view, 3> kConnectorSuffixes {".base.lo", ".base.hi", ".size"};

constexpr char kFirstPrintable = 0x20;

/// A text contains a control character that XML 1.0 cannot represent.
class UnrepresentableText : public std::invalid_argument {
   public:
    using std::invalid_argument::invalid_argument;
};

/// Attribute value with XML escaping: also tabs and line breaks, which would otherwise be normalized to spaces.
/// @throws UnrepresentableText for other control characters, which XML 1.0 does not allow at all.
std::string Escape(const std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char character : text) {
        switch (character) {
            case '&':
                escaped += "&amp;";
                break;
            case '<':
                escaped += "&lt;";
                break;
            case '>':
                escaped += "&gt;";
                break;
            case '"':
                escaped += "&quot;";
                break;
            case '\t':
                escaped += "&#9;";
                break;
            case '\n':
                escaped += "&#10;";
                break;
            case '\r':
                escaped += "&#13;";
                break;
            default:
                if (character >= 0 && character < kFirstPrintable) {
                    throw UnrepresentableText(std::string(text));
                }
                escaped.push_back(character);
        }
    }
    return escaped;
}

/// Builds the file line by line.
class SsdWriter {
   public:
    SsdWriter(const std::string_view ssd_directory, std::string source) : ssd_directory_(ssd_directory), source_(std::move(source)) {}

    std::string Format(const SsdDocument& document) {
        absolute_outside_paths_ = document.absolute_outside_paths;
        out_ = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
        out_ += R"(<ssd:SystemStructureDescription version="1.0" name=")" + Escape(document.name) + "\"" + Attributes(document.root_foreign.attributes) + "\n";
        out_ += "    xmlns:ssd=\"" + std::string(kSsdNamespace) + "\"\n";
        out_ += "    xmlns:ssc=\"" + std::string(kSscNamespace) + "\"\n";
        out_ += "    xmlns:ssv=\"" + std::string(kSsvNamespace) + "\"\n";
        out_ += "    xmlns:vc=\"" + std::string(kVecosimNamespace) + "\">\n";
        const ForeignContent& system = document.system_foreign;
        Line(1, "<ssd:System name=\"" + Escape(document.name) + "\"" + Attributes(system.attributes) + ">");
        WriteNamed(2, system.elements, {"Connectors", "ElementGeometry", "ParameterBindings"});
        if (!document.components.empty()) {
            Line(2, "<ssd:Elements>");
            for (const SsdComponent& component : document.components) {
                WriteComponent(component);
            }
            Line(2, "</ssd:Elements>");
        }
        WriteConnections(document);
        WriteNamed(2, system.elements, {"SignalDictionaries", "SystemGeometry", "GraphicalElements"});
        WriteAnnotations(2, {}, system.annotations);
        WriteOthers(2, system.elements, kSystemElements);
        Line(1, "</ssd:System>");
        const ForeignContent& root = document.root_foreign;
        WriteNamed(1, root.elements, {"Enumerations", "Units"});
        WriteExperiment(document.experiment);
        WriteAnnotations(1, {}, root.annotations);
        WriteOthers(1, root.elements, kRootElements);
        out_ += "</ssd:SystemStructureDescription>\n";
        return std::move(out_);
    }

   private:
    static constexpr std::array<std::string_view, 6> kSystemElements {"Connectors",         "ElementGeometry", "ParameterBindings",
                                                                      "SignalDictionaries", "SystemGeometry",  "GraphicalElements"};
    static constexpr std::array<std::string_view, 0> kNoNames {};
    static constexpr std::array<std::string_view, 2> kRootElements {"Enumerations", "Units"};

    // Kept attributes, each with a leading space.
    static std::string Attributes(const std::vector<ForeignAttribute>& attributes) {
        std::string text;
        for (const ForeignAttribute& attribute : attributes) {
            text += " " + attribute.name + "=\"" + Escape(attribute.value) + "\"";
        }
        return text;
    }

    // Kept elements, concatenated.
    static std::string Elements(const std::vector<ForeignElement>& elements) {
        std::string text;
        for (const ForeignElement& element : elements) {
            text += element.xml;
        }
        return text;
    }

    // The kept elements with one of the names, in file order: their place in the SSP schema.
    void WriteNamed(const int depth, const std::vector<ForeignElement>& elements, const std::vector<std::string_view>& names) {
        for (const ForeignElement& element : elements) {
            if (std::find(names.begin(), names.end(), element.name) != names.end()) {
                Line(depth, element.xml);
            }
        }
    }

    // The kept elements with none of the names, at the end of their parent.
    template <typename Names>
    void WriteOthers(const int depth, const std::vector<ForeignElement>& elements, const Names& names) {
        for (const ForeignElement& element : elements) {
            if (std::find(names.begin(), names.end(), element.name) == names.end()) {
                Line(depth, element.xml);
            }
        }
    }

    // `ssd:Annotations` with Vecosim's annotation, if any, and the kept ones.
    void WriteAnnotations(const int depth, const std::string& vecosim, const std::vector<ForeignElement>& kept) {
        if (vecosim.empty() && kept.empty()) {
            return;
        }
        Line(depth, "<ssd:Annotations>");
        if (!vecosim.empty()) {
            Line(depth + 1, "<ssc:Annotation type=\"" + std::string(kVecosimAnnotationType) + "\">" + vecosim + "</ssc:Annotation>");
        }
        for (const ForeignElement& annotation : kept) {
            Line(depth + 1, annotation.xml);
        }
        Line(depth, "</ssd:Annotations>");
    }

    void Line(const int depth, const std::string_view text) {
        out_.append(static_cast<std::size_t>(depth) * 2, ' ');
        out_ += text;
        out_.push_back('\n');
    }

    // A path as written: relative to the SSD folder, or absolute outside it when the document keeps that style.
    std::string Relative(const std::string& path, const std::string& what) {
        if (absolute_outside_paths_ && IsAbsolutePath(path) && !IsInsideFolder(path, ssd_directory_)) {
            return path;
        }
        const std::optional<std::string> relative = RelativePath(path, ssd_directory_);
        if (!relative) {
            cosim::ThrowConfigurationError(source_, what + " " + path + " cannot be saved relative to the system file, which is on another drive or share.",
                                           "Move the file to the drive of the system file, or save the system on the drive of the file.");
        }
        return *relative;
    }

    void WriteComponent(const SsdComponent& component) {
        std::string start = "<ssd:Component name=\"" + Escape(component.name) + "\"";
        if (component.kind == cosim::NodeKind::kFmu) {
            start += " source=\"" + Escape(Relative(component.source, "The FMU file of \"" + component.name + "\"")) + R"(" implementation="CoSimulation")";
        } else {
            start += " type=\"" + std::string(ComponentType(component.kind)) + "\" source=\"" + std::string(BuiltInSource(component.kind)) + "\"";
        }
        Line(3, start + Attributes(component.foreign.attributes) + ">");
        if (!component.ports.empty() || !component.other_connectors.empty()) {
            Line(4, "<ssd:Connectors>");
            for (const SsdPort& port : component.ports) {
                const char* kind = port.direction == PortDirection::kInput ? "input" : "output";
                for (std::size_t part = 0; part < kConnectorSuffixes.size(); ++part) {
                    const ForeignContent& foreign = port.connectors.at(part);
                    Line(5, "<ssd:Connector name=\"" + Escape(port.name + std::string(kConnectorSuffixes.at(part))) + "\" kind=\"" + kind + "\"" + Attributes(foreign.attributes) +
                                "><ssc:Integer/>" + Elements(foreign.elements) + "</ssd:Connector>");
                }
            }
            for (const ForeignElement& connector : component.other_connectors) {
                Line(5, connector.xml);
            }
            Line(4, "</ssd:Connectors>");
        }
        if (component.geometry) {
            const SsdGeometry& geometry = *component.geometry;
            Line(4, "<ssd:ElementGeometry x1=\"" + Escape(geometry.x1) + "\" y1=\"" + Escape(geometry.y1) + "\" x2=\"" + Escape(geometry.x2) + "\" y2=\"" + Escape(geometry.y2) +
                        "\"" + Attributes(geometry.attributes) + "/>");
        }
        WriteParameters(component);
        WriteAnnotations(4, ComponentSettings(component), component.foreign.annotations);
        WriteOthers(4, component.foreign.elements, kNoNames);
        Line(3, "</ssd:Component>");
    }

    void WriteParameters(const SsdComponent& component) {
        const ForeignContent& binding = component.parameter_binding;
        const ForeignContent& set = component.parameter_set;
        if (component.parameters.empty() && binding.Empty() && set.Empty()) {
            return;
        }
        Line(4, "<ssd:ParameterBindings>");
        Line(5, "<ssd:ParameterBinding" + Attributes(binding.attributes) + ">");
        if (!component.parameters.empty() || !set.Empty()) {
            Line(6, "<ssd:ParameterValues>");
            std::string set_name(kDefaultParameterSetName);
            std::vector<ForeignAttribute> set_attributes;
            for (const ForeignAttribute& attribute : set.attributes) {
                if (attribute.name == "name") {
                    set_name = attribute.value;
                } else {
                    set_attributes.push_back(attribute);
                }
            }
            Line(7, R"(<ssv:ParameterSet version="1.0" name=")" + Escape(set_name) + "\"" + Attributes(set_attributes) + ">");
            WriteParameterList(component);
            WriteOthers(8, set.elements, kNoNames);
            Line(7, "</ssv:ParameterSet>");
            Line(6, "</ssd:ParameterValues>");
        }
        WriteOthers(5, binding.elements, kNoNames);
        WriteAnnotations(5, {}, binding.annotations);
        Line(5, "</ssd:ParameterBinding>");
        Line(4, "</ssd:ParameterBindings>");
    }

    void WriteParameterList(const SsdComponent& component) {
        if (component.parameters.empty()) {
            Line(8, "<ssv:Parameters/>");
            return;
        }
        Line(8, "<ssv:Parameters>");
        for (const SsdParameter& parameter : component.parameters) {
            std::string value = parameter.value;
            if (parameter.is_path && parameter.type == ParameterType::kString && !value.empty()) {
                value = Relative(value, "The parameter \"" + parameter.name + "\" of \"" + component.name + "\"");
            }
            Line(9, "<ssv:Parameter name=\"" + Escape(parameter.name) + "\"" + Attributes(parameter.foreign.attributes) + "><ssv:" + TypeElement(parameter.type) + " value=\"" +
                        Escape(value) + "\"" + Attributes(parameter.value_attributes) + "/>" + Elements(parameter.foreign.elements) + "</ssv:Parameter>");
        }
        Line(8, "</ssv:Parameters>");
    }

    static const char* TypeElement(const ParameterType type) {
        switch (type) {
            case ParameterType::kReal:
                return "Real";
            case ParameterType::kInteger:
                return "Integer";
            case ParameterType::kBoolean:
                return "Boolean";
            case ParameterType::kString:
                break;
        }
        return "String";
    }

    // One vc:Component element, because ssc:Annotation holds a single element (SSP 1.0 schema); empty if there are no
    // settings.
    static std::string ComponentSettings(const SsdComponent& component) {
        std::string paths;
        for (const SsdParameter& parameter : component.parameters) {
            if (parameter.is_path) {
                paths += "<vc:Path parameter=\"" + Escape(parameter.name) + "\"/>";
            }
        }
        if (!component.step_size && !component.ground_truth_input && !component.exclude_from_parallel && paths.empty()) {
            return {};
        }
        std::string settings = "<vc:Component";
        if (component.step_size) {
            settings += " stepSize=\"" + Escape(*component.step_size) + "\"";
        }
        if (component.ground_truth_input) {
            settings += " groundTruthInput=\"" + Escape(*component.ground_truth_input) + "\"";
        }
        if (component.exclude_from_parallel) {
            settings += " excludeFromParallelExecution=\"true\"";
        }
        settings += paths.empty() ? "/>" : "><vc:Paths>" + paths + "</vc:Paths></vc:Component>";
        return settings;
    }

    void WriteConnection(const std::string& start_element, const std::string& start_connector, const std::string& end_element, const std::string& end_connector,
                         const ForeignContent& foreign) {
        const std::string line = "<ssd:Connection startElement=\"" + Escape(start_element) + "\" startConnector=\"" + Escape(start_connector) + "\" endElement=\"" +
                                 Escape(end_element) + "\" endConnector=\"" + Escape(end_connector) + "\"" + Attributes(foreign.attributes);
        std::string children = Elements(foreign.elements);
        if (!foreign.annotations.empty()) {
            children += "<ssd:Annotations>" + Elements(foreign.annotations) + "</ssd:Annotations>";
        }
        Line(3, children.empty() ? line + "/>" : line + ">" + children + "</ssd:Connection>");
    }

    void WriteConnections(const SsdDocument& document) {
        if (document.connections.empty() && document.ignored_connections.empty()) {
            return;
        }
        Line(2, "<ssd:Connections>");
        for (const SsdConnection& connection : document.connections) {
            for (std::size_t part = 0; part < kConnectorSuffixes.size(); ++part) {
                const std::string suffix(kConnectorSuffixes.at(part));
                WriteConnection(connection.from.node, connection.from.port + suffix, connection.to.node, connection.to.port + suffix, connection.parts.at(part));
            }
        }
        for (const SsdIgnoredConnection& connection : document.ignored_connections) {
            WriteConnection(connection.start_element, connection.start_connector, connection.end_element, connection.end_connector, connection.foreign);
        }
        Line(2, "</ssd:Connections>");
    }

    void WriteExperiment(const SsdExperiment& experiment) {
        const bool has_settings = experiment.end_type || experiment.pacing || experiment.execution;
        if (!experiment.start_time && !experiment.stop_time && !has_settings && experiment.foreign.Empty()) {
            return;
        }
        std::string start = "<ssd:DefaultExperiment";
        if (experiment.start_time) {
            start += " startTime=\"" + Escape(*experiment.start_time) + "\"";
        }
        if (experiment.stop_time) {
            start += " stopTime=\"" + Escape(*experiment.stop_time) + "\"";
        }
        start += Attributes(experiment.foreign.attributes);
        if (!has_settings && experiment.foreign.elements.empty() && experiment.foreign.annotations.empty()) {
            Line(1, start + "/>");
            return;
        }
        Line(1, start + ">");
        // Vecosim's settings: the end type, the pacing mode and the execution mode.
        std::string settings;
        if (has_settings) {
            settings = "<vc:Experiment";
            if (experiment.end_type) {
                settings += " endType=\"" + std::string(EndTypeText(*experiment.end_type)) + "\"";
            }
            if (experiment.pacing) {
                settings += " pacing=\"" + std::string(PacingText(*experiment.pacing)) + "\"";
            }
            if (experiment.execution) {
                settings += " execution=\"" + std::string(ExecutionText(*experiment.execution)) + "\"";
            }
            settings += "/>";
        }
        WriteAnnotations(2, settings, experiment.foreign.annotations);
        WriteOthers(2, experiment.foreign.elements, kNoNames);
        Line(1, "</ssd:DefaultExperiment>");
    }

    std::string ssd_directory_;
    std::string source_;
    std::string out_;
    bool absolute_outside_paths_ = false;
};

[[noreturn]] void ThrowWriteError(const std::string& source, const std::string& reason) {
    throw cosim::ReportedError(report::Report {report::Severity::kError, source, "The system file cannot be written: " + reason + ".",
                                               "Check that the folder exists, that you may write to it and that there is free disk space."});
}

}  // namespace

std::string FormatSsd(const SsdDocument& document, const std::string_view ssd_directory, const std::string& source) {
    try {
        return SsdWriter(ssd_directory, source).Format(document);
    } catch (const UnrepresentableText& error) {
        cosim::ThrowConfigurationError(source, "The text \"" + std::string(error.what()) + "\" contains a control character, which cannot be saved in an SSD file.",
                                       "Remove the control character from the name or value.");
    }
}

void WriteSsdDocument(const SsdDocument& document, const std::filesystem::path& ssd) {
    const std::string source = ssd.u8string();
    const std::string content = FormatSsd(document, SsdDirectory(ssd), source);
    std::filesystem::path temporary = ssd;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
        file.close();
        if (!file) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            ThrowWriteError(source, "the temporary file " + temporary.u8string() + " cannot be written");
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, ssd, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        ThrowWriteError(source, report::ErrorText(error));
    }
}

}  // namespace vecosim::ssp
