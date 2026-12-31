// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Vecosim test FMU (FMI 2.0 Co-Simulation): steps without a model and fails, finishes, warns, logs and crashes on
// request, as set by its parameters (see modelDescription.xml.in). It covers what the Modelica Reference FMUs cannot:
// fmi2Fatal, fmi2Discard with and without fmi2Terminated, a failing status query, log messages in every step,
// calls from a wrong thread, a crash inside fmi2DoStep and a hang inside it. With
// VECOSIM_TEST_FMU_WITHOUT_DO_STEP, fmi2DoStep is left out (missing symbol).
//
// With one of the role definitions, the FMU also has OSMP ports for the engine tests:
// - VECOSIM_TEST_FMU_SOURCE (TestSource): SensorView output; timestamp = end of the step, sensor_id = step counter.
// - VECOSIM_TEST_FMU_SENSOR (TestSensor): SensorView input with the configuration handshake, SensorData output;
//   timestamp = end of the step, sensor_view[0] = the input it received in this step (none if the input was empty),
//   so hold-last-value and the execution order can be read back from its trace.
// - VECOSIM_TEST_FMU_TRAFFIC (TestTraffic): SensorView input, TrafficUpdate output with timestamp = end of the step.
// - VECOSIM_TEST_FMU_LOOP_SOURCE (TestLoopSource): TrafficUpdate input, SensorView output like TestSource, whose
//   global_ground_truth.timestamp is the timestamp of the TrafficUpdate it received; with TestTraffic it closes a loop.
// The messages are encoded by hand in the protobuf wire format, so that the FMU needs neither OSI nor protobuf and runs
// next to any protobuf library of the engine.
//
// The FMI 2 C API passes the instance as an opaque pointer, so the instance is released into and taken back from C code.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "fmi2Functions.h"

