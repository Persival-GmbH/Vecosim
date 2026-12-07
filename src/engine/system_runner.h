// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_SYSTEM_RUNNER_H_
#define VECOSIM_ENGINE_SYSTEM_RUNNER_H_

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "cosim/clock.h"
#include "cosim/execution_plan.h"
#include "cosim/run_control.h"
#include "cosim/run_settings.h"
#include "cosim/simulation.h"
#include "cosim/system_model.h"
#include "engine/visualizer_node.h"
#include "report/reporter.h"

namespace vecosim::engine {

class TraceWriterNode;

/// Options of a run that do not belong to the system.
struct EngineOptions {
    /// Output folder of all trace writers, overriding their `output_folder` parameter (`--output-dir`).
    std::optional<std::filesystem::path> output_directory;
    bool headless = true;           ///< No GUI: visualizer nodes are skipped, pacing defaults to Unlimited.
    cosim::RunOverrides overrides;  ///< End time, end type and pacing from the command line.
    /// Folder in which the run's temporary folder for the unpacked FMUs is created; empty: the system's temporary
    /// folder.
    std::filesystem::path temporary_directory;
    /// Switches on the debug logging of every FMU (fmi2Instantiate loggingOn); its messages are reported as usual.
    bool fmu_debug_logging = false;
    /// Creates the link to the 3D view for the visualizer node; called once by Load() of a run that is not
    /// headless and has a visualizer with connected inputs. Empty: the visualizer is skipped.
    std::function<std::unique_ptr<VisualizerSink>()> visualizer_sink;
    VisualizerQueueLimits visualizer_limits;  ///< Queue limits of the visualizer node.
};

/// An output connected to the visualizer: one stream of the 3D view.
struct VisualizedStream {
    std::size_t input = 0;      ///< Index of the visualizer input, OSMPIn[input + 1].
    std::string producer_node;  ///< The producing node.
    std::string producer_port;  ///< The producing output.
    std::string message_type;   ///< "GroundTruth", "SensorView" or "SensorData".
    std::string osi_version;    ///< OSI version of the producer; may be empty.
};

/**
 * @brief Runs a co-simulation system: loads and checks it, then runs it to its end (used by `vecosim-cli`, and
 * by the engine process).
 *
 * **Load()** prepares everything and reports every problem it finds before anything runs:
 * - every FMU node is unpacked into a folder of its own, `<run folder>/<index>_<name>`, so that each instance loads its
 *   own copy of the library; its model description, OSMP ports, OSI version, parameters and binary are
 *   checked, and the library is loaded;
 * - more than one instance of an FMU that can be instantiated only once per process is an Error;
 * - the visualizer is skipped in headless runs and without EngineOptions::visualizer_sink, together with its
 *   connections; otherwise it becomes a VisualizerNode whose inputs accept GroundTruth, SensorView and
 *   SensorData only, and its ground-truth input is resolved (from the SSD, else the first SensorView
 *   input, else the first input);
 * - trace writers get the message type and OSI version of their producer; one without a producer is skipped
 *   with a Warning; earlier trace files are kept, since every run's file names carry its start time;
 * - connections are resolved; unconnected FMU inputs are Warnings (they receive no messages);
 * - the execution plan is built (cosim::Simulation).
 * Every problem is submitted to the reporter; if any is an Error, Load() throws. A headless run without an end time is
 * refused before anything is loaded.
 *
 * **Run()** runs the simulation (cosim::Simulation::Run()); the nodes initialize with the sensor view configuration
 * handshake, and every node is shut down at the end, whatever happens. The run's temporary folder is
 * removed afterwards, and in every case at the latest by the destructor; if it cannot be removed (e.g. because a
 * failed FMU's library is still loaded on Windows), a Warning names it.
 *
 * Threading: Load() loads the FMU libraries, which runs their initialization code, so Load() and Run() must be
 * called on the same thread, which then makes every FMU call. Run() frees every FMU before it returns or throws. A
 * runner that was loaded but not run unloads its FMUs in the destructor: destroy it on the loading thread as well.
 */
class SystemRunner {
   public:
    /**
     * @brief Prepares a run; nothing is loaded yet.
     * @param system The system, with absolute paths (ssp::ReadSsd()).
     * @param options Options of the run.
     * @param reporter Receives all reports; must outlive the runner.
     */
    SystemRunner(cosim::SystemModel system, EngineOptions options, report::Reporter& reporter);

