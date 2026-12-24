// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "ssp/ssd_reader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include "pugixml.hpp"

#include "cosim/cosim_error.h"
#include "report/report.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_validation.h"

namespace vecosim::ssp {

namespace {

/// Larger SSD files are rejected before parsing; real ones have a few hundred kilobytes.
constexpr std::uintmax_t kMaxSsdSize = std::uintmax_t {64} * 1024 * 1024;

constexpr std::string_view kSspDefinitionType = "application/x-ssp-definition";
constexpr std::string_view kSspPackageType = "application/x-ssp-package";

/// The three connectors of an OSMP port (OSMP specification, "Binary variables").
enum class Role : std::uint8_t { kBaseLo, kBaseHi, kSize };

constexpr std::array<std::pair<std::string_view, Role>, 3> kRoleSuffixes {{{".base.lo", Role::kBaseLo}, {".base.hi", Role::kBaseHi}, {".size", Role::kSize}}};
constexpr std::array<std::string_view, 3> kRoleNames {"base.lo", "base.hi", "size"};
constexpr std::size_t kRoleCount = kRoleSuffixes.size();

std::string Quoted(const std::string_view text) { return "\"" + std::string(text) + "\""; }

std::string_view LocalName(const pugi::xml_node& node) {
    const std::string_view name = node.name();
    const std::size_t colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

// Namespace URI of an element, from the xmlns declarations of the element and its ancestors.
std::string_view NamespaceOf(const pugi::xml_node& node) {
    const std::string_view name = node.name();
    const std::size_t colon = name.find(':');
    const std::string attribute = colon == std::string_view::npos ? "xmlns" : "xmlns:" + std::string(name.substr(0, colon));
    for (pugi::xml_node current = node; !current.empty(); current = current.parent()) {
        if (const pugi::xml_attribute declaration = current.attribute(attribute.c_str())) {
            return declaration.value();
        }
    }
    return {};
}

bool Is(const pugi::xml_node& node, const std::string_view name_space, const std::string_view local_name) {
    return node.type() == pugi::node_element && LocalName(node) == local_name && NamespaceOf(node) == name_space;
}

// The first child element with the namespace and local name.
pugi::xml_node Child(const pugi::xml_node& node, const std::string_view name_space, const std::string_view local_name) {
    for (const pugi::xml_node child : node.children()) {
        if (Is(child, name_space, local_name)) {
            return child;
        }
    }
    return {};
}

// All child elements with the namespace and local name.
std::vector<pugi::xml_node> Children(const pugi::xml_node& node, const std::string_view name_space, const std::string_view local_name) {
    std::vector<pugi::xml_node> children;
    for (const pugi::xml_node child : node.children()) {
        if (Is(child, name_space, local_name)) {
            children.push_back(child);
        }
    }
    return children;
}

std::optional<std::string> OptionalAttribute(const pugi::xml_node& node, const char* name) {
    const pugi::xml_attribute attribute = node.attribute(name);
    return attribute.empty() ? std::nullopt : std::optional<std::string>(attribute.value());
}

// `ssc:Annotation` elements of the `ssd:Annotations` child, with the given type.
std::vector<pugi::xml_node> Annotations(const pugi::xml_node& node, const std::string_view type) {
    std::vector<pugi::xml_node> annotations;
    for (const pugi::xml_node annotation : Children(Child(node, kSsdNamespace, "Annotations"), kSscNamespace, "Annotation")) {
        if (annotation.attribute("type").value() == type) {
            annotations.push_back(annotation);
        }
    }
    return annotations;
}

// The first child element with the local name, whatever its namespace (OpenMCx's own elements).
pugi::xml_node ChildByLocalName(const pugi::xml_node& node, const std::string_view local_name) {
    for (const pugi::xml_node child : node.children()) {
        if (child.type() == pugi::node_element && LocalName(child) == local_name) {
            return child;
        }
    }
    return {};
}

// The OSMP port a connector name belongs to: the name without its role suffix; empty if it has none.
std::string PortOfConnector(const std::string& connector) {
    for (const auto& [suffix, role] : kRoleSuffixes) {
        if (connector.size() > suffix.size() && connector.compare(connector.size() - suffix.size(), suffix.size(), suffix) == 0) {
            return connector.substr(0, connector.size() - suffix.size());
        }
    }
    return {};
}

// A URI with a scheme other than "file:", e.g. "http://..." or "urn:...". A drive letter is no scheme.
bool HasNonFileScheme(const std::string& text) {
    const std::size_t colon = text.find(':');
    if (colon == std::string::npos || colon < 2 || std::isalpha(static_cast<unsigned char>(text[0])) == 0) {
        return false;
    }
    const bool is_scheme = std::all_of(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(colon), [](const char character) {
        return std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '+' || character == '-' || character == '.';
    });
    return is_scheme && text.compare(0, colon, "file") != 0 && text.compare(0, colon, "FILE") != 0;
}

/// Attributes that are dropped instead of kept: a stale date would be wrong after saving.
constexpr std::string_view kDroppedAttribute = "generationDateAndTime";

/// The namespaces the writer declares at the root; a kept element needs no declaration of its own for them.
bool IsDeclaredByWriter(const std::string_view prefix, const std::string_view uri) {
    return (prefix == "ssd" && uri == kSsdNamespace) || (prefix == "ssc" && uri == kSscNamespace) || (prefix == "ssv" && uri == kSsvNamespace) ||
           (prefix == "vc" && uri == kVecosimNamespace);
}

std::string PrefixOf(const std::string_view name) {
    const std::size_t colon = name.find(':');
    return colon == std::string_view::npos ? std::string() : std::string(name.substr(0, colon));
}

// The prefixes the elements and attributes of a subtree use ("" for the default namespace of unprefixed elements).
void CollectPrefixes(const pugi::xml_node& node, std::set<std::string>& prefixes) {
    prefixes.insert(PrefixOf(node.name()));
    for (const pugi::xml_attribute attribute : node.attributes()) {
        const std::string prefix = PrefixOf(attribute.name());
        if (!prefix.empty() && prefix != "xmlns" && prefix != "xml") {
            prefixes.insert(prefix);
        }
    }
    for (const pugi::xml_node child : node.children()) {
        if (child.type() == pugi::node_element) {
            CollectPrefixes(child, prefixes);
        }
    }
}

// The namespace URI an ancestor of the node declares for the prefix; no value if none does.
std::optional<std::string> OuterDeclaration(const pugi::xml_node& node, const std::string& prefix) {
    const std::string attribute = prefix.empty() ? "xmlns" : "xmlns:" + prefix;
    if (!node.attribute(attribute.c_str()).empty()) {
        return std::nullopt;  // Declared by the element itself, so the copy carries it.
    }
    for (pugi::xml_node current = node.parent(); !current.empty(); current = current.parent()) {
        if (const pugi::xml_attribute declaration = current.attribute(attribute.c_str())) {
            return std::string(declaration.value());
        }
    }
    return std::nullopt;
}

/// Keeps an element as XML on one line with the namespace declarations it takes from its ancestors.
ForeignElement Keep(const pugi::xml_node& node) {
    std::set<std::string> prefixes;
    CollectPrefixes(node, prefixes);
    pugi::xml_document fragment;
    pugi::xml_node copy = fragment.append_copy(node);
    for (const std::string& prefix : prefixes) {
        const std::optional<std::string> uri = OuterDeclaration(node, prefix);
        if (uri && !IsDeclaredByWriter(prefix, *uri)) {
            copy.append_attribute(prefix.empty() ? "xmlns" : ("xmlns:" + prefix).c_str()).set_value(uri->c_str());
        }
    }
    std::ostringstream text;
    copy.print(text, "", pugi::format_raw, pugi::encoding_utf8);
    return ForeignElement {std::string(LocalName(node)), text.str()};
}

/// The attributes of an element that are not in @p known, without prefixed attributes and namespace declarations.
std::vector<ForeignAttribute> KeepAttributes(const pugi::xml_node& node, const std::initializer_list<std::string_view> known) {
    std::vector<ForeignAttribute> kept;
    for (const pugi::xml_attribute attribute : node.attributes()) {
        const std::string_view name = attribute.name();
        if (name.find(':') != std::string_view::npos || name == "xmlns" || name == kDroppedAttribute || std::find(known.begin(), known.end(), name) != known.end()) {
            continue;
        }
        kept.push_back(ForeignAttribute {std::string(name), attribute.value()});
    }
    return kept;
}

/// The child elements of an element except the SSD elements named in @p known and `ssd:Annotations`.
std::vector<ForeignElement> KeepElements(const pugi::xml_node& node, const std::initializer_list<std::string_view> known) {
    std::vector<ForeignElement> kept;
    for (const pugi::xml_node child : node.children()) {
        if (child.type() != pugi::node_element || Is(child, kSsdNamespace, "Annotations")) {
            continue;
        }
        const bool is_known = NamespaceOf(child) == kSsdNamespace && std::find(known.begin(), known.end(), LocalName(child)) != known.end();
        if (!is_known) {
            kept.push_back(Keep(child));
        }
    }
    return kept;
}

/// The annotations of an element; Vecosim's own are left out if @p skip_vecosim, because the writer writes them anew.
std::vector<ForeignElement> KeepAnnotations(const pugi::xml_node& node, const bool skip_vecosim) {
    std::vector<ForeignElement> kept;
    for (const pugi::xml_node annotation : Child(node, kSsdNamespace, "Annotations").children()) {
        if (annotation.type() != pugi::node_element ||
            (skip_vecosim && Is(annotation, kSscNamespace, "Annotation") && annotation.attribute("type").value() == kVecosimAnnotationType)) {
            continue;
        }
        kept.push_back(Keep(annotation));
    }
    return kept;
}

/// Everything of an element that is kept without being interpreted.
ForeignContent KeepContent(const pugi::xml_node& node, const std::initializer_list<std::string_view> known_attributes, const std::initializer_list<std::string_view> known_elements,
                           const bool skip_vecosim_annotations) {
    return ForeignContent {KeepAttributes(node, known_attributes), KeepElements(node, known_elements), KeepAnnotations(node, skip_vecosim_annotations)};
}

// Removes the comments of a subtree; returns whether there were any.
bool RemoveComments(pugi::xml_node node) {
    bool removed = false;
    for (pugi::xml_node child = node.first_child(); !child.empty();) {
        const pugi::xml_node next = child.next_sibling();
        if (child.type() == pugi::node_comment) {
            node.remove_child(child);
            removed = true;
        } else if (child.type() == pugi::node_element) {
            removed = RemoveComments(child) || removed;
        }
        child = next;
    }
    return removed;
}

// Whether a system's parameter bindings carry anything: a parameter, a mapping or an external file.
bool CarriesParameters(const pugi::xml_node& bindings) {
    if (!bindings
             .find_node([](const pugi::xml_node& node) { return node.type() == pugi::node_element && (LocalName(node) == "Parameter" || LocalName(node) == "ParameterMapping"); })
             .empty()) {
        return true;
    }
    const auto children = bindings.children();
    return std::any_of(children.begin(), children.end(), [](const pugi::xml_node& binding) { return !binding.attribute("source").empty(); });
}

// "<port>.<role>", e.g. "OSMPSensorViewIn.base.lo".
std::string ConnectorName(const std::string& port, const std::size_t role) {
    std::string name = port;
    name += '.';
    name += kRoleNames.at(role);
    return name;
}

std::size_t LineOf(const std::string_view text, const std::ptrdiff_t offset) {
    const std::size_t end = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(offset, 0, static_cast<std::ptrdiff_t>(text.size())));
    return static_cast<std::size_t>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(end), '\n')) + 1;
}

