// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmi2_fmu.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iomanip>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "fmi/known_fmus.h"
#include "fmi/load_error.h"
#include "report/reporter.h"

namespace vecosim::fmi {
namespace {

static_assert(std::is_same_v<fmi2ValueReference, ValueReference>, "FMI value references must match ValueReference");
static_assert(std::is_same_v<fmi2Integer, std::int32_t>, "fmi2Integer must be a 32-bit integer");

constexpr std::string_view kInternalErrorHint = "This is an internal error of Vecosim; please report it.";
constexpr std::string_view kSeeMessagesHint = "See the FMU's messages above; check the FMU's parameters and inputs.";
constexpr std::string_view kFatalHint = "The FMU failed irreparably and is not called again; it stays loaded until Vecosim exits. See the FMU's messages above.";
constexpr int kTimePrecision = 10;

/// An instance after fmi2Fatal: kept alive (and its library loaded) until the process ends, reachable for leak checkers.
struct AbandonedInstance {
    std::optional<FmuArchive> archive;  // kept, so the FMU's files stay available (and a loaded DLL is not deleted)
    std::unique_ptr<Fmi2CallbackContext> callbacks;
    void* library = nullptr;
    fmi2Component component = nullptr;
};

std::mutex& AbandonedInstancesMutex() {
    static std::mutex mutex;
    return mutex;
}

std::vector<AbandonedInstance>& AbandonedInstances() {
    // Intentionally never destroyed: the instances must stay valid while any code of their FMU might still run.
    static auto* instances = new std::vector<AbandonedInstance>();
    return *instances;
}

template <typename Function>
void Resolve(const SharedLibrary& library, const char* name, Function*& function, std::vector<std::string>* missing) {
    function = reinterpret_cast<Function*>(library.Symbol(name));
    if (function == nullptr && missing != nullptr) {
        missing->emplace_back(name);
    }
}

std::string FormatTime(const double time) {
    std::ostringstream stream;
    stream << std::setprecision(kTimePrecision) << time << " s";
    return stream.str();
}

std::string Join(const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) {
        text += (text.empty() ? "" : ", ") + name;
    }
    return text;
}

}  // namespace

Fmi2Functions ResolveFmi2Functions(const SharedLibrary& library, const std::string& source) {
    Fmi2Functions functions;
    std::vector<std::string> missing;
    Resolve(library, "fmi2GetVersion", functions.get_version, &missing);
    Resolve(library, "fmi2SetDebugLogging", functions.set_debug_logging, &missing);
    Resolve(library, "fmi2Instantiate", functions.instantiate, &missing);
    Resolve(library, "fmi2FreeInstance", functions.free_instance, &missing);
    Resolve(library, "fmi2SetupExperiment", functions.setup_experiment, &missing);
    Resolve(library, "fmi2EnterInitializationMode", functions.enter_initialization_mode, &missing);
    Resolve(library, "fmi2ExitInitializationMode", functions.exit_initialization_mode, &missing);
    Resolve(library, "fmi2Terminate", functions.terminate, &missing);
    Resolve(library, "fmi2GetReal", functions.get_real, &missing);
    Resolve(library, "fmi2GetInteger", functions.get_integer, &missing);
    Resolve(library, "fmi2GetBoolean", functions.get_boolean, &missing);
    Resolve(library, "fmi2GetString", functions.get_string, &missing);
    Resolve(library, "fmi2SetReal", functions.set_real, &missing);
    Resolve(library, "fmi2SetInteger", functions.set_integer, &missing);
    Resolve(library, "fmi2SetBoolean", functions.set_boolean, &missing);
    Resolve(library, "fmi2SetString", functions.set_string, &missing);
    Resolve(library, "fmi2DoStep", functions.do_step, &missing);
    Resolve(library, "fmi2GetBooleanStatus", functions.get_boolean_status, &missing);
    Resolve(library, "fmi2CancelStep", functions.cancel_step, nullptr);
    if (!missing.empty()) {
        ThrowLoadError(source, "The FMU's binary " + library.Path().filename().u8string() + " lacks required FMI 2.0 functions: " + Join(missing) + ".",
                       "The binary is incomplete or exports its functions with a prefix; ask the FMU's supplier for an FMI 2.0 Co-Simulation FMU that "
                       "exports all functions without prefix.");
    }
    return functions;
}