    /// Releases everything and removes the run's temporary folder.
    ~SystemRunner();

    SystemRunner(const SystemRunner&) = delete;
    SystemRunner(SystemRunner&&) = delete;
    SystemRunner& operator=(const SystemRunner&) = delete;
    SystemRunner& operator=(SystemRunner&&) = delete;

    /**
     * @brief Loads and checks the system (see the class description). Call it once.
     * @throws cosim::ConfigurationError if the system cannot run; the problems have been reported.
     * @throws std::logic_error if called a second time.
     */
    void Load();

    /**
     * @brief Runs the loaded system on the calling thread, the thread that called Load(). Call it once.
     * @param stop_requested Set from any thread to stop the run cleanly.
     * @return How the run ended; a failure has been reported.
     * @throws std::logic_error if Load() has not succeeded, Run() was called before, or the thread is another one.
     */
    cosim::RunResult Run(const std::atomic<bool>& stop_requested);

    /**
     * @brief Runs the loaded system under a run control on the thread that called Load(). Call
     * it once, and either this or the other Run().
     * @param control Pause, resume, step, stop and pacing from any thread; its pacing applies. Must outlive the call.
     * @return How the run ended; a failure has been reported.
     * @throws std::logic_error as the other Run().
     */
    cosim::RunResult Run(cosim::RunControl& control);

    /// @return The base period of the run, the time between two ticks; known after Load().
    [[nodiscard]] const cosim::Rational& BasePeriod() const { return base_period_; }

    /// @return The streams of the visualizer, sorted by input; empty without a visualizer (or before Load()).
    [[nodiscard]] const std::vector<VisualizedStream>& VisualizedStreams() const { return streams_; }

    /// @return The visualizer input that is the ground-truth source; no value without streams.
    [[nodiscard]] std::optional<std::size_t> GroundTruthInput() const { return ground_truth_input_; }

    /**
     * @brief Maps a visualizer input to the port that a step target names (cosim::RunControl::StepUntil()).
     * @param input Index of the visualizer input.
     * @return The visualizer's node and input in the simulation; no value without a visualizer or for an input it does
     *         not have.
     */
    [[nodiscard]] std::optional<cosim::PortIndex> VisualizerInputPort(std::size_t input) const;

    /// @return The settings of the run (end time, end type, pacing), resolved by Load().
    [[nodiscard]] const cosim::RunSettings& Settings() const { return settings_; }

    /// @return The run's temporary folder for unpacked FMUs; empty before Load().
    [[nodiscard]] const std::filesystem::path& RunDirectory() const { return run_directory_; }

    /// @return The trace files of the trace writers: incomplete names during the run, final names after Run().
    [[nodiscard]] std::vector<std::filesystem::path> TracePaths() const;

   private:
    class Loader;

    void ReleaseSimulation() noexcept;
    void RemoveRunDirectory() noexcept;

    cosim::SystemModel system_;
    EngineOptions options_;
    report::Reporter* reporter_;
    cosim::SteadyClock clock_;
    cosim::RunSettings settings_;
    cosim::Rational base_period_;
    std::filesystem::path run_directory_;
    std::unique_ptr<cosim::Simulation> simulation_;
    std::vector<const TraceWriterNode*> trace_writers_;  // owned by simulation_
    std::vector<std::filesystem::path> trace_paths_;     // kept after Run() has released the simulation
    std::optional<std::thread::id> thread_;
    cosim::RunControl* control_ = nullptr;  // set by Run() on the engine thread, read there by the visualizer
    std::vector<VisualizedStream> streams_;
    std::optional<std::size_t> ground_truth_input_;
    std::optional<std::size_t> visualizer_position_;  // in the simulation's node order
    std::size_t visualizer_inputs_ = 0;
    bool loaded_ = false;
    bool has_run_ = false;
};

/**
 * @brief Makes a node name usable as a folder name: letters, digits, `-` and `_` are kept, everything else becomes `_`.
 * @param name The node name.
 * @return The folder name part; "node" if nothing is left.
 */
std::string SanitizeFolderName(const std::string& name);

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_SYSTEM_RUNNER_H_
