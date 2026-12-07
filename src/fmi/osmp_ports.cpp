// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/osmp_ports.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <map>
#include <utility>

namespace vecosim::fmi {

namespace {

/// OSI top-level messages that OSMP variables carry.
constexpr std::array<std::string_view, 10> kOsiMessages {"GroundTruth",          "SensorView",    "SensorViewConfiguration", "SensorData",      "TrafficCommand",
                                                         "TrafficCommandUpdate", "TrafficUpdate", "StreamingUpdate",         "HostVehicleData", "MotionRequest"};
constexpr std::string_view kOsiMimeType = "application/x-open-simulation-interface";
constexpr std::string_view kOsmpNamePrefix = "OSMP";
constexpr std::string_view kSensorViewConfiguration = "SensorViewConfiguration";
constexpr std::string_view kGroundTruth = "GroundTruth";

/// Parts of a binary variable, in the order of OsmpPort::value_references.
constexpr std::array<std::string_view, 3> kRoles {"base.lo", "base.hi", "size"};
constexpr std::size_t kBaseLo = 0;
constexpr std::size_t kBaseHi = 1;
constexpr std::size_t kSize = 2;

/// Name suffixes of OSMP variables, longest first, so that "InConfigRequest" is not taken for "In".
enum class NameSuffix : std::uint8_t { kInConfigRequest, kInConfig, kInit, kIn, kOut };
constexpr std::array<std::pair<std::string_view, NameSuffix>, 5> kNameSuffixes {{
    {"InConfigRequest", NameSuffix::kInConfigRequest},
    {"InConfig", NameSuffix::kInConfig},
    {"Init", NameSuffix::kInit},
    {"In", NameSuffix::kIn},
    {"Out", NameSuffix::kOut},
}};

/// What a configuration request's name has more than its configuration's ("...InConfigRequest[1]" and "...InConfig[1]").
constexpr std::string_view kRequestSuffix = "Request";

const std::string kAnnotationHint = "Correct the net.pmsf.osmp annotations in the FMU's modelDescription.xml, or ask the FMU's supplier to do so.";

// The variables of one binary variable, collected by name.
struct Group {
    std::string name;
    std::array<const Variable*, 3> parts {};
    bool has_annotation = false;
    bool has_duplicate = false;
};

// Message and direction encoded in an OSMP name.
struct OsmpName {
    std::string message_type;
    NameSuffix suffix = NameSuffix::kIn;
};

bool EndsWith(const std::string_view text, const std::string_view suffix) { return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix; }

bool StartsWith(const std::string_view text, const std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

std::string_view Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

bool EqualsIgnoringCase(const std::string_view lhs, const std::string_view rhs) {
    return lhs.size() == rhs.size() && std::equal(lhs.begin(), lhs.end(), rhs.begin(), [](const char a, const char b) {
               return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
           });
}

bool IsOsiMessage(const std::string_view name) { return std::find(kOsiMessages.begin(), kOsiMessages.end(), name) != kOsiMessages.end(); }

// The value of a MIME type parameter ("type" in "...; type=SensorView; ..."), if the MIME type is an OSI one.
std::optional<std::string> MimeParameter(const std::string_view mime_type, const std::string_view key) {
    std::size_t begin = mime_type.find(';');
    if (Trim(mime_type.substr(0, begin)) != kOsiMimeType) {
        return std::nullopt;
    }
    while (begin != std::string_view::npos) {
        const std::size_t end = mime_type.find(';', begin + 1);
        const std::string_view parameter = Trim(mime_type.substr(begin + 1, end == std::string_view::npos ? std::string_view::npos : end - begin - 1));
        const std::size_t equals = parameter.find('=');
        if (equals != std::string_view::npos && Trim(parameter.substr(0, equals)) == key) {
            return std::string(Trim(parameter.substr(equals + 1)));
        }
        begin = end;
    }
    return std::nullopt;
}

// The name without an array index: "OSMPSensorDataIn[2]" and "OSMPSensorDataIn2" give "OSMPSensorDataIn".
std::string_view WithoutIndex(std::string_view name) {
    if (!name.empty() && name.back() == ']') {
        const std::size_t open = name.rfind('[');
        if (open != std::string_view::npos) {
            return name.substr(0, open);
        }
    }
    while (!name.empty() && std::isdigit(static_cast<unsigned char>(name.back())) != 0) {
        name.remove_suffix(1);
    }
    return name;
}

std::optional<OsmpName> ParseOsmpName(const std::string_view port_name) {
    const std::string_view name = WithoutIndex(port_name);
    if (!StartsWith(name, kOsmpNamePrefix)) {
        return std::nullopt;
    }
    for (const auto& [suffix_text, suffix] : kNameSuffixes) {
        if (!EndsWith(name, suffix_text) || name.size() <= kOsmpNamePrefix.size() + suffix_text.size()) {
            continue;
        }
        const std::string_view message = name.substr(kOsmpNamePrefix.size(), name.size() - kOsmpNamePrefix.size() - suffix_text.size());
        if (!IsOsiMessage(message)) {
            continue;
        }
        const bool is_configuration = suffix == NameSuffix::kInConfig || suffix == NameSuffix::kInConfigRequest;
        if (is_configuration && message != "SensorView") {
            continue;
        }
        return OsmpName {is_configuration ? std::string(kSensorViewConfiguration) : std::string(message), suffix};
    }
    return std::nullopt;
}

// Group name and part index of a variable named "<name>.base.lo", "<name>.base.hi" or "<name>.size".
std::optional<std::pair<std::string, std::size_t>> SplitVariableName(const std::string_view variable_name) {
    for (std::size_t role = 0; role < kRoles.size(); ++role) {
        const std::string suffix = "." + std::string(kRoles.at(role));
        if (EndsWith(variable_name, suffix) && variable_name.size() > suffix.size()) {
            return std::make_pair(std::string(variable_name.substr(0, variable_name.size() - suffix.size())), role);
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> RoleIndex(const std::string_view role) {
    const auto index = static_cast<std::size_t>(std::distance(kRoles.begin(), std::find(kRoles.begin(), kRoles.end(), role)));
    if (index == kRoles.size()) {
        return std::nullopt;
    }
    return index;
}

class PortFinder {
   public:
    PortFinder(const ModelDescription& model_description, report::Reporter& reporter, std::string source)
        : model_description_(&model_description), reporter_(&reporter), source_(std::move(source)) {}

    std::vector<OsmpPort> Find() {
        for (const Variable& variable : model_description_->variables) {
            Collect(variable);
        }
        std::vector<OsmpPort> ports;
        for (const Group& group : groups_) {
            if (group.parts.at(kBaseLo) == nullptr && group.parts.at(kBaseHi) == nullptr && !group.has_annotation) {
                continue;  // e.g. a plain variable "vehicle.size"
            }
            if (auto port = MakePort(group)) {
                ports.push_back(std::move(*port));
            }
        }
        return ports;
    }

   private:
    void Report(const report::Severity severity, std::string message, std::string hint) {
        reporter_->Submit(report::Report {severity, source_, std::move(message), std::move(hint)});
    }

    // Assigns a variable to its group, by its name or else by its annotation.
    void Collect(const Variable& variable) {
        auto by_name = SplitVariableName(variable.name);
        if (variable.osmp) {
            const auto role = RoleIndex(variable.osmp->role);
            if (!role) {
                Report(report::Severity::kWarning, "The OSMP variable " + variable.name + " has the unknown role \"" + variable.osmp->role + "\" and is ignored.",
                       "Use base.lo, base.hi or size (FMI 2.0). " + kAnnotationHint);
                return;
            }
            if (!by_name && variable.osmp->name.empty()) {
                Report(report::Severity::kWarning, "The OSMP annotation of the variable " + variable.name + " names no binary variable; the variable is ignored.", kAnnotationHint);
                return;
            }
            if (!by_name) {
                Report(report::Severity::kWarning,
                       "The variable " + variable.name + " is annotated as " + variable.osmp->name + "." + variable.osmp->role +
                           ", but its name does not follow the OSMP convention; Vecosim uses the annotation.",
                       kAnnotationHint);
                by_name = std::make_pair(variable.osmp->name, *role);
            } else if (by_name && (by_name->first != variable.osmp->name || by_name->second != *role)) {
                Report(report::Severity::kWarning,
                       "The variable " + variable.name + " is annotated as " + variable.osmp->name + "." + variable.osmp->role + "; Vecosim uses the variable name.",
                       kAnnotationHint);
            }
        }
        if (!by_name) {
            return;
        }
        Group& group = GroupNamed(by_name->first);
        const Variable*& part = group.parts.at(by_name->second);
        group.has_duplicate = group.has_duplicate || part != nullptr;
        part = &variable;
        group.has_annotation = group.has_annotation || variable.osmp.has_value();
    }

    Group& GroupNamed(const std::string& name) {
        const auto [position, inserted] = group_index_.try_emplace(name, groups_.size());
        if (inserted) {
            groups_.push_back(Group {name, {}, false, false});
        }
        return groups_.at(position->second);
    }

    // Checks that the parts form a usable binary variable; reports an Error otherwise.
    bool IsComplete(const Group& group) {
        // Groups without an OSMP name or annotation may be ordinary variables, e.g. "gear.base.lo"; only an Info then.
        const report::Severity severity = (group.has_annotation || ParseOsmpName(group.name)) ? report::Severity::kError : report::Severity::kInfo;
        if (group.has_duplicate) {
            Report(severity, "The OSMP variable " + group.name + " has a part more than once and is ignored.", kAnnotationHint);
            return false;
        }
        for (std::size_t role = 0; role < kRoles.size(); ++role) {
            if (group.parts.at(role) == nullptr) {
                Report(severity, "The OSMP variable " + group.name + " lacks " + group.name + "." + std::string(kRoles.at(role)) + " and is ignored.",
                       "An OSMP binary variable consists of the Integer variables <name>.base.lo, <name>.base.hi and <name>.size. " + kAnnotationHint);
                return false;
            }
        }
        const auto is_valid_part = [&group](const Variable* part) { return part->type == VariableType::kInteger && part->causality == group.parts.at(kBaseLo)->causality; };
        if (!std::all_of(group.parts.begin(), group.parts.end(), is_valid_part)) {
            Report(severity, "The parts of the OSMP variable " + group.name + " are not all Integer variables of the same causality; it is ignored.", kAnnotationHint);
            return false;
        }
        return true;
    }

    static std::optional<std::string> AnnotatedMimeType(const Group& group) {
        for (const Variable* part : group.parts) {
            if (part->osmp && !part->osmp->mime_type.empty()) {
                return part->osmp->mime_type;
            }
        }
        return std::nullopt;
    }

    std::string MessageTypeOf(const Group& group, const std::optional<OsmpName>& osmp_name) {
        const auto mime_type = AnnotatedMimeType(group);
        const auto declared = mime_type ? MessageTypeOfMimeType(*mime_type) : std::nullopt;
        if (osmp_name) {
            if (declared && *declared != osmp_name->message_type) {
                Report(report::Severity::kWarning,
                       "The OSMP variable " + group.name + " declares the message type " + *declared + ", but its name stands for " + osmp_name->message_type + "; Vecosim uses " +
                           osmp_name->message_type + ".",
                       "Correct the mime-type of the net.pmsf.osmp annotation in the FMU's modelDescription.xml, or ask the FMU's supplier to do so.");
            }
            return osmp_name->message_type;
        }
        if (declared) {
            return *declared;
        }
        const std::string_view base_name = WithoutIndex(group.name);
        const auto similar = static_cast<std::size_t>(
            std::distance(kOsiMessages.begin(),
                          std::find_if(kOsiMessages.begin(), kOsiMessages.end(), [base_name](const std::string_view message) { return EqualsIgnoringCase(base_name, message); })));
        if (similar < kOsiMessages.size()) {
            return std::string(kOsiMessages.at(similar));
        }
        Report(report::Severity::kWarning, "The OSI message type of the OSMP variable " + group.name + " is unknown.",
               "Name the variable OSMP<Message>In or OSMP<Message>Out, or declare the type in the mime-type of its net.pmsf.osmp annotation.");
        return {};
    }

    std::optional<OsmpPortKind> KindOf(const Group& group, const std::optional<OsmpName>& osmp_name, const std::string& message_type) {
        const Causality causality = group.parts.at(kBaseLo)->causality;
        const auto suffix = osmp_name ? std::optional<NameSuffix>(osmp_name->suffix) : std::nullopt;
        switch (causality) {
            case Causality::kInput:
            case Causality::kOutput: {
                const bool is_input = causality == Causality::kInput;
                if ((is_input && suffix == NameSuffix::kOut) || (!is_input && suffix == NameSuffix::kIn)) {
                    Report(
                        report::Severity::kWarning,
                        "The OSMP variable " + group.name + " has the causality " + (is_input ? "input" : "output") + ", which contradicts its name; Vecosim uses the causality.",
                        kAnnotationHint);
                }
                return is_input ? OsmpPortKind::kInput : OsmpPortKind::kOutput;
            }
            case Causality::kCalculatedParameter:
                if (message_type == kSensorViewConfiguration) {
                    return OsmpPortKind::kConfigRequest;
                }
                break;
            case Causality::kParameter:
                if (message_type == kSensorViewConfiguration) {
                    return OsmpPortKind::kConfig;
                }
                if (message_type == kGroundTruth) {
                    return OsmpPortKind::kGroundTruthInit;
                }
                break;
            case Causality::kLocal:
            case Causality::kIndependent:
                break;
        }
        Report(report::Severity::kWarning, "The OSMP variable " + group.name + " has a causality that OSMP does not define for it; it is ignored.",
               "Inputs and outputs need the causality input or output; configuration variables need parameter or calculatedParameter (OSMP specification).");
        return std::nullopt;
    }

    std::optional<OsmpPort> MakePort(const Group& group) {
        if (!IsComplete(group)) {
            return std::nullopt;
        }
        const auto osmp_name = ParseOsmpName(group.name);
        std::string message_type = MessageTypeOf(group, osmp_name);
        const auto kind = KindOf(group, osmp_name, message_type);
        if (!kind) {
            return std::nullopt;
        }
        OsmpPort port;
        port.name = group.name;
        port.kind = *kind;
        port.message_type = std::move(message_type);
        const auto mime_type = AnnotatedMimeType(group);
        const auto mime_version = mime_type ? OsiVersionOfMimeType(*mime_type) : std::nullopt;
        if (mime_version) {
            port.osi_version = *mime_version;
        } else if (model_description_->osmp) {
            port.osi_version = model_description_->osmp->osi_version;
        }
        for (std::size_t role = 0; role < kRoles.size(); ++role) {
            port.value_references.at(role) = group.parts.at(role)->value_reference;
        }
        return port;
    }

    const ModelDescription* model_description_;
    report::Reporter* reporter_;
    std::string source_;
    std::vector<Group> groups_;
    std::map<std::string, std::size_t> group_index_;
};

}  // namespace

std::vector<OsmpPort> FindOsmpPorts(const ModelDescription& model_description, report::Reporter& reporter, const std::string& source) {
    return PortFinder(model_description, reporter, source).Find();
}

std::optional<std::string> MessageTypeOfMimeType(const std::string_view mime_type) {
    auto type = MimeParameter(mime_type, "type");
    if (type && type->empty()) {
        return std::nullopt;
    }
    return type;
}

std::optional<std::string> OsiVersionOfMimeType(const std::string_view mime_type) {
    auto version = MimeParameter(mime_type, "version");
    if (version && version->empty()) {
        return std::nullopt;
    }
    return version;
}

std::optional<osi::OsiMessageType> ToOsiMessageType(const std::string_view message_type) {
    const std::optional<osi::OsiMessageType> type = osi::MessageTypeFromName(message_type);
    if (!type || !osi::IsDisplayable(*type)) {
        return std::nullopt;
    }
    return type;
}

std::string ConfigurationPortOfRequest(const std::string_view request_port) {
    const std::string_view base = WithoutIndex(request_port);
    const std::string_view index = request_port.substr(base.size());
    const std::string_view config = EndsWith(base, kRequestSuffix) ? base.substr(0, base.size() - kRequestSuffix.size()) : base;
    return std::string(config) + std::string(index);
}

std::string RequestPortOfConfiguration(const std::string_view configuration_port) {
    const std::string_view base = WithoutIndex(configuration_port);
    const std::string_view index = configuration_port.substr(base.size());
    return std::string(base) + std::string(kRequestSuffix) + std::string(index);
}

std::vector<report::Report> CheckConfigurationPorts(const std::vector<OsmpPort>& ports, const std::string& source) {
    const auto has_port = [&ports](const std::string& name, const OsmpPortKind kind) {
        return std::any_of(ports.begin(), ports.end(), [&name, kind](const OsmpPort& port) { return port.kind == kind && port.name == name; });
    };
    std::vector<report::Report> reports;
    for (const OsmpPort& port : ports) {
        if (port.kind == OsmpPortKind::kConfigRequest) {
            const std::string config = ConfigurationPortOfRequest(port.name);
            if (!has_port(config, OsmpPortKind::kConfig)) {
                reports.push_back(report::Report {report::Severity::kWarning, source,
                                                  "The FMU requests a sensor view configuration with " + port.name + ", but has no " + config + ".",
                                                  "Without " + config + ", the requested configuration cannot be confirmed; the FMU may not run as intended."});
            }
        } else if (port.kind == OsmpPortKind::kConfig) {
            const std::string request = RequestPortOfConfiguration(port.name);
            if (!has_port(request, OsmpPortKind::kConfigRequest)) {
                reports.push_back(report::Report {report::Severity::kWarning, source,
                                                  "The FMU accepts a sensor view configuration with " + port.name + ", but has no " + request + ".",
                                                  "Vecosim sets a configuration only in reply to a request; " + port.name + " stays empty."});
            }
        }
    }
    return reports;
}

}  // namespace vecosim::fmi