/// What a connector of a component is.
struct ConnectorInfo {
    bool is_osmp = false;  ///< Part of an OSMP port (else an ignored signal connector).
    std::string port;      ///< The OSMP port.
    Role role = Role::kBaseLo;
    PortDirection direction = PortDirection::kInput;
    bool is_binary = false;  ///< An `ssc:Binary` connector (SSP 2.0 style, for FMI 3.0 later).
    ForeignContent foreign;  ///< Kept content of the connector.
};

/// The connectors of a read component, for resolving the connections.
struct ComponentConnectors {
    std::map<std::string, ConnectorInfo> connectors;
    std::set<std::string> rejected_ports;       ///< OSMP ports with an Error; their connections are skipped.
    std::vector<std::string> other_connectors;  ///< Ignored connectors, in file order.
    std::set<std::string> connected_others;     ///< Ignored connectors that are connected (reported per connection).
};

/// One OSMP port while its connectors are collected.
struct PortParts {
    std::string kind;
    std::array<std::size_t, kRoleCount> counts {};
    bool mixed_kinds = false;
};

/// One logical connection while its three SSD connections are collected.
struct ConnectionParts {
    SsdConnection connection;
    std::array<std::size_t, kRoleCount> counts {};
    bool broken = false;
};

/// Reads one SSD.
class SsdReader {
   public:
    SsdReader(const std::string_view ssd_directory, std::string source) : ssd_directory_(ssd_directory), source_(std::move(source)) {}