Fmi2Fmu::Fmi2Fmu(const Fmi2Functions& functions, ModelDescription model_description, std::string instance_name, std::string resource_location, report::Reporter& reporter,
                 std::optional<SharedLibrary> library, std::optional<FmuArchive> archive)
    : archive_(std::move(archive)),
      library_(std::move(library)),
      functions_(functions),
      model_description_(std::move(model_description)),
      instance_name_(std::move(instance_name)),
      resource_location_(std::move(resource_location)),
      reporter_(&reporter),
      callbacks_(std::make_unique<Fmi2CallbackContext>(instance_name_, model_description_, reporter)) {}

Fmi2Fmu::~Fmi2Fmu() { Shutdown(); }

std::string_view Fmi2Fmu::StateName(const State state) {
    switch (state) {
        case State::kLoaded:
            return "not instantiated";
        case State::kInstantiated:
            return "instantiated";
        case State::kInitializationMode:
            return "in initialization mode";
        case State::kStepping:
            return "initialized";
        case State::kStepFailed:
            return "stopped after fmi2Discard";
        case State::kTerminated:
            return "terminated";
        case State::kError:
            return "failed";
        case State::kFatal:
            return "failed fatally";
        case State::kFreed:
            return "freed";
    }
    return "in an unknown state";
}

FmuError Fmi2Fmu::Failure(std::string message, std::string hint) const {
    return FmuError(report::Report {report::Severity::kError, instance_name_, std::move(message), std::move(hint)});
}

void Fmi2Fmu::ReportWarning(const std::string_view message, const std::string_view hint) const noexcept {
    try {
        reporter_->Submit(report::Report {report::Severity::kWarning, instance_name_, std::string(message), std::string(hint)});
    } catch (...) {
        // A report that cannot be submitted (no memory) is dropped; the callers must not throw.
        static_cast<void>(0);
    }
}

void Fmi2Fmu::Expect(const std::initializer_list<State> allowed, const std::string_view function) const {
    if (std::find(allowed.begin(), allowed.end(), state_) == allowed.end()) {
        throw Failure("Internal error: " + std::string(function) + " called while the FMU is " + std::string(StateName(state_)) + ".", std::string(kInternalErrorHint));
    }
    if (state_ != State::kLoaded && std::this_thread::get_id() != thread_) {
        throw Failure("Internal error: " + std::string(function) + " called from another thread than fmi2Instantiate.", std::string(kInternalErrorHint));
    }
}

void Fmi2Fmu::ExpectSameSize(const std::size_t references, const std::size_t values, const std::string_view function) const {
    if (references != values) {
        throw Failure("Internal error: " + std::string(function) + " with " + std::to_string(references) + " references and " + std::to_string(values) + " values.",
                      std::string(kInternalErrorHint));
    }
}

void Fmi2Fmu::Check(const fmi2Status status, const std::string_view function) {
    switch (status) {
        case fmi2OK:
            return;
        case fmi2Warning:
            ReportWarning(std::string(function) + " returned fmi2Warning.", "See the FMU's messages above.");
            return;
        case fmi2Fatal:
            Abandon();
            throw Failure(std::string(function) + " returned fmi2Fatal.", std::string(kFatalHint));
        default:
            state_ = State::kError;
            throw Failure(std::string(function) + " returned " + std::string(StatusName(status)) + ".", std::string(kSeeMessagesHint));
    }
}

void Fmi2Fmu::Abandon() noexcept {
    callbacks_->Detach();
    void* const library = library_ ? library_->Release() : nullptr;
    try {
        const std::lock_guard lock(AbandonedInstancesMutex());
        std::vector<AbandonedInstance>& instances = AbandonedInstances();
        // Reserving first makes the push_back below non-throwing, so nothing is moved out before it can fail.
        instances.reserve(instances.size() + 1);
        instances.push_back(AbandonedInstance {std::move(archive_), std::move(callbacks_), library, component_});
    } catch (...) {
        // Without memory for the list, the callbacks are leaked instead: they must outlive the instance. The archive
        // is removed with the FMU then.
        Fmi2CallbackContext* const leaked = callbacks_.release();
        static_cast<void>(leaked);
    }
    component_ = nullptr;
    state_ = State::kFatal;
}

