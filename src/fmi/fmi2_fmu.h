// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_FMI_FMI2_FMU_H_
#define VECOSIM_FMI_FMI2_FMU_H_

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "fmi2FunctionTypes.h"

#include "fmi/fmi2_logger.h"
#include "fmi/fmu.h"
#include "fmi/fmu_archive.h"
#include "fmi/model_description.h"
#include "fmi/shared_library.h"

namespace vecosim::fmi {

/**
 * @brief The functions of an FMI 2 Co-Simulation binary that Vecosim calls. All are required except those marked
 * optional, which may be null.
 */
struct Fmi2Functions {
    fmi2GetVersionTYPE* get_version = nullptr;                             ///< fmi2GetVersion
    fmi2SetDebugLoggingTYPE* set_debug_logging = nullptr;                  ///< fmi2SetDebugLogging
    fmi2InstantiateTYPE* instantiate = nullptr;                            ///< fmi2Instantiate
    fmi2FreeInstanceTYPE* free_instance = nullptr;                         ///< fmi2FreeInstance
    fmi2SetupExperimentTYPE* setup_experiment = nullptr;                   ///< fmi2SetupExperiment
    fmi2EnterInitializationModeTYPE* enter_initialization_mode = nullptr;  ///< fmi2EnterInitializationMode
    fmi2ExitInitializationModeTYPE* exit_initialization_mode = nullptr;    ///< fmi2ExitInitializationMode
    fmi2TerminateTYPE* terminate = nullptr;                                ///< fmi2Terminate
    fmi2GetRealTYPE* get_real = nullptr;                                   ///< fmi2GetReal
    fmi2GetIntegerTYPE* get_integer = nullptr;                             ///< fmi2GetInteger
    fmi2GetBooleanTYPE* get_boolean = nullptr;                             ///< fmi2GetBoolean
    fmi2GetStringTYPE* get_string = nullptr;                               ///< fmi2GetString
    fmi2SetRealTYPE* set_real = nullptr;                                   ///< fmi2SetReal
    fmi2SetIntegerTYPE* set_integer = nullptr;                             ///< fmi2SetInteger
    fmi2SetBooleanTYPE* set_boolean = nullptr;                             ///< fmi2SetBoolean
    fmi2SetStringTYPE* set_string = nullptr;                               ///< fmi2SetString
    fmi2DoStepTYPE* do_step = nullptr;                                     ///< fmi2DoStep
    fmi2GetBooleanStatusTYPE* get_boolean_status = nullptr;                ///< fmi2GetBooleanStatus (fmi2Terminated)
    fmi2CancelStepTYPE* cancel_step = nullptr;                             ///< fmi2CancelStep (optional; after an unexpected fmi2Pending)
};

/**
 * @brief Looks up the FMI 2 Co-Simulation functions in a loaded binary.
 * @param library The FMU's binary.
 * @param source Report source for errors, usually the FMU file.
 * @return The functions.
 * @throws LoadError naming every missing required function.
 */
Fmi2Functions ResolveFmi2Functions(const SharedLibrary& library, const std::string& source);

/**
 * @brief An instance of an FMI 2.0 Co-Simulation FMU, see Fmu for the contract.
 *
 * Enforces the call order of the FMI 2 state machine (instantiated, initialization mode, stepping, step failed,
 * terminated, error, fatal, freed). After fmi2Error only fmi2FreeInstance follows; after fmi2Fatal nothing is called any
 * more (FMI 2.0 section 2.1.3: "it is not possible to call any other function"): the instance is not freed, and it,
 * its callbacks, its library and its unpacked folder are kept until the process ends. Members are destroyed in the order instance, callbacks, library, archive.
 */
class Fmi2Fmu final : public Fmu {
   public:
    /**
     * @brief Creates an FMU that is not instantiated yet.
     * @param functions The FMU's functions; all required ones must be set.
     * @param model_description The model description; its GUID is passed to fmi2Instantiate.
     * @param instance_name Instance name and report source.
     * @param resource_location The `fmuResourceLocation` URI.
     * @param reporter Receives log messages and warnings; must outlive the FMU.
     * @param library The loaded binary the functions come from, if any (tests pass fake functions without one).
     * @param archive The unpacked FMU, if any; removed after the library is unloaded.
     */
    Fmi2Fmu(const Fmi2Functions& functions, ModelDescription model_description, std::string instance_name, std::string resource_location, report::Reporter& reporter,
            std::optional<SharedLibrary> library = std::nullopt, std::optional<FmuArchive> archive = std::nullopt);