namespace {

constexpr const char* kGuid = "{8c4e810f-3df3-4a00-8276-176fa3c9f0a1}";
constexpr double kTimeTolerance = 1e-9;

// Value references of the Real variables.
constexpr fmi2ValueReference kFinishAt = 0;
constexpr fmi2ValueReference kErrorAt = 1;
constexpr fmi2ValueReference kFatalAt = 2;
constexpr fmi2ValueReference kWarningAt = 3;
constexpr fmi2ValueReference kDiscardAt = 4;
constexpr fmi2ValueReference kEndTime = 5;
constexpr fmi2ValueReference kCrashAt = 6;
constexpr fmi2ValueReference kHangAt = 7;
constexpr std::size_t kRealCount = 8;
// Value references of the Boolean variables.
constexpr fmi2ValueReference kLogEveryStep = 0;
constexpr fmi2ValueReference kTerminatedStatusFails = 1;
constexpr fmi2ValueReference kCheckThread = 2;
constexpr fmi2ValueReference kFailInitialization = 3;
constexpr std::size_t kBooleanCount = 4;
// Value references of the Integer and String variables.
constexpr fmi2ValueReference kSteps = 0;
constexpr fmi2ValueReference kLabel = 0;
// The OSMP ports: three Integer variables each (base.lo, base.hi, size), starting at this value reference.
constexpr fmi2ValueReference kFirstPortReference = 100;
constexpr std::size_t kPartsPerPort = 3;
constexpr std::size_t kLo = 0;
constexpr std::size_t kHi = 1;
constexpr std::size_t kSize = 2;

enum class PortKind : std::uint8_t { kInput, kOutput, kConfigRequest, kConfig };
enum class Role : std::uint8_t { kNone, kSource, kSensor, kTraffic, kLoopSource };

// Must match the PORTS of the FMU in CMakeLists.txt, in the same order.
#if defined(VECOSIM_TEST_FMU_SOURCE)
constexpr Role kRole = Role::kSource;
constexpr std::array kPorts {PortKind::kOutput};
#elif defined(VECOSIM_TEST_FMU_SENSOR)
constexpr Role kRole = Role::kSensor;
constexpr std::array kPorts {PortKind::kInput, PortKind::kOutput, PortKind::kConfigRequest, PortKind::kConfig};
#elif defined(VECOSIM_TEST_FMU_TRAFFIC)
constexpr Role kRole = Role::kTraffic;
constexpr std::array kPorts {PortKind::kInput, PortKind::kOutput};
#elif defined(VECOSIM_TEST_FMU_LOOP_SOURCE)
constexpr Role kRole = Role::kLoopSource;
constexpr std::array kPorts {PortKind::kInput, PortKind::kOutput};
#else
constexpr Role kRole = Role::kNone;
constexpr std::array<PortKind, 0> kPorts {};
#endif
constexpr std::size_t kPortValueCount = kPorts.size() * kPartsPerPort;

// Protobuf wire format, as far as needed here.
constexpr std::uint32_t kWireVarint = 0;
constexpr std::uint32_t kWireFixed64 = 1;
constexpr std::uint32_t kWireLengthDelimited = 2;
constexpr std::uint32_t kWireFixed32 = 5;
constexpr unsigned kTagShift = 3;
constexpr std::uint32_t kWireMask = 7;
constexpr std::uint64_t kVarintPayload = 0x7F;
constexpr std::uint64_t kVarintContinuation = 0x80;
constexpr unsigned kVarintBits = 7;
constexpr std::size_t kFixed64Size = 8;
constexpr std::size_t kFixed32Size = 4;
// OSI field numbers (OSI 3.x).
constexpr std::uint32_t kVersionField = 1;    // every top-level message
constexpr std::uint32_t kTimestampField = 2;  // SensorView, SensorData, TrafficUpdate, GroundTruth
constexpr std::uint32_t kSensorViewSensorIdField = 3;
constexpr std::uint32_t kSensorViewGroundTruthField = 7;
constexpr std::uint32_t kSensorDataSensorViewField = 8;
constexpr std::uint32_t kConfigurationSensorIdField = 2;
constexpr std::uint32_t kConfigurationSensorId = 42;
constexpr std::uint64_t kOsiMajor = 3;
constexpr std::uint64_t kOsiMinor = 8;
constexpr double kNanosecondsPerSecond = 1e9;
constexpr std::int64_t kNanosecondsPerSecondInteger = 1'000'000'000;
constexpr unsigned kHalfAddressBits = 32;
constexpr std::uint64_t kLowHalfMask = 0xFFFFFFFFU;

void AppendVarint(std::string& out, std::uint64_t value) {
    while (value >= kVarintContinuation) {
        out += static_cast<char>((value & kVarintPayload) | kVarintContinuation);
        value >>= kVarintBits;
    }
    out += static_cast<char>(value);
}

void AppendVarintField(std::string& out, const std::uint32_t field, const std::uint64_t value) {
    AppendVarint(out, (static_cast<std::uint64_t>(field) << kTagShift) | kWireVarint);
    AppendVarint(out, value);
}

void AppendMessageField(std::string& out, const std::uint32_t field, const std::string_view message) {
    AppendVarint(out, (static_cast<std::uint64_t>(field) << kTagShift) | kWireLengthDelimited);
    AppendVarint(out, message.size());
    out += message;
}

// osi3::InterfaceVersion 3.8.0 (fields with value 0 are not written).
std::string Version() {
    std::string version;
    AppendVarintField(version, 1, kOsiMajor);
    AppendVarintField(version, 2, kOsiMinor);
    return version;
}

// osi3::Timestamp of a time in seconds.
std::string Timestamp(const double time) {
    auto nanoseconds = static_cast<std::int64_t>(std::llround(time * kNanosecondsPerSecond));
    std::string timestamp;
    AppendVarintField(timestamp, 1, static_cast<std::uint64_t>(nanoseconds / kNanosecondsPerSecondInteger));
    nanoseconds %= kNanosecondsPerSecondInteger;
    if (nanoseconds != 0) {
        AppendVarintField(timestamp, 2, static_cast<std::uint64_t>(nanoseconds));
    }
    return timestamp;
}

// osi3::Identifier.
std::string Identifier(const std::uint64_t value) {
    std::string identifier;
    AppendVarintField(identifier, 1, value);
    return identifier;
}

bool ReadVarint(std::string_view& data, std::uint64_t& value) {
    value = 0;
    for (unsigned shift = 0; !data.empty() && shift < 64; shift += kVarintBits) {
        const auto byte = static_cast<std::uint8_t>(data.front());
        data.remove_prefix(1);
        value |= (byte & kVarintPayload) << shift;
        if ((byte & kVarintContinuation) == 0) {
            return true;
        }
    }
    return false;
}

// The bytes of a length-delimited top-level field of a message; empty if it is missing or the message is malformed.
std::string_view FindMessageField(std::string_view data, const std::uint32_t wanted) {
    std::uint64_t tag = 0;
    while (!data.empty() && ReadVarint(data, tag)) {
        std::uint64_t value = 0;
        switch (static_cast<std::uint32_t>(tag & kWireMask)) {
            case kWireVarint:
                if (!ReadVarint(data, value)) {
                    return {};
                }
                break;
            case kWireFixed64:
                data.remove_prefix(std::min(data.size(), kFixed64Size));
                break;
            case kWireFixed32:
                data.remove_prefix(std::min(data.size(), kFixed32Size));
                break;
            case kWireLengthDelimited:
                if (!ReadVarint(data, value) || value > data.size()) {
                    return {};
                }
                if ((tag >> kTagShift) == wanted) {
                    return data.substr(0, value);
                }
                data.remove_prefix(value);
                break;
            default:
                return {};
        }
    }
    return {};
}

struct Instance {
    std::string name;
    fmi2CallbackFunctions callbacks {};
    std::thread::id thread;
    std::array<fmi2Real, kRealCount> reals {-1.0, -1.0, -1.0, -1.0, -1.0, 0.0, -1.0, -1.0};
    std::array<fmi2Boolean, kBooleanCount> booleans {fmi2False, fmi2False, fmi2False, fmi2False};
    fmi2Integer steps = 0;
    std::string label = "test";
    bool terminated = false;
    // The configuration may only be read until the initialization mode is left; the importer releases it then.
    bool initialized = false;
    // OSMP: the Integer values of the ports, and the buffers of the outputs. Each output alternates between two buffers,
    // so the previous message stays valid until the step after next, as OSMP requires.
    std::array<fmi2Integer, kPortValueCount> port_values {};
    std::array<std::array<std::string, 2>, kPorts.size()> output_buffers {};
    std::size_t current_buffer = 0;
    std::string configuration_request;
};

Instance& Get(fmi2Component component) { return *static_cast<Instance*>(component); }

template <typename... Arguments>
void Log(const Instance& instance, const fmi2Status status, const char* category, const char* format, Arguments... arguments) {
    instance.callbacks.logger(instance.callbacks.componentEnvironment, instance.name.c_str(), status, category, format, arguments...);
}

// Logs an error if check_thread is on and the call comes from another thread than fmi2Instantiate.
bool WrongThread(const Instance& instance, const char* function) {
    if (instance.booleans[kCheckThread] == fmi2False || std::this_thread::get_id() == instance.thread) {
        return false;
    }
    Log(instance, fmi2Error, "logStatusError", "%s called from another thread than fmi2Instantiate", function);
    return true;
}

bool Reached(const fmi2Real end_time, const fmi2Real at) { return at >= 0.0 && end_time >= at - kTimeTolerance; }

bool IsPortReference(const fmi2ValueReference reference) {
    // NOLINTNEXTLINE(misc-redundant-expression): always false in the variants without ports, by design.
    return reference >= kFirstPortReference && reference < kFirstPortReference + kPortValueCount;
}

// Integer variables: "steps" and the parts of the OSMP ports.
bool IsIntegerReference(const fmi2ValueReference reference) { return reference == kSteps || IsPortReference(reference); }

// Checks the thread and the value references; logs and returns false on a problem.
template <typename IsValid>
bool ValidAccessIf(const Instance& instance, const char* function, const fmi2ValueReference* references, const std::size_t count, IsValid is_valid) {
    if (WrongThread(instance, function)) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!is_valid(references[i])) {
            Log(instance, fmi2Error, "logStatusError", "%s: unknown value reference %u", function, references[i]);
            return false;
        }
    }
    return true;
}