void Fmi2Fmu::Instantiate(const bool logging_on) {
    Expect({State::kLoaded}, "fmi2Instantiate");
    thread_ = std::this_thread::get_id();
    component_ = functions_.instantiate(instance_name_.c_str(), fmi2CoSimulation, model_description_.guid.c_str(), resource_location_.c_str(), callbacks_->Callbacks(), fmi2False,
                                        logging_on ? fmi2True : fmi2False);
    if (component_ == nullptr) {
        // The state stays kLoaded: there is no instance to free. Another attempt is possible but not expected.
        throw Failure("fmi2Instantiate failed.",
                      "See the FMU's messages above. Typical causes are a binary that does not belong to the model description (wrong GUID) or missing resources.");
    }
    state_ = State::kInstantiated;
}

void Fmi2Fmu::SetDebugLogging(const bool logging_on, const std::vector<std::string>& categories) {
    Expect({State::kInstantiated, State::kInitializationMode, State::kStepping, State::kStepFailed, State::kTerminated, State::kError}, "fmi2SetDebugLogging");
    std::vector<fmi2String> names;
    names.reserve(categories.size());
    std::transform(categories.begin(), categories.end(), std::back_inserter(names), [](const std::string& category) { return category.c_str(); });
    Check(functions_.set_debug_logging(component_, logging_on ? fmi2True : fmi2False, names.size(), names.data()), "fmi2SetDebugLogging");
}

void Fmi2Fmu::SetupExperiment(const double start_time, const std::optional<double> stop_time) {
    Expect({State::kInstantiated}, "fmi2SetupExperiment");
    if (experiment_set_up_) {
        throw Failure("Internal error: fmi2SetupExperiment called twice.", std::string(kInternalErrorHint));
    }
    Check(functions_.setup_experiment(component_, fmi2False, 0.0, start_time, stop_time ? fmi2True : fmi2False, stop_time.value_or(0.0)), "fmi2SetupExperiment");
    experiment_set_up_ = true;
}

void Fmi2Fmu::EnterInitializationMode() {
    Expect({State::kInstantiated}, "fmi2EnterInitializationMode");
    if (!experiment_set_up_) {
        throw Failure("Internal error: fmi2EnterInitializationMode called before fmi2SetupExperiment.", std::string(kInternalErrorHint));
    }
    Check(functions_.enter_initialization_mode(component_), "fmi2EnterInitializationMode");
    state_ = State::kInitializationMode;
}

void Fmi2Fmu::ExitInitializationMode() {
    Expect({State::kInitializationMode}, "fmi2ExitInitializationMode");
    Check(functions_.exit_initialization_mode(component_), "fmi2ExitInitializationMode");
    state_ = State::kStepping;
}

StepResult Fmi2Fmu::DoStep(const double current_time, const double step_size) {
    Expect({State::kStepping}, "fmi2DoStep");
    const fmi2Status status = functions_.do_step(component_, current_time, step_size, fmi2True);
    const auto submit_error = [this, current_time](const std::string& what, std::string_view hint) {
        reporter_->Submit(report::Report {report::Severity::kError, instance_name_, "fmi2DoStep at t = " + FormatTime(current_time) + " " + what, std::string(hint)});
    };
    // A known FMU may fail for a reason it does not report, e.g. the bundled lidar without a GPU.
    const auto failure_hint = [this](const std::string_view hint) {
        const std::string_view known_hint = KnownStepErrorHint(RecognizeFmu(model_description_));
        return known_hint.empty() ? std::string(hint) : std::string(known_hint) + " " + std::string(hint);
    };
    switch (status) {
        case fmi2OK:
            return StepResult::kOk;
        case fmi2Warning:
            // Without the time, so that repeated warnings are counted instead of listed.
            ReportWarning("fmi2DoStep returned fmi2Warning.", "See the FMU's messages above.");
            return StepResult::kWarning;
        case fmi2Discard:
            return HandleDiscard(current_time);
        case fmi2Fatal:
            Abandon();
            submit_error("returned fmi2Fatal.", failure_hint(kFatalHint));
            return StepResult::kFatal;
        case fmi2Pending:
            // stepFinished is null, so the FMU must not run the step asynchronously.
            if (functions_.cancel_step != nullptr) {
                static_cast<void>(functions_.cancel_step(component_));
            }
            state_ = State::kError;
            submit_error("returned fmi2Pending, but Vecosim does not run steps asynchronously.", "The FMU does not follow the FMI standard; report it to its supplier.");
            return StepResult::kError;
        case fmi2Error:
        default:
            state_ = State::kError;
            submit_error("returned " + std::string(StatusName(status)) + ".", failure_hint(kSeeMessagesHint));
            return StepResult::kError;
    }
}