    SsdReadResult Read(const std::string_view xml) {
        pugi::xml_document xml_document;
        const pugi::xml_parse_result result = xml_document.load_buffer(xml.data(), xml.size(), pugi::parse_default | pugi::parse_comments);
        if (!result) {
            Error("The system file is not valid XML (line " + std::to_string(LineOf(xml, result.offset)) + ": " + result.description() + ").",
                  "Correct the file in a text editor, or save the system again from an SSP tool.");
            return Finish();
        }
        document_.had_comments = RemoveComments(xml_document.root());
        const pugi::xml_node root = xml_document.document_element();
        if (!Is(root, kSsdNamespace, "SystemStructureDescription")) {
            Error("The file is not an SSD file: its root element is not an SSP 1.0 SystemStructureDescription.", "Open a system structure description (.ssd) file.");
            return Finish();
        }
        const std::string version = root.attribute("version").value();
        if (version.rfind("1.", 0) != 0 && version.rfind("2.", 0) != 0) {
            Warning("The file declares the SSP version " + Quoted(version) + "; Vecosim reads SSP 1.0.", "Check the system after loading; save it again to write SSP 1.0.");
        }
        const pugi::xml_node system = Child(root, kSsdNamespace, "System");
        if (!system) {
            Error("The file contains no system.", "Open an SSD file that describes a system (ssd:System).");
            return Finish();
        }
        document_.name = system.attribute("name").empty() ? root.attribute("name").value() : system.attribute("name").value();
        document_.root_foreign = KeepContent(root, {"version", "name"}, {"System", "DefaultExperiment"}, false);
        KeepSystemContent(system);
        ReadSystemParameters(system);
        ReadElements(Child(system, kSsdNamespace, "Elements"));
        ReadConnections(Child(system, kSsdNamespace, "Connections"));
        ReadExperiment(Child(root, kSsdNamespace, "DefaultExperiment"));
        return Finish();
    }

   private:
    void Error(std::string message, std::string hint) { reports_.push_back(report::Report {report::Severity::kError, source_, std::move(message), std::move(hint)}); }

    void Warning(std::string message, std::string hint) { reports_.push_back(report::Report {report::Severity::kWarning, source_, std::move(message), std::move(hint)}); }

    void Info(std::string message, std::string hint) { reports_.push_back(report::Report {report::Severity::kInfo, source_, std::move(message), std::move(hint)}); }

    SsdReadResult Finish() {
        std::vector<report::Report> validation = ValidateDocument(document_, source_);
        reports_.insert(reports_.end(), std::make_move_iterator(validation.begin()), std::make_move_iterator(validation.end()));
        SsdReadResult result;
        const bool has_error = std::any_of(reports_.begin(), reports_.end(), [](const report::Report& item) { return item.severity == report::Severity::kError; });
        if (!has_error) {
            result.document = std::move(document_);
        }
        result.reports = std::move(reports_);
        return result;
    }

    void KeepSystemContent(const pugi::xml_node& system) {
        document_.system_foreign = KeepContent(system, {"name"}, {"Elements", "Connections", "ParameterBindings"}, false);
        // System parameter bindings without content (written by easySSP into every file) are dropped; others are kept.
        for (const pugi::xml_node bindings : Children(system, kSsdNamespace, "ParameterBindings")) {
            if (CarriesParameters(bindings)) {
                document_.system_foreign.elements.push_back(Keep(bindings));
            }
        }
    }

    void ReadSystemParameters(const pugi::xml_node& system) {
        if (!Child(system, kSsdNamespace, "Connectors").children().empty()) {
            Warning("The connectors of the system itself are ignored.", "Vecosim systems have no external connectors; connect the components directly.");
        }
        std::vector<SsdParameter> parameters;
        ReadParameterBindings(system, "the system", parameters);
        if (!parameters.empty()) {
            Warning("The parameters of the system itself are ignored.", "Set the parameters on the components.");
        }
    }

    void ReadElements(const pugi::xml_node& elements) {
        for (const pugi::xml_node element : elements.children()) {
            if (element.type() != pugi::node_element) {
                continue;
            }
            const std::string name = element.attribute("name").value();
            if (Is(element, kSsdNamespace, "Component")) {
                ReadComponent(element);
            } else if (Is(element, kSsdNamespace, "System")) {
                rejected_components_.insert(name);
                Error("The system contains the nested system " + Quoted(name) + "; nested systems are not supported.",
                      "Move the components of the nested system into the top-level system.");
            } else {
                rejected_components_.insert(name);
                Error("The element " + Quoted(name) + " (" + element.name() + ") is not supported.",
                      "Vecosim systems contain FMU components and built-in nodes only; remove the element.");
            }
        }
    }