bool ValidAccess(const Instance& instance, const char* function, const fmi2ValueReference* references, const std::size_t count, const std::size_t limit) {
    return ValidAccessIf(instance, function, references, count, [limit](const fmi2ValueReference reference) { return reference < limit; });
}

fmi2Status Simple(fmi2Component component, const char* function) { return WrongThread(Get(component), function) ? fmi2Error : fmi2OK; }

// The message the importer passed to a port (an input or the configuration); empty if there is none.
std::string_view PortMessage(const Instance& instance, const std::size_t port) {
    const std::size_t first = port * kPartsPerPort;
    const fmi2Integer size = instance.port_values.at(first + kSize);
    const std::uint64_t address = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(instance.port_values.at(first + kHi))) << kHalfAddressBits) |
                                  static_cast<std::uint32_t>(instance.port_values.at(first + kLo));
    if (size <= 0 || address == 0) {
        return {};
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): OSMP passes the address as integers.
    return {reinterpret_cast<const char*>(static_cast<std::uintptr_t>(address)), static_cast<std::size_t>(size)};
}

// Publishes a buffer as the value of a port.
void SetPortBuffer(Instance& instance, const std::size_t port, const std::string& buffer) {
    const std::size_t first = port * kPartsPerPort;
    const auto address = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(buffer.data()));
    instance.port_values.at(first + kLo) = static_cast<fmi2Integer>(static_cast<std::uint32_t>(address & kLowHalfMask));
    instance.port_values.at(first + kHi) = static_cast<fmi2Integer>(static_cast<std::uint32_t>(address >> kHalfAddressBits));
    instance.port_values.at(first + kSize) = static_cast<fmi2Integer>(buffer.size());
}