StepResult Fmi2Fmu::HandleDiscard(const double current_time) {
    state_ = State::kStepFailed;
    fmi2Boolean terminated = fmi2False;
    const fmi2Status status = functions_.get_boolean_status(component_, fmi2Terminated, &terminated);
    if (status == fmi2Fatal) {
        Abandon();
        reporter_->Submit(report::Report {report::Severity::kError, instance_name_, "fmi2GetBooleanStatus(fmi2Terminated) returned fmi2Fatal.", std::string(kFatalHint)});
        return StepResult::kFatal;
    }
    if (status != fmi2OK && status != fmi2Warning) {
        // as in other co-simulation masters, an FMU whose status cannot be queried counts as finished. After
        // fmi2Error only fmi2FreeInstance is allowed, so Terminate() is refused and Shutdown() only frees.
        if (status == fmi2Error) {
            state_ = State::kError;
        }
        ReportWarning("fmi2DoStep returned fmi2Discard and fmi2GetBooleanStatus(fmi2Terminated) returned " + std::string(StatusName(status)) + "; the FMU is treated as finished.",
                      "The FMU does not report whether it has finished; see its messages above.");
        return StepResult::kFinished;
    }
    if (terminated != fmi2False) {
        return StepResult::kFinished;
    }
    reporter_->Submit(report::Report {report::Severity::kError, instance_name_, "fmi2DoStep at t = " + FormatTime(current_time) + " returned fmi2Discard without finishing.",
                                      "Vecosim does not repeat steps with a smaller step size; check the FMU's step size and its messages above."});
    return StepResult::kError;
}

void Fmi2Fmu::Terminate() {
    Expect({State::kStepping, State::kStepFailed}, "fmi2Terminate");
    Check(functions_.terminate(component_), "fmi2Terminate");
    state_ = State::kTerminated;
}

void Fmi2Fmu::Shutdown() noexcept {
    if (state_ == State::kLoaded || state_ == State::kFatal || state_ == State::kFreed) {
        return;
    }
    if (std::this_thread::get_id() != thread_) {
        ReportWarning("The FMU is freed from another thread than the one that instantiated it.", kInternalErrorHint);
    }
    if (state_ == State::kStepping || state_ == State::kStepFailed) {
        const fmi2Status status = functions_.terminate(component_);
        if (status == fmi2Fatal) {
            Abandon();
            ReportWarning("fmi2Terminate returned fmi2Fatal while shutting down.", kFatalHint);
            return;
        }
        if (status != fmi2OK) {
            try {
                ReportWarning("fmi2Terminate returned " + std::string(StatusName(status)) + " while shutting down.", "See the FMU's messages above.");
            } catch (...) {
                // Building the message failed (no memory); freeing the instance matters more.
                static_cast<void>(0);
            }
        }
    }
    functions_.free_instance(component_);
    component_ = nullptr;
    state_ = State::kFreed;
}

std::vector<double> Fmi2Fmu::GetReal(const std::vector<ValueReference>& references) {
    Expect({State::kInitializationMode, State::kStepping, State::kStepFailed, State::kTerminated, State::kError}, "fmi2GetReal");
    std::vector<double> values(references.size());
    if (!references.empty()) {
        Check(functions_.get_real(component_, references.data(), references.size(), values.data()), "fmi2GetReal");
    }
    return values;
}