    std::optional<cosim::NodeKind> ComponentKind(const pugi::xml_node& element, const std::string& name) {
        const pugi::xml_attribute type_attribute = element.attribute("type");
        const std::string type = type_attribute.empty() ? std::string(kFmuComponentType) : type_attribute.value();
        if (type == kFmuComponentType) {
            const std::string implementation = element.attribute("implementation").value();
            if (implementation == "ModelExchange") {
                Error("The component " + Quoted(name) + " uses the FMU for Model Exchange; Vecosim runs FMUs for Co-Simulation only.",
                      "Set implementation=\"CoSimulation\" and use an FMU that supports Co-Simulation.");
                return std::nullopt;
            }
            return cosim::NodeKind::kFmu;
        }
        if (type == kTraceWriterComponentType) {
            return cosim::NodeKind::kTraceWriter;
        }
        if (type == kVisualizerComponentType) {
            return cosim::NodeKind::kVisualizer;
        }
        if (type == kTracePlayerComponentType) {
            return cosim::NodeKind::kTracePlayer;
        }
        if (type == kSspDefinitionType || type == kSspPackageType) {
            Error("The component " + Quoted(name) + " is a nested system (" + type + "); nested systems are not supported.",
                  "Move the components of the nested system into the top-level system.");
        } else {
            Error(
                "The component " + Quoted(name) + " has the unsupported type " + Quoted(type) + ".",
                "Vecosim runs FMUs (application/x-fmu-sharedlibrary) and its built-in trace player, trace writer and visualizer; remove the component or replace it with an FMU.");
        }
        return std::nullopt;
    }

    void ReadComponent(const pugi::xml_node& element) {
        SsdComponent component;
        component.name = element.attribute("name").value();
        const std::optional<cosim::NodeKind> kind = ComponentKind(element, component.name);
        if (!kind) {
            rejected_components_.insert(component.name);
            return;
        }
        component.kind = *kind;
        ReadSource(element, component);
        ReadConnectors(Child(element, kSsdNamespace, "Connectors"), component);
        if (const pugi::xml_node geometry = Child(element, kSsdNamespace, "ElementGeometry")) {
            component.geometry = SsdGeometry {geometry.attribute("x1").value(), geometry.attribute("y1").value(), geometry.attribute("x2").value(),
                                              geometry.attribute("y2").value(), KeepAttributes(geometry, {"x1", "y1", "x2", "y2"})};
        }
        component.foreign = KeepContent(element, {"name", "type", "source", "implementation"}, {"Connectors", "ElementGeometry", "ParameterBindings"}, true);
        KeepParameterBindingContent(element, component);
        ReadParameterBindings(element, "the component " + Quoted(component.name), component.parameters);
        ReadComponentAnnotations(element, component);
        document_.components.push_back(std::move(component));
    }

    static void KeepParameterBindingContent(const pugi::xml_node& element, SsdComponent& component) {
        const pugi::xml_node binding = Child(Child(element, kSsdNamespace, "ParameterBindings"), kSsdNamespace, "ParameterBinding");
        if (binding.empty()) {
            return;
        }
        component.parameter_binding = KeepContent(binding, {"source"}, {"ParameterValues"}, false);
        const pugi::xml_node set = Child(Child(binding, kSsdNamespace, "ParameterValues"), kSsvNamespace, "ParameterSet");
        if (!set.empty()) {
            std::vector<ForeignAttribute> attributes = KeepAttributes(set, {"version"});
            // The name the writer gives every set is not foreign: without this, a saved and reopened document would
            // differ from the one saved. Other names (e.g. easySSP's) are kept and written back.
            attributes.erase(std::remove_if(attributes.begin(), attributes.end(),
                                            [](const ForeignAttribute& attribute) { return attribute.name == "name" && attribute.value == kDefaultParameterSetName; }),
                             attributes.end());
            component.parameter_set = ForeignContent {std::move(attributes), {}, {}};
            for (const pugi::xml_node child : set.children()) {
                if (child.type() == pugi::node_element && !Is(child, kSsvNamespace, "Parameters")) {
                    component.parameter_set.elements.push_back(Keep(child));
                }
            }
        }
    }

    void ReadSource(const pugi::xml_node& element, SsdComponent& component) {
        const std::string source = element.attribute("source").value();
        if (component.kind != cosim::NodeKind::kFmu) {
            if (source != BuiltInSource(component.kind)) {
                Warning("The source " + Quoted(source) + " of the built-in node " + Quoted(component.name) + " is ignored.",
                        "Built-in nodes have the source " + std::string(BuiltInSource(component.kind)) + "; saving the system corrects it.");
            }
            return;
        }
        if (source.empty()) {
            return;  // Reported by ValidateDocument().
        }
        if (HasNonFileScheme(source)) {
            Error("The FMU file of " + Quoted(component.name) + " is the URI " + source + ", which is not supported.",
                  "Store the FMU next to the system file or in a subfolder and set its path relative to the system file.");
            return;
        }
        component.source = ResolveStoredPath(source);
    }

    // Resolves a stored path. A file that refers to a file outside its folder by an absolute path keeps that style when
    // it is saved (SsdDocument::absolute_outside_paths), e.g. a copy of an example system.
    std::string ResolveStoredPath(const std::string& stored) {
        std::string resolved = ResolvePath(stored, ssd_directory_);
        if (IsAbsolutePath(stored) && !IsInsideFolder(resolved, ssd_directory_)) {
            document_.absolute_outside_paths = true;
        }
        return resolved;
    }

