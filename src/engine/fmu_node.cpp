// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/fmu_node.h"

#include <cstdint>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

#include "cosim/cosim_error.h"
#include "engine/crash_handler.h"
#include "fmi/osmp_configuration.h"
#include "fmi/osmp_exchange.h"

namespace vecosim::engine {

namespace {

std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

// Whether a value of the parameter's alternative can be set to a variable of the type.
bool Matches(const cosim::ParameterValue& parameter, const fmi::VariableType type) {
    return std::visit(
        [type](const auto& value) {
            using Value = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Value, double>) {
                return type == fmi::VariableType::kReal;
            } else if constexpr (std::is_same_v<Value, std::int32_t>) {
                return type == fmi::VariableType::kInteger || type == fmi::VariableType::kEnumeration;
            } else if constexpr (std::is_same_v<Value, bool>) {
                return type == fmi::VariableType::kBoolean;
            } else {
                return type == fmi::VariableType::kString;
            }
        },
        parameter.value);
}

std::string TypeName(const fmi::VariableType type) {
    switch (type) {
        case fmi::VariableType::kReal:
            return "Real";
        case fmi::VariableType::kInteger:
            return "Integer";
        case fmi::VariableType::kBoolean:
            return "Boolean";
        case fmi::VariableType::kString:
            return "String";
        case fmi::VariableType::kEnumeration:
            return "Enumeration";
    }
    return "unknown";
}

bool IsSettable(const fmi::Variable& variable) {
    return (variable.causality == fmi::Causality::kParameter || variable.causality == fmi::Causality::kInput) && variable.variability != fmi::Variability::kConstant;
}

cosim::PortDescriptor Describe(const fmi::OsmpPort& port) { return cosim::PortDescriptor {port.name, port.message_type}; }

}  // namespace

std::vector<report::Report> CheckParameters(const fmi::ModelDescription& model_description, const std::vector<cosim::ParameterValue>& parameters, const std::string& node) {
    std::vector<report::Report> problems;
    for (const cosim::ParameterValue& parameter : parameters) {
        const fmi::Variable* variable = fmi::FindVariable(model_description, parameter.name);
        if (variable == nullptr) {
            problems.push_back(report::Report {report::Severity::kError, node, "The FMU has no variable " + Quoted(parameter.name) + " to set.",
                                               "Remove the parameter from the system, or correct its name to one of the FMU's parameters."});
        } else if (!IsSettable(*variable)) {
            problems.push_back(report::Report {report::Severity::kError, node,
                                               "The variable " + Quoted(parameter.name) + " of the FMU cannot be set: it is not a parameter or input.",
                                               "Remove the parameter from the system."});
        } else if (!Matches(parameter, variable->type)) {
            problems.push_back(report::Report {report::Severity::kError, node,
                                               "The value of " + Quoted(parameter.name) + " does not match the type " + TypeName(variable->type) + " of the FMU's variable.",
                                               "Give the parameter a value of type " + TypeName(variable->type) + "."});
        }
    }
    return problems;
}

FmuNode::FmuNode(FmuNodeParts parts, report::Reporter& reporter)
    : name_(std::move(parts.name)),
      fmu_(std::move(parts.fmu)),
      ports_(std::move(parts.ports)),
      parameters_(std::move(parts.parameters)),
      period_(parts.period),
      debug_logging_(parts.debug_logging),
      exclude_from_parallel_(parts.exclude_from_parallel),
      reporter_(&reporter) {
    if (!fmu_) {
        throw std::invalid_argument("An FMU node needs an FMU.");
    }
    for (std::size_t port = 0; port < ports_.size(); ++port) {
        if (ports_[port].kind == fmi::OsmpPortKind::kInput) {
            input_ports_.push_back(port);
        } else if (ports_[port].kind == fmi::OsmpPortKind::kOutput) {
            output_ports_.push_back(port);
        }
    }
}

std::vector<cosim::PortDescriptor> FmuNode::Inputs() const {
    std::vector<cosim::PortDescriptor> inputs;
    inputs.reserve(input_ports_.size());
    for (const std::size_t port : input_ports_) {
        inputs.push_back(Describe(ports_[port]));
    }
    return inputs;
}

std::vector<cosim::PortDescriptor> FmuNode::Outputs() const {
    std::vector<cosim::PortDescriptor> outputs;
    outputs.reserve(output_ports_.size());
    for (const std::size_t port : output_ports_) {
        outputs.push_back(Describe(ports_[port]));
    }
    return outputs;
}

// Runs FMU calls under a crash context and turns FMU errors into runtime errors with the FMU's report.
template <typename Call>
auto FmuNode::Guarded(const std::string& function, Call&& call) {
    const CrashScope scope(name_ + ": " + function);
    try {
        return std::forward<Call>(call)();
    } catch (const fmi::FmuError& error) {
        throw cosim::RuntimeError(error.Report());
    }
}

