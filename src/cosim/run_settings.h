// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_RUN_SETTINGS_H_
#define VECOSIM_COSIM_RUN_SETTINGS_H_

#include <cstdint>
#include <optional>

#include "cosim/rational.h"

namespace vecosim::cosim {

/// When a run ends. With either type, the run also ends when every node with a step size has finished.
enum class EndType : std::uint8_t {
    kEndTime,         ///< Run until the end time; finished nodes stop stepping, the others go on.
    kFirstComponent,  ///< Stop after the tick in which the first node finished, or at the end time (default).
};

/// Simulation speed.
enum class PacingMode : std::uint8_t {
    kRealTimeLimited,  ///< As fast as possible, but never faster than real time (default in the GUI).
    kUnlimited,        ///< As fast as possible (default in headless runs).
};

/// How the nodes that fire on the same tick are stepped.
enum class ExecutionMode : std::uint8_t {
    kSequential,  ///< One after another on the thread of the run (default); safe for FMUs that are not thread-safe.
    kParallel,    ///< Nodes on the same level of the execution order step at the same time, each on its own thread.
};

/// Settings of one run, after resolving command line, system and defaults.
struct RunSettings {
    Rational start_time;                                   ///< Simulation time of the first tick.
    std::optional<Rational> stop_time;                     ///< End time; none: run until stopped.
    EndType end_type = EndType::kFirstComponent;           ///< End type.
    PacingMode pacing = PacingMode::kRealTimeLimited;      ///< Pacing.
    ExecutionMode execution = ExecutionMode::kSequential;  ///< Execution mode.
};

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_RUN_SETTINGS_H_