    void ReadConnectors(const pugi::xml_node& connectors, SsdComponent& component) {
        ComponentConnectors& info = connectors_[component.name];
        std::map<std::string, PortParts> parts;
        std::vector<std::string> order;
        for (const pugi::xml_node connector : Children(connectors, kSsdNamespace, "Connector")) {
            const std::string name = connector.attribute("name").value();
            const std::string kind = connector.attribute("kind").value();
            // NOLINTNEXTLINE(readability-qualified-auto): an iterator, which is a pointer only in some standard libraries (not MSVC's)
            const auto suffix = std::find_if(kRoleSuffixes.begin(), kRoleSuffixes.end(), [&name](const auto& item) {
                return name.size() > item.first.size() && name.compare(name.size() - item.first.size(), item.first.size(), item.first) == 0;
            });
            const bool is_integer = static_cast<bool>(Child(connector, kSscNamespace, "Integer"));
            if (suffix == kRoleSuffixes.end() || !is_integer || (kind != "input" && kind != "output")) {
                ConnectorInfo other;
                other.is_binary = static_cast<bool>(Child(connector, kSscNamespace, "Binary"));
                info.connectors[name] = other;
                info.other_connectors.push_back(name);
                component.other_connectors.push_back(Keep(connector));
                continue;
            }
            const std::string port = name.substr(0, name.size() - suffix->first.size());
            ForeignContent foreign {KeepAttributes(connector, {"name", "kind"}), {}, {}};
            for (const pugi::xml_node child : connector.children()) {
                if (child.type() == pugi::node_element && !Is(child, kSscNamespace, "Integer")) {
                    foreign.elements.push_back(Keep(child));
                }
            }
            info.connectors[name] = ConnectorInfo {true, port, suffix->second, kind == "input" ? PortDirection::kInput : PortDirection::kOutput, false, std::move(foreign)};
            auto [entry, inserted] = parts.try_emplace(port, PortParts {kind, {}, false});
            if (inserted) {
                order.push_back(port);
            }
            entry->second.mixed_kinds = entry->second.mixed_kinds || entry->second.kind != kind;
            ++entry->second.counts.at(static_cast<std::size_t>(suffix->second));
        }
        for (const std::string& port : order) {
            if (CheckPortParts(component.name, port, parts.at(port))) {
                SsdPort ssd_port {port, parts.at(port).kind == "input" ? PortDirection::kInput : PortDirection::kOutput, {}};
                for (std::size_t role = 0; role < kRoleCount; ++role) {
                    ssd_port.connectors.at(role) = info.connectors.at(ConnectorName(port, role)).foreign;
                }
                component.ports.push_back(std::move(ssd_port));
            } else {
                info.rejected_ports.insert(port);
            }
        }
    }

    bool CheckPortParts(const std::string& component, const std::string& port, const PortParts& parts) {
        const std::string where = "The OSMP port " + Quoted(port) + " of " + Quoted(component);
        const std::string hint =
            "An OSMP port consists of the three Integer connectors " + port + ".base.lo, " + port + ".base.hi and " + port + ".size of the same kind; declare each of them once.";
        if (parts.mixed_kinds) {
            Error(where + " has both input and output connectors.", hint);
            return false;
        }
        // NOLINTNEXTLINE(readability-qualified-auto): an iterator, which is a pointer only in some standard libraries (not MSVC's)
        const auto missing = std::find(parts.counts.begin(), parts.counts.end(), std::size_t {0});
        if (missing != parts.counts.end()) {
            Error(where + " is incomplete: the connector " + ConnectorName(port, static_cast<std::size_t>(missing - parts.counts.begin())) + " is missing.", hint);
            return false;
        }
        // NOLINTNEXTLINE(readability-qualified-auto): an iterator, which is a pointer only in some standard libraries (not MSVC's)
        const auto duplicate = std::find_if(parts.counts.begin(), parts.counts.end(), [](const std::size_t count) { return count > 1; });
        if (duplicate != parts.counts.end()) {
            Error(where + " declares the connector " + ConnectorName(port, static_cast<std::size_t>(duplicate - parts.counts.begin())) + " more than once.", hint);
            return false;
        }
        return true;
    }

    void ReadParameterBindings(const pugi::xml_node& element, const std::string& owner, std::vector<SsdParameter>& parameters) {
        for (const pugi::xml_node binding : Children(Child(element, kSsdNamespace, "ParameterBindings"), kSsdNamespace, "ParameterBinding")) {
            if (const std::string file = binding.attribute("source").value(); !file.empty()) {
                Error("The parameters of " + owner + " are in the external file " + Quoted(file) + ", which is not supported.",
                      "Copy the parameter values into the SSD (ssd:ParameterValues).");
            }
            if (!Child(binding, kSsdNamespace, "ParameterMapping").empty()) {
                Warning("The parameter mapping of " + owner + " is ignored.", "Bind the parameters by their names, without a mapping.");
            }
            const pugi::xml_node values = Child(binding, kSsdNamespace, "ParameterValues");
            for (const pugi::xml_node set : Children(values, kSsvNamespace, "ParameterSet")) {
                for (const pugi::xml_node parameter : Children(Child(set, kSsvNamespace, "Parameters"), kSsvNamespace, "Parameter")) {
                    ReadParameter(parameter, owner, parameters);
                }
            }
        }
    }

