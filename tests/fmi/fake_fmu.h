// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_FMI_FAKE_FMU_H_
#define VECOSIM_TESTS_FMI_FAKE_FMU_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fmi/fmu.h"
#include "fmi/model_description.h"
#include "fmi/osmp_exchange.h"
#include "fmi/osmp_ports.h"
#include "report/report.h"

namespace vecosim::fmi::test {

/**
 * @brief An Fmu without a binary, for tests of the OSMP exchange: it stores Integer variables and records the Integer
 * calls. Hooks let a test act like an FMU, e.g. renew a value when it is read.
 */
class FakeFmu final : public Fmu {
   public:
    /// One GetInteger() or SetInteger() call.
    struct Call {
        bool is_set = false;                     ///< SetInteger() rather than GetInteger().
        std::vector<ValueReference> references;  ///< The value references of the call.
    };

    explicit FakeFmu(std::string name = "fake") : name_(std::move(name)) {}

    /// Sets the variables of a port as the FMU would: the address and size of its own buffer.
    void Provide(const OsmpPort& port, const void* data, const std::int32_t size) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OSMP passes the address as integers.
        const OsmpAddress address = EncodeOsmpAddress(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(data)));
        ProvideRaw(port, address.lo, address.hi, size);
    }

    /// Sets the three variables of a port to arbitrary values.
    void ProvideRaw(const OsmpPort& port, const std::int32_t lo, const std::int32_t hi, const std::int32_t size) {
        integers[port.value_references[0]] = lo;
        integers[port.value_references[1]] = hi;
        integers[port.value_references[2]] = size;
    }

    /// @return The address the variables of a port hold.
    [[nodiscard]] const void* AddressOf(const OsmpPort& port) const {
        const std::uint64_t address = DecodeOsmpAddress(OsmpAddress {Value(port.value_references[0]), Value(port.value_references[1])});
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr): the reverse of Provide().
        return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(address));
    }

    /// @return The size the variables of a port hold.
    [[nodiscard]] std::int32_t SizeOf(const OsmpPort& port) const { return Value(port.value_references[2]); }

    [[nodiscard]] const std::string& InstanceName() const override { return name_; }

    [[nodiscard]] const ModelDescription& Description() const override { return description_; }

    void Instantiate(bool /*logging_on*/) override {}

    void SetDebugLogging(bool /*logging_on*/, const std::vector<std::string>& /*categories*/) override {}

    void SetupExperiment(double /*start_time*/, std::optional<double> /*stop_time*/) override {}

    void EnterInitializationMode() override {}

    void ExitInitializationMode() override {}

    StepResult DoStep(double /*current_time*/, double /*step_size*/) override { return StepResult::kOk; }

    void Terminate() override {}

    void Shutdown() noexcept override {}

    [[nodiscard]] std::vector<double> GetReal(const std::vector<ValueReference>& references) override { return std::vector<double>(references.size()); }

    [[nodiscard]] std::vector<std::int32_t> GetInteger(const std::vector<ValueReference>& references) override {
        calls.push_back(Call {false, references});
        if (fail_integer_calls) {
            throw FmuError(report::Report {report::Severity::kError, name_, "fmi2GetInteger failed.", "A hint."});
        }
        if (before_get_integer) {
            before_get_integer(references);
        }
        std::vector<std::int32_t> values;
        values.reserve(references.size());
        for (const ValueReference reference : references) {
            values.push_back(integers[reference]);
        }
        values.resize(values.size() - std::min(values.size(), missing_values));
        return values;
    }

    [[nodiscard]] std::vector<bool> GetBoolean(const std::vector<ValueReference>& references) override { return std::vector<bool>(references.size()); }

    [[nodiscard]] std::vector<std::string> GetString(const std::vector<ValueReference>& references) override { return std::vector<std::string>(references.size()); }

    void SetReal(const std::vector<ValueReference>& /*references*/, const std::vector<double>& /*values*/) override {}

    void SetInteger(const std::vector<ValueReference>& references, const std::vector<std::int32_t>& values) override {
        calls.push_back(Call {true, references});
        if (fail_integer_calls) {
            throw FmuError(report::Report {report::Severity::kError, name_, "fmi2SetInteger failed.", "A hint."});
        }
        for (std::size_t i = 0; i < references.size(); ++i) {
            integers[references[i]] = values.at(i);
        }
    }

    void SetBoolean(const std::vector<ValueReference>& /*references*/, const std::vector<bool>& /*values*/) override {}

    void SetString(const std::vector<ValueReference>& /*references*/, const std::vector<std::string>& /*values*/) override {}

    std::map<ValueReference, std::int32_t> integers;                             ///< Values of the Integer variables; 0 if never set.
    std::vector<Call> calls;                                                     ///< The Integer calls in order.
    std::function<void(const std::vector<ValueReference>&)> before_get_integer;  ///< Runs before values are read.
    bool fail_integer_calls = false;                                             ///< GetInteger() and SetInteger() throw FmuError.
    std::size_t missing_values = 0;                                              ///< GetInteger() returns this many values too few.

   private:
    [[nodiscard]] std::int32_t Value(const ValueReference reference) const {
        const auto found = integers.find(reference);
        return found == integers.end() ? 0 : found->second;
    }

    std::string name_;
    ModelDescription description_;
};

/// A port with the value references first, first + 1 and first + 2.
inline OsmpPort MakePort(std::string name, const OsmpPortKind kind, const std::uint32_t first_reference, std::string message_type = "SensorView") {
    OsmpPort port;
    port.name = std::move(name);
    port.kind = kind;
    port.message_type = std::move(message_type);
    port.osi_version = "3.8.0";
    port.value_references = {first_reference, first_reference + 1, first_reference + 2};
    return port;
}

}  // namespace vecosim::fmi::test

#endif  // VECOSIM_TESTS_FMI_FAKE_FMU_H_