std::size_t PortOf(const PortKind kind) {
    for (std::size_t port = 0; port < kPorts.size(); ++port) {
        if (kPorts.at(port) == kind) {
            return port;
        }
    }
    return kPorts.size();
}

// The configuration request of TestSensor: the requested configuration, or the configuration once it is set.
void UpdateConfigurationRequest(Instance& instance) {
    const std::size_t request = PortOf(PortKind::kConfigRequest);
    const std::size_t configuration = PortOf(PortKind::kConfig);
    if (request == kPorts.size() || configuration == kPorts.size() || instance.initialized) {
        return;
    }
    const std::string_view set = PortMessage(instance, configuration);
    if (!set.empty()) {
        instance.configuration_request.assign(set.data(), set.size());
    } else {
        instance.configuration_request.clear();
        AppendMessageField(instance.configuration_request, kVersionField, Version());
        AppendMessageField(instance.configuration_request, kConfigurationSensorIdField, Identifier(kConfigurationSensorId));
    }
    SetPortBuffer(instance, request, instance.configuration_request);
}

// The message the input received in this step; empty if there is none.
std::string_view ReceivedMessage(const Instance& instance) {
    const std::size_t input = PortOf(PortKind::kInput);
    return input < kPorts.size() ? PortMessage(instance, input) : std::string_view();
}