    void ReadParameter(const pugi::xml_node& parameter, const std::string& owner, std::vector<SsdParameter>& parameters) {
        static const std::array<std::pair<std::string_view, ParameterType>, 4> kTypes {
            {{"Real", ParameterType::kReal}, {"Integer", ParameterType::kInteger}, {"Boolean", ParameterType::kBoolean}, {"String", ParameterType::kString}}};
        const std::string name = parameter.attribute("name").value();
        for (const pugi::xml_node value : parameter.children()) {
            if (value.type() != pugi::node_element || NamespaceOf(value) != kSsvNamespace) {
                continue;
            }
            // NOLINTNEXTLINE(readability-qualified-auto): an iterator, which is a pointer only in some standard libraries (not MSVC's)
            const auto type = std::find_if(kTypes.begin(), kTypes.end(), [&value](const auto& item) { return item.first == LocalName(value); });
            if (type == kTypes.end()) {
                Error("The parameter " + Quoted(name) + " of " + owner + " has the unsupported type " + std::string(LocalName(value)) + ".",
                      "Use a Real, Integer, Boolean or String value; FMI 2.0 enumerations are set as Integer.");
                return;
            }
            ForeignContent foreign {KeepAttributes(parameter, {"name"}), {}, {}};
            for (const pugi::xml_node child : parameter.children()) {
                if (child.type() == pugi::node_element && child != value) {
                    foreign.elements.push_back(Keep(child));
                }
            }
            parameters.push_back(SsdParameter {name, type->second, value.attribute("value").value(), false, std::move(foreign), KeepAttributes(value, {"value"})});
            return;
        }
        Error("The parameter " + Quoted(name) + " of " + owner + " has no value.", "Add a value, e.g. <ssv:Real value=\"1.0\"/>, or remove the parameter.");
    }

    void ReadComponentAnnotations(const pugi::xml_node& element, SsdComponent& component) {
        std::vector<std::string> paths;
        for (const pugi::xml_node annotation : Annotations(element, kVecosimAnnotationType)) {
            const pugi::xml_node settings = Child(annotation, kVecosimNamespace, "Component");
            if (!settings.empty()) {
                component.step_size = OptionalAttribute(settings, "stepSize");
                component.ground_truth_input = OptionalAttribute(settings, "groundTruthInput");
                ReadExclusion(settings, component);
            }
            // vc:Paths is written inside vc:Component; directly in the annotation it is accepted too.
            for (const pugi::xml_node parent : {settings, annotation}) {
                for (const pugi::xml_node path : Children(Child(parent, kVecosimNamespace, "Paths"), kVecosimNamespace, "Path")) {
                    paths.emplace_back(path.attribute("parameter").value());
                }
            }
        }
        if (!component.step_size) {
            for (const pugi::xml_node annotation : Annotations(element, kOpenMcxComponentType)) {
                if (std::optional<std::string> delta_time = OptionalAttribute(ChildByLocalName(annotation, "Component"), "deltaTime")) {
                    component.step_size = std::move(delta_time);
                }
            }
        }
        // A built-in's path parameter is a path even if the annotation does not say so (e.g. edited by hand).
        const std::string_view built_in_path = BuiltInPathParameter(component.kind);
        if (!built_in_path.empty() && std::find(paths.begin(), paths.end(), built_in_path) == paths.end()) {
            paths.emplace_back(built_in_path);
        }
        MarkPathParameters(paths, component);
    }

    void ReadExclusion(const pugi::xml_node& settings, SsdComponent& component) {
        const pugi::xml_attribute exclusion = settings.attribute("excludeFromParallelExecution");
        if (exclusion.empty()) {
            return;
        }
        const std::string_view text = exclusion.value();
        if (text == "true" || text == "1") {
            component.exclude_from_parallel = true;
        } else if (text == "false" || text == "0") {
            component.exclude_from_parallel = false;
        } else {
            Error("The value " + Quoted(text) + " of excludeFromParallelExecution of " + Quoted(component.name) + " is not a Boolean.",
                  R"(Use excludeFromParallelExecution="true" or "false".)");
        }
    }

    void MarkPathParameters(const std::vector<std::string>& paths, SsdComponent& component) {
        for (const std::string& path : paths) {
            const auto parameter = std::find_if(component.parameters.begin(), component.parameters.end(), [&path](const SsdParameter& item) { return item.name == path; });
            if (parameter == component.parameters.end()) {
                if (path != BuiltInPathParameter(component.kind)) {
                    Warning("The path parameter " + Quoted(path) + " of " + Quoted(component.name) + " has no value and is ignored.",
                            "Set a value for the parameter, or remove it from the component's list of path parameters.");
                }
                continue;
            }
            parameter->is_path = true;
            if (parameter->type == ParameterType::kString && !parameter->value.empty()) {
                parameter->value = ResolveStoredPath(parameter->value);
            }
        }
    }

    void ReadConnections(const pugi::xml_node& connections) {
        std::vector<ConnectionParts> groups;
        for (const pugi::xml_node connection : Children(connections, kSsdNamespace, "Connection")) {
            ReadConnection(connection, groups);
        }
        for (const ConnectionParts& group : groups) {
            if (group.broken) {
                continue;
            }
            const std::string text =
                Quoted(group.connection.from.node) + "." + group.connection.from.port + " -> " + Quoted(group.connection.to.node) + "." + group.connection.to.port;
            const std::string hint = "An OSMP connection consists of three connections: base.lo to base.lo, base.hi to base.hi and size to size.";
            // NOLINTNEXTLINE(readability-qualified-auto): an iterator, which is a pointer only in some standard libraries (not MSVC's)
            const auto missing = std::find(group.counts.begin(), group.counts.end(), std::size_t {0});
            if (missing != group.counts.end()) {
                Error("The OSMP connection " + text + " is incomplete: the connection of " + std::string(kRoleNames.at(static_cast<std::size_t>(missing - group.counts.begin()))) +
                          " is missing.",
                      hint);
            } else if (std::any_of(group.counts.begin(), group.counts.end(), [](const std::size_t count) { return count > 1; })) {
                Error("The OSMP connection " + text + " contains a connection more than once.", hint);
            } else {
                document_.connections.push_back(group.connection);
            }
        }
        ReportIgnoredConnectors();
    }

