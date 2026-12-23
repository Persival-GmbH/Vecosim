// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_FMU_NODE_H_
#define VECOSIM_ENGINE_FMU_NODE_H_

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cosim/node.h"
#include "cosim/rational.h"
#include "cosim/system_model.h"
#include "fmi/fmu.h"
#include "fmi/model_description.h"
#include "fmi/osmp_ports.h"
#include "report/report.h"
#include "report/reporter.h"

namespace vecosim::engine {

/**
 * @brief Checks the parameter values of a node against the FMU's variables, before anything is loaded.
 *
 * Every value needs a variable of that name that can be set before the initialization (causality parameter or input,
 * variability not constant) and has the value's type: Real for a number, Integer or Enumeration for an integer, Boolean,
 * String (also for paths).
 *
 * @param model_description The FMU's model description.
 * @param parameters The values configured in the system.
 * @param node Report source: the node name.
 * @return An Error for every value that cannot be set.
 */
std::vector<report::Report> CheckParameters(const fmi::ModelDescription& model_description, const std::vector<cosim::ParameterValue>& parameters, const std::string& node);

/// Everything an FmuNode is made of, prepared by the engine while loading.
struct FmuNodeParts {
    std::string name;                               ///< Node name: the FMU's instance name and the source of reports.
    std::unique_ptr<fmi::Fmu> fmu;                  ///< The loaded FMU, not instantiated yet; must not be null.
    std::vector<fmi::OsmpPort> ports;               ///< Its OSMP ports (fmi::FindOsmpPorts()).
    std::vector<cosim::ParameterValue> parameters;  ///< Parameter values, checked with CheckParameters().
    cosim::Rational period;                         ///< Step size (cosim::ResolvePeriod()).
    bool debug_logging = false;                     ///< Instantiate the FMU with debug logging on (all categories).
    bool exclude_from_parallel = false;             ///< Step it alone in the parallel execution mode (cosim::NodeModel).
};

/**
 * @brief An FMU with OSMP ports as a node of the scheduler.
 *
 * - Inputs and outputs are the FMU's OSMP input and output ports, in model description order.
 * - Initialize(): instantiate, set the parameters, set up the experiment, enter the initialization mode, and do
 *   the sensor view configuration handshake. The configurations are kept until the initialization mode is left.
 * - FinishInitialization(): pass the initial inputs, leave the initialization mode, and read the initial outputs.
 * - Step(): pass the inputs (each step, so the FMU never holds the address of a released buffer), call fmi2DoStep and
 *   copy every output into an engine-owned buffer at once. An empty output is null.
 * - Shutdown(): terminate and free the instance, unload the library and remove its unpacked folder.
 *
 * Every FMU call runs inside a CrashScope naming the node and the FMI function. A failing FMI call becomes a
 * cosim::RuntimeError with the FMU's report.
 */
class FmuNode final : public cosim::Node {
   public:
    /**
     * @brief Creates the node.
     * @param parts The FMU and its configuration.
     * @param reporter Receives the reports of the handshake and of the shutdown; must outlive the node.
     * @throws std::invalid_argument if the FMU is null.
     */
    FmuNode(FmuNodeParts parts, report::Reporter& reporter);

    [[nodiscard]] std::string Name() const override { return name_; }

    [[nodiscard]] std::vector<cosim::PortDescriptor> Inputs() const override;
    [[nodiscard]] std::vector<cosim::PortDescriptor> Outputs() const override;

    [[nodiscard]] std::optional<cosim::Rational> Period() const override { return period_; }

    [[nodiscard]] bool ExcludedFromParallelExecution() const override { return exclude_from_parallel_; }

    /// See the class description. @throws cosim::RuntimeError if an FMI call fails.
    void Initialize(const cosim::InitContext& context) override;

    /// See the class description. @throws cosim::RuntimeError if an FMI call fails.
    std::vector<cosim::OsiBufferPtr> FinishInitialization(const std::vector<cosim::OsiBufferPtr>& inputs) override;

    /// See the class description. @throws cosim::RuntimeError if an FMI call fails or an output is invalid.
    cosim::StepOutcome Step(const std::vector<cosim::OsiBufferPtr>& inputs, const cosim::Rational& time, const cosim::Rational& step_size) override;

    /// Frees the FMU and removes its unpacked folder; problems are reported as Warnings by the FMU.
    void Shutdown() noexcept override;

   private:
    template <typename Call>
    auto Guarded(const std::string& function, Call&& call);

    void ApplyParameters();
    void WriteInputs(const std::vector<cosim::OsiBufferPtr>& inputs);
    std::vector<cosim::OsiBufferPtr> ReadOutputs(const cosim::Rational& time);

    std::string name_;
    std::unique_ptr<fmi::Fmu> fmu_;
    std::vector<fmi::OsmpPort> ports_;
    std::vector<std::size_t> input_ports_;   // indices into ports_
    std::vector<std::size_t> output_ports_;  // indices into ports_
    std::vector<cosim::ParameterValue> parameters_;
    cosim::Rational period_;
    bool debug_logging_;
    bool exclude_from_parallel_;
    report::Reporter* reporter_;
    cosim::Rational start_time_;
    std::vector<cosim::OsiBufferPtr> configurations_;  // kept until the initialization mode is left
};

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_FMU_NODE_H_