// The message of the role's output for a step ending at end_time.
std::string OutputMessage(const Instance& instance, const double end_time) {
    std::string message;
    AppendMessageField(message, kVersionField, Version());
    AppendMessageField(message, kTimestampField, Timestamp(end_time));
    switch (kRole) {
        case Role::kSource:
            AppendMessageField(message, kSensorViewSensorIdField, Identifier(static_cast<std::uint64_t>(instance.steps)));
            break;
        case Role::kLoopSource: {
            AppendMessageField(message, kSensorViewSensorIdField, Identifier(static_cast<std::uint64_t>(instance.steps)));
            const std::string_view timestamp = FindMessageField(ReceivedMessage(instance), kTimestampField);
            if (!timestamp.empty()) {
                std::string ground_truth;
                AppendMessageField(ground_truth, kTimestampField, timestamp);
                AppendMessageField(message, kSensorViewGroundTruthField, ground_truth);
            }
            break;
        }
        case Role::kSensor:
            if (const std::string_view input = ReceivedMessage(instance); !input.empty()) {
                AppendMessageField(message, kSensorDataSensorViewField, input);
            }
            break;
        case Role::kTraffic:
        case Role::kNone:
            break;
    }
    return message;
}

void ProduceOutputs(Instance& instance, const double end_time) {
    instance.current_buffer = 1 - instance.current_buffer;
    for (std::size_t port = 0; port < kPorts.size(); ++port) {
        if (kPorts.at(port) == PortKind::kOutput) {
            std::string& buffer = instance.output_buffers.at(port).at(instance.current_buffer);
            buffer = OutputMessage(instance, end_time);
            SetPortBuffer(instance, port, buffer);
        }
    }
}

// A deliberate hang: sleeps inside fmi2DoStep until the process is killed.
[[noreturn]] void Hang() {
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

// A deliberate crash: a write through a null pointer that the compiler cannot see through.
void Crash() {
    int* volatile pointer = nullptr;
    *pointer = 1;  // NOLINT(clang-analyzer-core.NullDereference): the crash is the purpose
}

}  // namespace

const char* fmi2GetTypesPlatform() { return fmi2TypesPlatform; }

const char* fmi2GetVersion() { return fmi2Version; }

fmi2Status fmi2SetDebugLogging(fmi2Component component, fmi2Boolean /*logging_on*/, std::size_t /*count*/, const fmi2String /*categories*/[]) {
    return Simple(component, "fmi2SetDebugLogging");
}

fmi2Component fmi2Instantiate(fmi2String instance_name, fmi2Type type, fmi2String guid, fmi2String /*resource_location*/, const fmi2CallbackFunctions* callbacks,
                              fmi2Boolean /*visible*/, fmi2Boolean logging_on) {
    if (callbacks == nullptr || callbacks->logger == nullptr || instance_name == nullptr) {
        return nullptr;
    }
    try {
        auto instance = std::make_unique<Instance>();
        instance->name = instance_name;
        instance->callbacks = *callbacks;
        instance->thread = std::this_thread::get_id();
        if (type != fmi2CoSimulation || guid == nullptr || std::string(guid) != kGuid) {
            Log(*instance, fmi2Error, "logStatusError", "Wrong GUID or FMU type.");
            return nullptr;
        }
        if (logging_on == fmi2True) {
            Log(*instance, fmi2OK, "logAll", "debug logging is on");
        }
        UpdateConfigurationRequest(*instance);
        // Ownership passes to the importer until fmi2FreeInstance.
        return instance.release();
    } catch (...) {
        // No exception may cross the C interface.
        return nullptr;
    }
}

void fmi2FreeInstance(fmi2Component component) {
    // Takes the ownership back from the importer.
    const std::unique_ptr<Instance> instance(static_cast<Instance*>(component));
}

fmi2Status fmi2SetupExperiment(fmi2Component component, fmi2Boolean /*tolerance_defined*/, fmi2Real /*tolerance*/, fmi2Real start_time, fmi2Boolean /*stop_time_defined*/,
                               fmi2Real /*stop_time*/) {
    Get(component).reals[kEndTime] = start_time;
    return Simple(component, "fmi2SetupExperiment");
}