    // The connector of a connection end; nullptr if the connection is skipped (the reason is reported, if needed).
    const ConnectorInfo* ResolveConnector(const std::string& element, const std::string& connector, const std::string& text) {
        if (rejected_components_.count(element) != 0) {
            return nullptr;
        }
        const auto component = connectors_.find(element);
        if (component == connectors_.end()) {
            Error("The connection " + text + " refers to the unknown component " + Quoted(element) + ".",
                  "Correct the component name of the connection, or remove the connection.");
            return nullptr;
        }
        const auto found = component->second.connectors.find(connector);
        if (found == component->second.connectors.end() && component->second.rejected_ports.count(PortOfConnector(connector)) != 0) {
            return nullptr;  // The missing part of a rejected port.
        }
        if (found == component->second.connectors.end()) {
            Error("The connection " + text + " refers to the unknown connector " + Quoted(connector) + " of " + Quoted(element) + ".",
                  "Declare the connector on the component, or remove the connection.");
            return nullptr;
        }
        if (!found->second.is_osmp) {
            component->second.connected_others.insert(connector);
            if (found->second.is_binary) {
                Error("The connection " + text + " connects the Binary connector " + Quoted(connector) + "; Binary connectors are not supported yet.",
                      "Declare the OSMP port as the three Integer connectors " + connector + ".base.lo, .base.hi and .size, and connect each of them.");
            } else {
                Error("The connection " + text + " connects " + Quoted(connector) + ", which is not part of an OSMP port.",
                      "Only OSI data can be connected: connect the three Integer connectors .base.lo, .base.hi and .size of OSMP ports.");
            }
            return nullptr;
        }
        if (component->second.rejected_ports.count(found->second.port) != 0) {
            return nullptr;
        }
        return &found->second;
    }

    // A connection of OSMP configuration variables (e.g. OSMPSensorViewInConfigRequest from a sensor to its source):
    // ignored with one Warning per port pair, because the engine performs the configuration handshake.
    bool IsConfigurationConnection(const pugi::xml_node& connection, const std::string& start_element, const std::string& start_connector, const std::string& end_element,
                                   const std::string& end_connector) {
        const std::string start_port = PortOfConnector(start_connector);
        const std::string end_port = PortOfConnector(end_connector);
        if (!IsConfigurationPort(start_port) || !IsConfigurationPort(end_port) || connectors_.count(start_element) == 0 || connectors_.count(end_element) == 0) {
            return false;
        }
        connectors_.at(start_element).connected_others.insert(start_connector);
        connectors_.at(end_element).connected_others.insert(end_connector);
        document_.ignored_connections.push_back(SsdIgnoredConnection {start_element, start_connector, end_element, end_connector,
                                                                      KeepContent(connection, {"startElement", "startConnector", "endElement", "endConnector"}, {}, false)});
        if (ignored_configuration_connections_.insert(start_element + "\n" + start_port + "\n" + end_element + "\n" + end_port).second) {
            Warning(
                "The connection " + Quoted(start_element) + "." + start_port + " -> " + Quoted(end_element) + "." + end_port + " between OSMP configuration variables is ignored.",
                "Vecosim negotiates the sensor view configuration itself; remove the connection.");
        }
        return true;
    }

    void ReadConnection(const pugi::xml_node& connection, std::vector<ConnectionParts>& groups) {
        const std::string start_element = connection.attribute("startElement").value();
        const std::string start_connector = connection.attribute("startConnector").value();
        const std::string end_element = connection.attribute("endElement").value();
        const std::string end_connector = connection.attribute("endConnector").value();
        const std::string text = Quoted(start_element) + "." + start_connector + " -> " + Quoted(end_element) + "." + end_connector;
        if (start_element.empty() || end_element.empty()) {
            Error("The connection " + text + " connects a connector of the system itself, which is not supported.", "Connect the components directly.");
            return;
        }
        if (IsConfigurationConnection(connection, start_element, start_connector, end_element, end_connector)) {
            return;
        }
        const ConnectorInfo* start = ResolveConnector(start_element, start_connector, text);
        const ConnectorInfo* end = ResolveConnector(end_element, end_connector, text);
        if (start == nullptr || end == nullptr) {
            return;
        }
        // Start and end do not imply the direction of the data flow; the kinds do (SSP 1.0, ssd:Connection).
        const bool reversed = start->direction == PortDirection::kInput && end->direction == PortDirection::kOutput;
        const cosim::ModelConnection logical = reversed ? cosim::ModelConnection {{end_element, end->port}, {start_element, start->port}}
                                                        : cosim::ModelConnection {{start_element, start->port}, {end_element, end->port}};
        const auto [index, inserted] = group_index_.try_emplace(std::make_tuple(logical.from.node, logical.from.port, logical.to.node, logical.to.port), groups.size());
        if (inserted) {
            groups.push_back(ConnectionParts {SsdConnection(logical), {}, false});
        }
        ConnectionParts* const group = &groups.at(index->second);
        if (start->role != end->role) {
            if (!group->broken) {
                Error("The connection " + text + " connects " + std::string(kRoleNames.at(static_cast<std::size_t>(start->role))) + " to " +
                          std::string(kRoleNames.at(static_cast<std::size_t>(end->role))) + ".",
                      "Connect base.lo to base.lo, base.hi to base.hi and size to size.");
            }
            group->broken = true;
            return;
        }
        ++group->counts.at(static_cast<std::size_t>(start->role));
        if (group->counts.at(static_cast<std::size_t>(start->role)) == 1) {
            group->connection.parts.at(static_cast<std::size_t>(start->role)) =
                KeepContent(connection, {"startElement", "startConnector", "endElement", "endConnector"}, {}, false);
        }
    }

    void ReportIgnoredConnectors() {
        for (const SsdComponent& component : document_.components) {
            const ComponentConnectors& info = connectors_.at(component.name);
            std::string names;
            for (const std::string& name : info.other_connectors) {
                if (info.connected_others.count(name) == 0) {
                    names += names.empty() ? "" : ", ";
                    names += name;
                }
            }
            if (!names.empty()) {
                Warning("The connectors " + names + " of " + Quoted(component.name) + " are not OSMP ports and are ignored.",
                        "Vecosim only connects OSI data; OSMP ports are declared as the three Integer connectors .base.lo, .base.hi and .size.");
            }
        }
    }

