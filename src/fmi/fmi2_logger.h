// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMI2_LOGGER_H_
#define VECOSIM_FMI_FMI2_LOGGER_H_

#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <string>
#include <string_view>

#include "fmi2FunctionTypes.h"

#include "fmi/known_fmus.h"
#include "fmi/model_description.h"
#include "report/report.h"

namespace vecosim::report {
class Reporter;
}  // namespace vecosim::report

namespace vecosim::fmi {

/// Longest log message of an FMU that is kept, in bytes; longer messages are cut and marked.
constexpr std::size_t kMaxLogMessageLength = std::size_t {64} * 1024;

/**
 * @brief Formats the printf-style message of the FMI 2 logger callback.
 *
 * Never throws: if the message cannot be formatted (an invalid format or no memory), a placeholder text is returned.
 * Messages longer than kMaxLogMessageLength are cut and end with " [...]".
 *
 * @param format The format string as passed by the FMU; null gives an empty text.
 * @param arguments The variadic arguments of the callback; the caller still owns them and calls va_end.
 * @return The formatted text.
 */
std::string FormatLogMessage(const char* format, std::va_list arguments) noexcept;

/**
 * @brief Replaces the variable references of an FMI 2 log message by variable names (FMI 2.0 section 2.1.5).
 *
 * `#<type><value reference>#` with type `r`, `i`, `b` or `s` (Real, Integer or Enumeration, Boolean, String) becomes the
 * variable's name; `##` becomes `#`. References to unknown variables and other `#` are kept as they are.
 *
 * @param message The formatted message.
 * @param model_description The FMU's model description.
 * @return The message with names.
 */
std::string ResolveVariableReferences(std::string_view message, const ModelDescription& model_description);

/**
 * @brief Maps the status of an FMI 2 log message to a report severity: fmi2OK and fmi2Pending to Info,
 * fmi2Warning to Warning, fmi2Discard, fmi2Error, fmi2Fatal and unknown values to Error.
 * @param status The status passed to the logger.
 * @return The severity.
 */
report::Severity LogSeverity(fmi2Status status);

/**
 * @brief Returns the name of an FMI 2 status for messages, e.g. "fmi2Error".
 * @param status The status.
 * @return The name; "unknown status" for values outside the standard.
 */
std::string_view StatusName(fmi2Status status);

/**
 * @brief The environment of the callbacks of one FMI 2 instance (`componentEnvironment`): forwards the FMU's log
 * messages to the reporter, tagged with the instance name and the log category. Known build-configuration
 * Warnings of a known FMU, such as esmini's, are reported as Infos (KnownMessageSeverity()).
 *
 * The FMU keeps a pointer to the callback functions (Callbacks()) and to this object, so it must not move and must
 * outlive the instance. The callbacks are called from FMU code and never throw.
 */
class Fmi2CallbackContext {
   public:
    /**
     * @brief Creates the context.
     * @param instance_name Instance name, the source of the reports.
     * @param model_description Model description for variable names in messages; must outlive the context or Detach()
     *        must be called before it goes away.
     * @param reporter Receives the messages; the same lifetime requirement.
     */
    Fmi2CallbackContext(std::string instance_name, const ModelDescription& model_description, report::Reporter& reporter);

    Fmi2CallbackContext(const Fmi2CallbackContext&) = delete;
    Fmi2CallbackContext(Fmi2CallbackContext&&) = delete;
    Fmi2CallbackContext& operator=(const Fmi2CallbackContext&) = delete;
    Fmi2CallbackContext& operator=(Fmi2CallbackContext&&) = delete;
    ~Fmi2CallbackContext() = default;

    /// @return The callback functions to pass to fmi2Instantiate: the logger, calloc and free; no asynchronous steps.
    [[nodiscard]] const fmi2CallbackFunctions* Callbacks() const { return &callbacks_; }

    /**
     * @brief Submits one message of the FMU as a report: source the instance name, message "[<category>] <text>" with
     * variable references resolved, and the severity from the status, adjusted for known messages of a known FMU
     * (KnownMessageSeverity()). Never throws.
     * @param status The status of the message.
     * @param category The log category; may be null.
     * @param text The formatted text.
     */
    void Log(fmi2Status status, const char* category, std::string_view text) noexcept;

    /// Drops all further messages; for an FMU that is abandoned after a fatal error.
    void Detach() noexcept { detached_ = true; }

   private:
    std::string instance_name_;
    const ModelDescription* model_description_;
    KnownFmu known_fmu_;
    report::Reporter* reporter_;
    std::atomic<bool> detached_ {false};
    fmi2CallbackFunctions callbacks_ {};
};

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMI2_LOGGER_H_