fmi2Status fmi2EnterInitializationMode(fmi2Component component) { return Simple(component, "fmi2EnterInitializationMode"); }

fmi2Status fmi2ExitInitializationMode(fmi2Component component) {
    Instance& instance = Get(component);
    if (instance.booleans[kFailInitialization] != fmi2False) {
        Log(instance, fmi2Error, "logStatusError", "The initialization fails on purpose (fail_initialization).");
        return fmi2Error;
    }
    instance.initialized = true;
    return Simple(component, "fmi2ExitInitializationMode");
}

fmi2Status fmi2Terminate(fmi2Component component) { return Simple(component, "fmi2Terminate"); }

fmi2Status fmi2Reset(fmi2Component component) { return Simple(component, "fmi2Reset"); }

fmi2Status fmi2GetReal(fmi2Component component, const fmi2ValueReference references[], std::size_t count, fmi2Real values[]) {
    const Instance& instance = Get(component);
    if (!ValidAccess(instance, "fmi2GetReal", references, count, kRealCount)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        values[i] = instance.reals.at(references[i]);
    }
    return fmi2OK;
}

fmi2Status fmi2GetInteger(fmi2Component component, const fmi2ValueReference references[], std::size_t count, fmi2Integer values[]) {
    Instance& instance = Get(component);
    if (!ValidAccessIf(instance, "fmi2GetInteger", references, count, IsIntegerReference)) {
        return fmi2Error;
    }
    try {
        UpdateConfigurationRequest(instance);
    } catch (...) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        values[i] = references[i] == kSteps ? instance.steps : instance.port_values.at(references[i] - kFirstPortReference);
    }
    return fmi2OK;
}

fmi2Status fmi2GetBoolean(fmi2Component component, const fmi2ValueReference references[], std::size_t count, fmi2Boolean values[]) {
    const Instance& instance = Get(component);
    if (!ValidAccess(instance, "fmi2GetBoolean", references, count, kBooleanCount)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        values[i] = instance.booleans.at(references[i]);
    }
    return fmi2OK;
}

fmi2Status fmi2GetString(fmi2Component component, const fmi2ValueReference references[], std::size_t count, fmi2String values[]) {
    const Instance& instance = Get(component);
    if (!ValidAccess(instance, "fmi2GetString", references, count, kLabel + 1)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        values[i] = instance.label.c_str();
    }
    return fmi2OK;
}

fmi2Status fmi2SetReal(fmi2Component component, const fmi2ValueReference references[], std::size_t count, const fmi2Real values[]) {
    Instance& instance = Get(component);
    if (!ValidAccess(instance, "fmi2SetReal", references, count, kRealCount)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        instance.reals.at(references[i]) = values[i];
    }
    return fmi2OK;
}

fmi2Status fmi2SetInteger(fmi2Component component, const fmi2ValueReference references[], std::size_t count, const fmi2Integer values[]) {
    Instance& instance = Get(component);
    if (!ValidAccessIf(instance, "fmi2SetInteger", references, count, IsIntegerReference)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (references[i] == kSteps) {
            instance.steps = values[i];
        } else {
            instance.port_values.at(references[i] - kFirstPortReference) = values[i];
        }
    }
    return fmi2OK;
}

fmi2Status fmi2SetBoolean(fmi2Component component, const fmi2ValueReference references[], std::size_t count, const fmi2Boolean values[]) {
    Instance& instance = Get(component);
    if (!ValidAccess(instance, "fmi2SetBoolean", references, count, kBooleanCount)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        instance.booleans.at(references[i]) = values[i];
    }
    return fmi2OK;
}

fmi2Status fmi2SetString(fmi2Component component, const fmi2ValueReference references[], std::size_t count, const fmi2String values[]) {
    Instance& instance = Get(component);
    if (!ValidAccess(instance, "fmi2SetString", references, count, kLabel + 1)) {
        return fmi2Error;
    }
    for (std::size_t i = 0; i < count; ++i) {
        instance.label = values[i] != nullptr ? values[i] : "";
    }
    return fmi2OK;
}

