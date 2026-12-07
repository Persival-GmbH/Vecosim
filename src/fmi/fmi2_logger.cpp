// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmi2_logger.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

#include "report/reporter.h"

namespace vecosim::fmi {
namespace {

constexpr std::string_view kTruncationMark = " [...]";
constexpr std::string_view kUnformattableMessage = "(the FMU sent a log message that cannot be formatted)";

// The FMI 2 logger callback. Called from FMU code with a printf-style message; must not throw.
void LogCallback(fmi2ComponentEnvironment environment, fmi2String /*instance_name*/, fmi2Status status, fmi2String category, fmi2String message, ...) noexcept {
    if (environment == nullptr) {
        return;
    }
    std::va_list arguments;
    va_start(arguments, message);
    const std::string text = FormatLogMessage(message, arguments);
    va_end(arguments);
    static_cast<Fmi2CallbackContext*>(environment)->Log(status, category, text);
}

// Memory callbacks: FMI 2 prescribes calloc semantics, and the FMU frees the memory with freeMemory.
void* AllocateMemory(std::size_t count, std::size_t size) noexcept {
    return std::calloc(count, size);  // NOLINT(cppcoreguidelines-no-malloc): the FMI 2 C API requires calloc semantics.
}

void FreeMemory(void* object) noexcept {
    std::free(object);  // NOLINT(cppcoreguidelines-no-malloc): counterpart of AllocateMemory for the FMU.
}

// Returns the variable with the value reference whose type matches the type letter of a reference in a message.
const Variable* FindReferencedVariable(const ModelDescription& model_description, const char type, const std::uint32_t value_reference) {
    const auto matches = [type](const VariableType variable_type) {
        switch (type) {
            case 'r':
                return variable_type == VariableType::kReal;
            case 'i':
                return variable_type == VariableType::kInteger || variable_type == VariableType::kEnumeration;
            case 'b':
                return variable_type == VariableType::kBoolean;
            case 's':
                return variable_type == VariableType::kString;
            default:
                return false;
        }
    };
    const auto found = std::find_if(model_description.variables.begin(), model_description.variables.end(),
                                    [&](const Variable& variable) { return variable.value_reference == value_reference && matches(variable.type); });
    return found != model_description.variables.end() ? &*found : nullptr;
}

}  // namespace

std::string FormatLogMessage(const char* format, std::va_list arguments) noexcept {
    if (format == nullptr) {
        return {};
    }
    try {
        // A copy for a second attempt with a larger buffer: a va_list can be used only once.
        std::va_list retry;
        va_copy(retry, arguments);
        std::array<char, 512> buffer {};
        // NOLINTNEXTLINE(clang-analyzer-valist.Uninitialized): the caller has started the va_list (contract above).
        const int length = std::vsnprintf(buffer.data(), buffer.size(), format, arguments);
        if (length < 0) {
            va_end(retry);
            return std::string(kUnformattableMessage);
        }
        const auto full_length = static_cast<std::size_t>(length);
        if (full_length < buffer.size()) {
            va_end(retry);
            return {buffer.data(), full_length};
        }
        const std::size_t kept_length = std::min(full_length, kMaxLogMessageLength);
        std::string text(kept_length + 1, '\0');
        const int second_length = std::vsnprintf(text.data(), text.size(), format, retry);
        va_end(retry);
        if (second_length < 0) {
            return std::string(kUnformattableMessage);
        }
        text.resize(kept_length);
        if (full_length > kMaxLogMessageLength) {
            text += kTruncationMark;
        }
        return text;
    } catch (...) {
        // Only std::bad_alloc is possible here; nothing may escape into the FMU's C code.
        return {};
    }
}

std::string ResolveVariableReferences(const std::string_view message, const ModelDescription& model_description) {
    std::string result;
    result.reserve(message.size());
    std::size_t position = 0;
    while (position < message.size()) {
        const std::size_t hash = message.find('#', position);
        if (hash == std::string_view::npos) {
            result.append(message.substr(position));
            break;
        }
        result.append(message.substr(position, hash - position));
        if (hash + 1 < message.size() && message[hash + 1] == '#') {
            result += '#';
            position = hash + 2;
            continue;
        }
        // "#<type><value reference>#"
        const std::size_t closing = message.find('#', hash + 1);
        std::uint32_t value_reference = 0;
        const Variable* variable = nullptr;
        if (closing != std::string_view::npos && closing > hash + 2) {
            const char* const first = message.data() + hash + 2;
            const char* const last = message.data() + closing;
            const auto [end, error] = std::from_chars(first, last, value_reference);
            if (error == std::errc() && end == last) {
                variable = FindReferencedVariable(model_description, message[hash + 1], value_reference);
            }
        }
        if (variable != nullptr) {
            result += variable->name;
            position = closing + 1;
        } else {
            result += '#';
            position = hash + 1;
        }
    }
    return result;
}

report::Severity LogSeverity(const fmi2Status status) {
    switch (status) {
        case fmi2OK:
        case fmi2Pending:
            return report::Severity::kInfo;
        case fmi2Warning:
            return report::Severity::kWarning;
        case fmi2Discard:
        case fmi2Error:
        case fmi2Fatal:
        default:
            return report::Severity::kError;
    }
}

std::string_view StatusName(const fmi2Status status) {
    switch (status) {
        case fmi2OK:
            return "fmi2OK";
        case fmi2Warning:
            return "fmi2Warning";
        case fmi2Discard:
            return "fmi2Discard";
        case fmi2Error:
            return "fmi2Error";
        case fmi2Fatal:
            return "fmi2Fatal";
        case fmi2Pending:
            return "fmi2Pending";
        default:
            return "unknown status";
    }
}

Fmi2CallbackContext::Fmi2CallbackContext(std::string instance_name, const ModelDescription& model_description, report::Reporter& reporter)
    : instance_name_(std::move(instance_name)), model_description_(&model_description), known_fmu_(RecognizeFmu(model_description)), reporter_(&reporter) {
    callbacks_.logger = &LogCallback;
    callbacks_.allocateMemory = &AllocateMemory;
    callbacks_.freeMemory = &FreeMemory;
    callbacks_.stepFinished = nullptr;  // No asynchronous steps (canRunAsynchronuously is not used).
    callbacks_.componentEnvironment = this;
}

void Fmi2CallbackContext::Log(const fmi2Status status, const char* category, const std::string_view text) noexcept {
    if (detached_) {
        return;
    }
    try {
        const std::string resolved = text.find('#') != std::string_view::npos ? ResolveVariableReferences(text, *model_description_) : std::string(text);
        const report::Severity severity = KnownMessageSeverity(known_fmu_, LogSeverity(status), resolved);
        std::string message = "[" + std::string(category != nullptr ? category : "") + "] " + resolved;
        reporter_->Submit(report::Report {severity, instance_name_, std::move(message),
                                          severity == report::Severity::kError ? "The message comes from the FMU; see the FMU's documentation." : ""});
    } catch (...) {
        // A message that cannot be reported (no memory, a failing sink) is dropped: nothing may escape into the FMU.
        static_cast<void>(0);
    }
}

}  // namespace vecosim::fmi