    /// Calls Shutdown().
    ~Fmi2Fmu() override;

    Fmi2Fmu(const Fmi2Fmu&) = delete;
    Fmi2Fmu(Fmi2Fmu&&) = delete;
    Fmi2Fmu& operator=(const Fmi2Fmu&) = delete;
    Fmi2Fmu& operator=(Fmi2Fmu&&) = delete;

    [[nodiscard]] const std::string& InstanceName() const override { return instance_name_; }

    [[nodiscard]] const ModelDescription& Description() const override { return model_description_; }

    void Instantiate(bool logging_on) override;
    void SetDebugLogging(bool logging_on, const std::vector<std::string>& categories) override;
    void SetupExperiment(double start_time, std::optional<double> stop_time) override;
    void EnterInitializationMode() override;
    void ExitInitializationMode() override;
    StepResult DoStep(double current_time, double step_size) override;
    void Terminate() override;
    void Shutdown() noexcept override;

    [[nodiscard]] std::vector<double> GetReal(const std::vector<ValueReference>& references) override;
    [[nodiscard]] std::vector<std::int32_t> GetInteger(const std::vector<ValueReference>& references) override;
    [[nodiscard]] std::vector<bool> GetBoolean(const std::vector<ValueReference>& references) override;
    [[nodiscard]] std::vector<std::string> GetString(const std::vector<ValueReference>& references) override;
    void SetReal(const std::vector<ValueReference>& references, const std::vector<double>& values) override;
    void SetInteger(const std::vector<ValueReference>& references, const std::vector<std::int32_t>& values) override;
    void SetBoolean(const std::vector<ValueReference>& references, const std::vector<bool>& values) override;
    void SetString(const std::vector<ValueReference>& references, const std::vector<std::string>& values) override;

   private:
    /// States of the FMI 2 Co-Simulation state machine as far as Vecosim distinguishes them.
    enum class State : std::uint8_t {
        kLoaded,              ///< Not instantiated yet.
        kInstantiated,        ///< After fmi2Instantiate.
        kInitializationMode,  ///< After fmi2EnterInitializationMode.
        kStepping,            ///< After fmi2ExitInitializationMode and successful steps (stepComplete).
        kStepFailed,          ///< After fmi2Discard from fmi2DoStep (stepFailed): only terminate, getters and free.
        kTerminated,          ///< After fmi2Terminate.
        kError,               ///< After fmi2Error: only free.
        kFatal,               ///< After fmi2Fatal: no call at all.
        kFreed,               ///< After fmi2FreeInstance.
    };

    static std::string_view StateName(State state);

    // Throws FmuError unless the state is one of the allowed ones and the call comes from the instance's thread.
    void Expect(std::initializer_list<State> allowed, std::string_view function) const;
    // Throws FmuError if a setter gets a different number of references and values.
    void ExpectSameSize(std::size_t references, std::size_t values, std::string_view function) const;
    // Handles the status of a call other than fmi2DoStep: Warning is reported; Discard, Error and Fatal throw FmuError.
    void Check(fmi2Status status, std::string_view function);
    // Moves to State::kFatal: the instance, callbacks and library are kept alive until the process ends.
    void Abandon() noexcept;
    [[nodiscard]] FmuError Failure(std::string message, std::string hint) const;
    void ReportWarning(std::string_view message, std::string_view hint) const noexcept;
    StepResult HandleDiscard(double current_time);

    // Destroyed last: the folder may only be removed after the library is unloaded.
    std::optional<FmuArchive> archive_;
    std::optional<SharedLibrary> library_;
    Fmi2Functions functions_;
    ModelDescription model_description_;
    std::string instance_name_;
    std::string resource_location_;
    report::Reporter* reporter_;
    std::unique_ptr<Fmi2CallbackContext> callbacks_;
    fmi2Component component_ = nullptr;
    State state_ = State::kLoaded;
    bool experiment_set_up_ = false;
    std::thread::id thread_;
};

}  // namespace vecosim::fmi

#endif  // VECOSIM_FMI_FMI2_FMU_H_
