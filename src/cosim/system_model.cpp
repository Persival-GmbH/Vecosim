// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/system_model.h"

namespace vecosim::cosim {

Rational DefaultStepSize() { return {1, 10}; }

Rational ResolvePeriod(const std::optional<Rational>& configured, const std::optional<Rational>& fmu_default) {
    if (configured && *configured > Rational()) {
        return *configured;
    }
    if (fmu_default && *fmu_default > Rational()) {
        return *fmu_default;
    }
    return DefaultStepSize();
}

RunSettings ResolveRunSettings(const SystemModel& system, const RunOverrides& overrides, const bool headless) {
    RunSettings settings;
    settings.start_time = system.start_time;
    settings.stop_time = overrides.stop_time ? overrides.stop_time : system.stop_time;
    settings.end_type = overrides.end_type.value_or(system.end_type);
    settings.execution = overrides.execution.value_or(system.execution);
    if (overrides.pacing) {
        settings.pacing = *overrides.pacing;
    } else if (headless) {
        settings.pacing = PacingMode::kUnlimited;
    } else {
        settings.pacing = system.pacing.value_or(PacingMode::kRealTimeLimited);
    }
    return settings;
}

}  // namespace vecosim::cosim