    void ReadExperiment(const pugi::xml_node& experiment) {
        if (!experiment) {
            return;
        }
        document_.experiment.start_time = OptionalAttribute(experiment, "startTime");
        document_.experiment.stop_time = OptionalAttribute(experiment, "stopTime");
        document_.experiment.foreign = KeepContent(experiment, {"startTime", "stopTime"}, {}, true);
        for (const pugi::xml_node annotation : Annotations(experiment, kVecosimAnnotationType)) {
            const pugi::xml_node settings = Child(annotation, kVecosimNamespace, "Experiment");
            if (const pugi::xml_attribute end_type = settings.attribute("endType")) {
                document_.experiment.end_type = ParseEndType(end_type.value());
                if (!document_.experiment.end_type) {
                    Error("The end type " + Quoted(end_type.value()) + " is unknown.", R"(Use endType="first-component" or endType="end-time".)");
                }
            }
            if (const pugi::xml_attribute pacing = settings.attribute("pacing")) {
                document_.experiment.pacing = ParsePacing(pacing.value());
                if (!document_.experiment.pacing) {
                    Error("The pacing mode " + Quoted(pacing.value()) + " is unknown.", R"(Use pacing="real-time-limited" or pacing="unlimited".)");
                }
            }
            if (const pugi::xml_attribute execution = settings.attribute("execution")) {
                document_.experiment.execution = ParseExecution(execution.value());
                if (!document_.experiment.execution) {
                    Error("The execution mode " + Quoted(execution.value()) + " is unknown.", R"(Use execution="sequential" or execution="parallel".)");
                }
            }
        }
        for (const pugi::xml_node annotation : Annotations(experiment, kOpenMcxTaskType)) {
            ReadOpenMcxTask(ChildByLocalName(annotation, "Task"));
        }
    }

    void ReadOpenMcxTask(const pugi::xml_node& task) {
        if (const pugi::xml_attribute end_type = task.attribute("endType"); !end_type.empty() && !document_.experiment.end_type) {
            const std::string_view text = end_type.value();
            if (text == "end_time") {
                document_.experiment.end_type = cosim::EndType::kEndTime;
            } else if (text == "first_component") {
                document_.experiment.end_type = cosim::EndType::kFirstComponent;
            } else {
                Warning("The OpenMCx end type " + Quoted(text) + " is unknown and ignored.", "Vecosim ends the run when the first component has finished.");
            }
        }
        if (const pugi::xml_attribute delta_time = task.attribute("deltaTime")) {
            ApplyCommonStepSize(delta_time.value());
        }
    }

    // OpenMCx steps every component without its own deltaTime with the task's deltaTime, so Vecosim does the same for
    // FMUs without a step size. The text is kept, so saving writes it as each FMU's step size.
    void ApplyCommonStepSize(const std::string& step_size) {
        std::size_t applied = 0;
        for (SsdComponent& component : document_.components) {
            if (component.kind == cosim::NodeKind::kFmu && !component.step_size) {
                component.step_size = step_size;
                ++applied;
            }
        }
        if (applied > 0) {
            Info("The common OpenMCx step size of " + step_size + " s is used for " + std::to_string(applied) + (applied == 1 ? " FMU" : " FMUs") +
                     " without a step size of their own.",
                 "Saving the system stores it as the step size of each of these FMUs; change it per component if an FMU should run at another rate.");
        }
    }

    std::string ssd_directory_;
    std::string source_;
    SsdDocument document_;
    std::vector<report::Report> reports_;
    std::map<std::string, ComponentConnectors> connectors_;
    std::set<std::string> rejected_components_;
    std::set<std::string> ignored_configuration_connections_;
    /// Index into the connection groups by (from node, from port, to node, to port).
    std::map<std::tuple<std::string, std::string, std::string, std::string>, std::size_t> group_index_;
};

std::string ReadFile(const std::filesystem::path& ssd, const std::string& source) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(ssd, error);
    if (error) {
        cosim::ThrowConfigurationError(source, "The system file cannot be read: " + report::ErrorText(error) + ".", "Check that the file exists and that you may read it.");
    }
    if (size > kMaxSsdSize) {
        cosim::ThrowConfigurationError(source, "The system file is larger than the limit of " + std::to_string(kMaxSsdSize) + " bytes.", "Check that the file is an SSD file.");
    }
    std::ifstream file(ssd, std::ios::binary);
    std::ostringstream text;
    if (file.is_open()) {
        text << file.rdbuf();
    }
    if (!file.is_open() || file.bad()) {
        cosim::ThrowConfigurationError(source, "The system file cannot be read.", "Check that the file exists and that you may read it.");
    }
    return text.str();
}

}  // namespace

SsdReadResult ParseSsd(const std::string_view xml, const std::string_view ssd_directory, const std::string& source) { return SsdReader(ssd_directory, source).Read(xml); }

SsdDocument ReadSsdDocument(const std::filesystem::path& ssd, report::Reporter& reporter) {
    const std::string source = ssd.u8string();
    SsdReadResult result = ParseSsd(ReadFile(ssd, source), SsdDirectory(ssd), source);
    for (const report::Report& item : result.reports) {
        reporter.Submit(item);
    }
    if (!result.document) {
        const auto errors = std::count_if(result.reports.begin(), result.reports.end(), [](const report::Report& item) { return item.severity == report::Severity::kError; });
        cosim::ThrowConfigurationError(source, "The system cannot be loaded because of " + std::to_string(errors) + (errors == 1 ? " error." : " errors."),
                                       "Correct the errors reported for this file, then load it again.");
    }
    return std::move(*result.document);
}

}  // namespace vecosim::ssp