#ifndef VECOSIM_TEST_FMU_WITHOUT_DO_STEP
fmi2Status fmi2DoStep(fmi2Component component, fmi2Real current_time, fmi2Real step_size, fmi2Boolean /*no_set_state_prior*/) {
    Instance& instance = Get(component);
    if (WrongThread(instance, "fmi2DoStep")) {
        return fmi2Error;
    }
    const fmi2Real end_time = current_time + step_size;
    ++instance.steps;
    instance.reals[kEndTime] = end_time;
    if (instance.booleans[kLogEveryStep] != fmi2False) {
        Log(instance, fmi2OK, "logAll", "%s: step %d ends at #r5# = %g", instance.label.c_str(), instance.steps, end_time);
    }
    if (Reached(end_time, instance.reals[kCrashAt])) {
        Crash();
    }
    if (Reached(end_time, instance.reals[kHangAt])) {
        Hang();
    }
    if (Reached(end_time, instance.reals[kFatalAt])) {
        Log(instance, fmi2Fatal, "logStatusFatal", "fatal error at t = %g", end_time);
        return fmi2Fatal;
    }
    if (Reached(end_time, instance.reals[kErrorAt])) {
        Log(instance, fmi2Error, "logStatusError", "error at t = %g", end_time);
        return fmi2Error;
    }
    if (Reached(end_time, instance.reals[kDiscardAt])) {
        return fmi2Discard;
    }
    try {
        ProduceOutputs(instance, end_time);
    } catch (...) {
        return fmi2Error;
    }
    if (Reached(end_time, instance.reals[kFinishAt])) {
        instance.terminated = true;
        return fmi2Discard;
    }
    if (Reached(end_time, instance.reals[kWarningAt])) {
        Log(instance, fmi2Warning, "logStatusWarning", "warning");
        return fmi2Warning;
    }
    return fmi2OK;
}
#endif

fmi2Status fmi2CancelStep(fmi2Component component) { return Simple(component, "fmi2CancelStep"); }

fmi2Status fmi2GetStatus(fmi2Component component, const fmi2StatusKind /*kind*/, fmi2Status* /*value*/) {
    return Simple(component, "fmi2GetStatus") == fmi2OK ? fmi2Discard : fmi2Error;
}

fmi2Status fmi2GetRealStatus(fmi2Component component, const fmi2StatusKind /*kind*/, fmi2Real* /*value*/) {
    return Simple(component, "fmi2GetRealStatus") == fmi2OK ? fmi2Discard : fmi2Error;
}

fmi2Status fmi2GetIntegerStatus(fmi2Component component, const fmi2StatusKind /*kind*/, fmi2Integer* /*value*/) {
    return Simple(component, "fmi2GetIntegerStatus") == fmi2OK ? fmi2Discard : fmi2Error;
}

fmi2Status fmi2GetBooleanStatus(fmi2Component component, const fmi2StatusKind kind, fmi2Boolean* value) {
    const Instance& instance = Get(component);
    if (WrongThread(instance, "fmi2GetBooleanStatus")) {
        return fmi2Error;
    }
    if (kind != fmi2Terminated || value == nullptr) {
        return fmi2Discard;
    }
    if (instance.booleans[kTerminatedStatusFails] != fmi2False) {
        Log(instance, fmi2Error, "logStatusError", "fmi2GetBooleanStatus fails on request");
        return fmi2Error;
    }
    *value = instance.terminated ? fmi2True : fmi2False;
    return fmi2OK;
}

fmi2Status fmi2GetStringStatus(fmi2Component component, const fmi2StatusKind /*kind*/, fmi2String* /*value*/) {
    return Simple(component, "fmi2GetStringStatus") == fmi2OK ? fmi2Discard : fmi2Error;
}