std::vector<std::int32_t> Fmi2Fmu::GetInteger(const std::vector<ValueReference>& references) {
    Expect({State::kInitializationMode, State::kStepping, State::kStepFailed, State::kTerminated, State::kError}, "fmi2GetInteger");
    std::vector<std::int32_t> values(references.size());
    if (!references.empty()) {
        Check(functions_.get_integer(component_, references.data(), references.size(), values.data()), "fmi2GetInteger");
    }
    return values;
}

std::vector<bool> Fmi2Fmu::GetBoolean(const std::vector<ValueReference>& references) {
    Expect({State::kInitializationMode, State::kStepping, State::kStepFailed, State::kTerminated, State::kError}, "fmi2GetBoolean");
    std::vector<fmi2Boolean> values(references.size(), fmi2False);
    if (!references.empty()) {
        Check(functions_.get_boolean(component_, references.data(), references.size(), values.data()), "fmi2GetBoolean");
    }
    std::vector<bool> result;
    result.reserve(values.size());
    std::transform(values.begin(), values.end(), std::back_inserter(result), [](const fmi2Boolean value) { return value != fmi2False; });
    return result;
}

std::vector<std::string> Fmi2Fmu::GetString(const std::vector<ValueReference>& references) {
    Expect({State::kInitializationMode, State::kStepping, State::kStepFailed, State::kTerminated, State::kError}, "fmi2GetString");
    std::vector<fmi2String> values(references.size(), nullptr);
    if (!references.empty()) {
        Check(functions_.get_string(component_, references.data(), references.size(), values.data()), "fmi2GetString");
    }
    // The FMU's strings are only valid until its next call: copy them now.
    std::vector<std::string> result;
    result.reserve(values.size());
    std::transform(values.begin(), values.end(), std::back_inserter(result), [](const fmi2String value) { return value != nullptr ? std::string(value) : std::string(); });
    return result;
}

void Fmi2Fmu::SetReal(const std::vector<ValueReference>& references, const std::vector<double>& values) {
    Expect({State::kInstantiated, State::kInitializationMode, State::kStepping}, "fmi2SetReal");
    ExpectSameSize(references.size(), values.size(), "fmi2SetReal");
    if (!references.empty()) {
        Check(functions_.set_real(component_, references.data(), references.size(), values.data()), "fmi2SetReal");
    }
}

void Fmi2Fmu::SetInteger(const std::vector<ValueReference>& references, const std::vector<std::int32_t>& values) {
    Expect({State::kInstantiated, State::kInitializationMode, State::kStepping}, "fmi2SetInteger");
    ExpectSameSize(references.size(), values.size(), "fmi2SetInteger");
    if (!references.empty()) {
        Check(functions_.set_integer(component_, references.data(), references.size(), values.data()), "fmi2SetInteger");
    }
}

void Fmi2Fmu::SetBoolean(const std::vector<ValueReference>& references, const std::vector<bool>& values) {
    Expect({State::kInstantiated, State::kInitializationMode, State::kStepping}, "fmi2SetBoolean");
    ExpectSameSize(references.size(), values.size(), "fmi2SetBoolean");
    std::vector<fmi2Boolean> converted;
    converted.reserve(values.size());
    std::transform(values.begin(), values.end(), std::back_inserter(converted), [](const bool value) { return value ? fmi2True : fmi2False; });
    if (!references.empty()) {
        Check(functions_.set_boolean(component_, references.data(), references.size(), converted.data()), "fmi2SetBoolean");
    }
}

void Fmi2Fmu::SetString(const std::vector<ValueReference>& references, const std::vector<std::string>& values) {
    Expect({State::kInstantiated, State::kInitializationMode, State::kStepping}, "fmi2SetString");
    ExpectSameSize(references.size(), values.size(), "fmi2SetString");
    std::vector<fmi2String> converted;
    converted.reserve(values.size());
    std::transform(values.begin(), values.end(), std::back_inserter(converted), [](const std::string& value) { return value.c_str(); });
    if (!references.empty()) {
        Check(functions_.set_string(component_, references.data(), references.size(), converted.data()), "fmi2SetString");
    }
}

}  // namespace vecosim::fmi
