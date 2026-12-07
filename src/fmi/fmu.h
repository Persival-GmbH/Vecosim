// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMU_H_
#define VECOSIM_FMI_FMU_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fmi/fmu_archive.h"
#include "fmi/model_description.h"
#include "report/report.h"

namespace vecosim::report {
class Reporter;
}  // namespace vecosim::report

namespace vecosim::fmi {

/// Value reference of a model variable.
using ValueReference = std::uint32_t;

/// Result of Fmu::DoStep().
enum class StepResult : std::uint8_t {
    kOk,        ///< The step succeeded.
    kWarning,   ///< The step succeeded with a warning (FMI 2: fmi2Warning); a Warning has been reported.
    kFinished,  ///< The FMU has finished (FMI 2: fmi2Discard with fmi2Terminated); only Terminate() and getters follow.
    kError,     ///< The step failed (FMI 2: fmi2Error, or fmi2Discard without fmi2Terminated); an Error has been reported.
    kFatal,     ///< The FMU failed irreparably (FMI 2: fmi2Fatal); an Error has been reported and the FMU is never called again.
};

/**
 * @brief An FMI call failed, or a call came in the wrong order or from the wrong thread while running.
 *
 * Carries a complete report with the instance name as source, so the caller can submit it unchanged. The
 * report is not submitted by the FMU itself.
 */
class FmuError : public std::runtime_error {
   public:
    /**
     * @brief Creates the error from a report.
     * @param report The report; its message is also the exception's what().
     */
    explicit FmuError(report::Report report) : std::runtime_error(report.message), report_(std::move(report)) {}

    /// @return The report describing the problem.
    [[nodiscard]] const report::Report& Report() const noexcept { return report_; }

   private:
    report::Report report_;
};

/**
 * @brief One instance of an FMU for Co-Simulation, independent of the FMI version.
 *
 * The lifecycle is Instantiate(), SetupExperiment(), EnterInitializationMode(), ExitInitializationMode(), DoStep()
 * repeatedly, Terminate(), and finally Shutdown(), which also runs on destruction. Calls in another order throw
 * FmuError. Every call from Instantiate() on must come from the same thread; a call from another thread throws
 * FmuError, only Shutdown() goes ahead with a Warning.
 *
 * Problems are handled in two ways: a failing call throws FmuError (and DoStep() returns kError or kFatal) with a report
 * for the caller; warnings of the FMU and the messages of its logger are submitted to the reporter directly.
 */
class Fmu {
   public:
    Fmu() = default;
    virtual ~Fmu() = default;
    Fmu(const Fmu&) = delete;
    Fmu(Fmu&&) = delete;
    Fmu& operator=(const Fmu&) = delete;
    Fmu& operator=(Fmu&&) = delete;

    /// @return The instance name, also the source of all reports.
    [[nodiscard]] virtual const std::string& InstanceName() const = 0;

    /// @return The model description of the FMU.
    [[nodiscard]] virtual const ModelDescription& Description() const = 0;

    /**
     * @brief Creates the instance; binds it to the calling thread.
     * @param logging_on Enables the FMU's debug logging (all categories).
     * @throws FmuError if the FMU refuses, e.g. because of a wrong GUID.
     */
    virtual void Instantiate(bool logging_on) = 0;

    /**
     * @brief Switches debug logging on or off.
     * @param logging_on Enables logging.
     * @param categories Categories to switch; empty: all categories.
     * @throws FmuError if the call fails.
     */
    virtual void SetDebugLogging(bool logging_on, const std::vector<std::string>& categories) = 0;

    /**
     * @brief Sets the experiment; called once after Instantiate().
     * @param start_time Start time in seconds.
     * @param stop_time End time in seconds, if any; the FMU is not stepped beyond it.
     * @throws FmuError if the call fails.
     */
    virtual void SetupExperiment(double start_time, std::optional<double> stop_time) = 0;

    /// @brief Enters the initialization mode. @throws FmuError if the call fails.
    virtual void EnterInitializationMode() = 0;

    /// @brief Leaves the initialization mode; afterwards the FMU can be stepped. @throws FmuError if the call fails.
    virtual void ExitInitializationMode() = 0;

    /**
     * @brief Performs one communication step.
     *
     * After kError or kFatal no further step is possible; after kFinished only Terminate(), the getters and Shutdown().
     *
     * @param current_time Communication point at the start of the step, in seconds.
     * @param step_size Step size in seconds.
     * @return The result; kWarning, kError and kFatal have been reported.
     * @throws FmuError if the call is out of order or from another thread.
     */
    virtual StepResult DoStep(double current_time, double step_size) = 0;

    /// @brief Ends the simulation of the instance (after stepping). @throws FmuError if the call fails.
    virtual void Terminate() = 0;

    /**
     * @brief Releases the instance: terminates it if it was stepped and not terminated, then frees it. Problems
     * are reported as Warnings. Idempotent. After a fatal error, the instance is not called at all, as FMI requires; its
     * library stays loaded and its unpacked folder stays until the process ends.
     */
    virtual void Shutdown() noexcept = 0;

    /// @brief Reads Real variables. @throws FmuError if the call fails.
    [[nodiscard]] virtual std::vector<double> GetReal(const std::vector<ValueReference>& references) = 0;
    /// @brief Reads Integer (and Enumeration) variables. @throws FmuError if the call fails.
    [[nodiscard]] virtual std::vector<std::int32_t> GetInteger(const std::vector<ValueReference>& references) = 0;
    /// @brief Reads Boolean variables. @throws FmuError if the call fails.
    [[nodiscard]] virtual std::vector<bool> GetBoolean(const std::vector<ValueReference>& references) = 0;
    /// @brief Reads String variables (copied). @throws FmuError if the call fails.
    [[nodiscard]] virtual std::vector<std::string> GetString(const std::vector<ValueReference>& references) = 0;

    /// @brief Writes Real variables; both vectors have the same size. @throws FmuError if the call fails.
    virtual void SetReal(const std::vector<ValueReference>& references, const std::vector<double>& values) = 0;
    /// @brief Writes Integer (and Enumeration) variables. @throws FmuError if the call fails.
    virtual void SetInteger(const std::vector<ValueReference>& references, const std::vector<std::int32_t>& values) = 0;
    /// @brief Writes Boolean variables. @throws FmuError if the call fails.
    virtual void SetBoolean(const std::vector<ValueReference>& references, const std::vector<bool>& values) = 0;
    /// @brief Writes String variables. @throws FmuError if the call fails.
    virtual void SetString(const std::vector<ValueReference>& references, const std::vector<std::string>& values) = 0;
};

/**
 * @brief Loads the binary of an unpacked FMU and prepares an instance of it.
 *
 * The returned FMU owns the archive: on destruction, the instance is freed, then the library unloaded, then the folder
 * removed. Each instance needs an archive of its own, so that it gets its own copy of the library (see SharedLibrary).
 * Load the FMU on the thread that will call it, because loading runs the library's initialization code.
 *
 * @param archive The unpacked FMU.
 * @param model_description Its model description.
 * @param instance_name Instance name, also the source of all reports (the node name).
 * @param reporter Receives the FMU's log messages and warnings; must outlive the FMU.
 * @return The FMU, not instantiated yet.
 * @throws LoadError if the FMI version is not supported (FMI 3.0), the FMU does not support Co-Simulation,
 * the binary for this platform is missing or cannot be loaded, or it lacks required functions.
 */
std::unique_ptr<Fmu> LoadFmu(FmuArchive archive, ModelDescription model_description, std::string instance_name, report::Reporter& reporter);

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMU_H_