void FmuNode::Initialize(const cosim::InitContext& context) {
    start_time_ = context.start_time;
    Guarded("fmi2Instantiate", [&] { fmu_->Instantiate(debug_logging_); });
    ApplyParameters();
    const std::optional<double> stop_time = context.stop_time ? std::optional<double>(context.stop_time->ToDouble()) : std::nullopt;
    Guarded("fmi2SetupExperiment", [&] { fmu_->SetupExperiment(context.start_time.ToDouble(), stop_time); });
    Guarded("fmi2EnterInitializationMode", [&] { fmu_->EnterInitializationMode(); });
    configurations_ = Guarded("the sensor view configuration", [&] { return fmi::ConfigureSensorViews(*fmu_, ports_, start_time_, *reporter_); });
}

std::vector<cosim::OsiBufferPtr> FmuNode::FinishInitialization(const std::vector<cosim::OsiBufferPtr>& inputs) {
    WriteInputs(inputs);
    Guarded("fmi2ExitInitializationMode", [&] { fmu_->ExitInitializationMode(); });
    configurations_.clear();
    return ReadOutputs(start_time_);
}

cosim::StepOutcome FmuNode::Step(const std::vector<cosim::OsiBufferPtr>& inputs, const cosim::Rational& time, const cosim::Rational& step_size) {
    WriteInputs(inputs);
    const fmi::StepResult result = Guarded("fmi2DoStep at t = " + cosim::FormatSeconds(time), [&] { return fmu_->DoStep(time.ToDouble(), step_size.ToDouble()); });
    cosim::StepOutcome outcome;
    switch (result) {
        case fmi::StepResult::kOk:
            outcome.status = cosim::StepStatus::kOk;
            break;
        case fmi::StepResult::kWarning:
            outcome.status = cosim::StepStatus::kWarning;
            break;
        case fmi::StepResult::kFinished:
            outcome.status = cosim::StepStatus::kFinished;
            break;
        case fmi::StepResult::kError:
            outcome.status = cosim::StepStatus::kError;
            return outcome;
        case fmi::StepResult::kFatal:
            outcome.status = cosim::StepStatus::kFatal;
            return outcome;
    }
    outcome.outputs = ReadOutputs(time + step_size);
    return outcome;
}

void FmuNode::Shutdown() noexcept {
    if (!fmu_) {
        return;
    }
    try {
        const CrashScope scope(name_ + ": fmi2Terminate and fmi2FreeInstance");
        fmu_->Shutdown();
        // Unloads the library and removes the unpacked folder.
        fmu_.reset();
    } catch (...) {
        // Only the context's allocation can throw; Fmu::Shutdown() itself does not.
        fmu_.reset();
    }
}

void FmuNode::ApplyParameters() {
    for (const cosim::ParameterValue& parameter : parameters_) {
        const fmi::Variable* variable = fmi::FindVariable(fmu_->Description(), parameter.name);
        if (variable == nullptr) {
            throw cosim::RuntimeError(
                report::Report {report::Severity::kError, name_, "The FMU has no variable " + Quoted(parameter.name) + ".", "Remove the parameter from the system."});
        }
        const std::vector<fmi::ValueReference> reference {variable->value_reference};
        Guarded("setting the parameter " + parameter.name, [&] {
            std::visit(
                [&](const auto& value) {
                    using Value = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Value, double>) {
                        fmu_->SetReal(reference, {value});
                    } else if constexpr (std::is_same_v<Value, std::int32_t>) {
                        fmu_->SetInteger(reference, {value});
                    } else if constexpr (std::is_same_v<Value, bool>) {
                        fmu_->SetBoolean(reference, {value});
                    } else {
                        fmu_->SetString(reference, {value});
                    }
                },
                parameter.value);
        });
    }
}

void FmuNode::WriteInputs(const std::vector<cosim::OsiBufferPtr>& inputs) {
    if (inputs.size() != input_ports_.size()) {
        throw std::logic_error("The node " + name_ + " received " + std::to_string(inputs.size()) + " inputs instead of " + std::to_string(input_ports_.size()) + ".");
    }
    Guarded("fmi2SetInteger (OSMP inputs)", [&] {
        for (std::size_t input = 0; input < inputs.size(); ++input) {
            fmi::WriteOsmpInput(*fmu_, ports_[input_ports_[input]], inputs[input]);
        }
    });
}

std::vector<cosim::OsiBufferPtr> FmuNode::ReadOutputs(const cosim::Rational& time) {
    return Guarded("fmi2GetInteger (OSMP outputs)", [&] {
        std::vector<cosim::OsiBufferPtr> outputs;
        outputs.reserve(output_ports_.size());
        for (const std::size_t port : output_ports_) {
            outputs.push_back(fmi::ReadOsmpOutput(*fmu_, ports_[port], time));
        }
        return outputs;
    });
}

}  // namespace vecosim::engine
