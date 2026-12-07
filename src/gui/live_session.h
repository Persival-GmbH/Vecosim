// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_LIVE_SESSION_H_
#define VECOSIM_GUI_LIVE_SESSION_H_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "cosim/rational.h"
#include "cosim/run_settings.h"
#include "data/data_model.h"
#include "gui/frame_metatype.h"
#include "link/crash_report.h"
#include "link/engine_link.pb.h"
#include "link/engine_link_client.h"
#include "link/engine_stream_receiver.h"
#include "link/live_controls_state.h"
#include "link/run_state_machine.h"
#include "link/session_token.h"
#include "net/message_socket.h"
#include "platform/engine_gpu.h"
#include "report/reporter.h"
#include "ssp/ssd_document.h"

class QSettings;

namespace vecosim::gui {

class EngineProcess;

/**
 * @brief Runs a system (`.ssd`) in the engine process and shows it live.
 *
 * Lives in the GUI thread. One engine process per run: Open() starts the engine, which loads, checks and
 * initializes the system and then waits paused at the start time. If the system has a ground-truth source, the session
 * then lets the engine produce the first frame set (one step to the ground-truth source's first message, Preparing),
 * and offers the run (Ready) only after the view drew it completely (FrameSetDrawn()), with all models, textures and
 * the sky, or at the latest after the frame draw timeout; Play() pressed meanwhile starts the run then. Play() runs it, Pause() pauses it, Step() runs
 * it to the next frame of the ground-truth source, Stop() ends it cleanly. Play() after the end starts
 * a new run from the start time and runs it as soon as it is ready.
 *
 * The control channel and the data channel are received on threads of their own; the GUI thread is notified
 * through queued calls, at most one pending per channel. Every received message is added to the data model in the order
 * received (data::DataModel::AddFrame()), which keeps the streams in step with the ground-truth source; each new frame
 * of the ground-truth source completes a frame set and is announced by FrameChanged() (Model().Snapshot() gives the
 * frame set).
 *
 * The session never assumes that the engine is alive. If the engine ends without saying Finished, the received
 * frames stay, and one Error with the crash line from its stderr or log and the path of its log is reported.
 * A stop that does not end the engine within the stop timeout kills it.
 *
 * Close() never blocks: it asks the engine to stop and returns; the engine is killed if it has not ended within the stop
 * timeout, and its process is reaped. A new run of this session starts only after every engine it ended has ended, so a
 * stopping engine and a new one never write the same traces. The destructor waits for engines that are still ending,
 * at most until their stop timeout, then kills them.
 *
 * The pacing can be changed during the run with SetPacing(). A run starts with the pacing stored in the system
 * (given to Open()); the engine resolves it and `--pacing` is not passed. Only for a system without stored
 * pacing, the user's last choice applies: it is remembered for every following run, also of other systems, and in the
 * settings given to SetSettings(), so it also applies after a restart; without a choice, Real time.
 *
 * Every run writes new traces next to those of earlier runs, since their names carry the run's start time, so a
 * system can be run again and again; the written traces are announced by TracesWritten().
 */
class LiveSession : public QObject {
    Q_OBJECT

   public:
    /// Finds the engine executable; returns an empty path if there is none. Replaced in tests.
    using EngineLocator = std::function<std::filesystem::path()>;

    /// Time the engine has to stop before it is killed.
    static constexpr std::chrono::milliseconds kDefaultStopTimeout {5000};

    /// Time the view has to draw the first frame set completely before the run is offered anyway.
    static constexpr std::chrono::milliseconds kDefaultFrameDrawTimeout {60000};

    /**
     * @brief Creates the session without a system.
     * @param reporter Receives all problems, also those the engine forwards.
     * @param parent Optional Qt parent.
     */
    explicit LiveSession(std::shared_ptr<report::Reporter> reporter, QObject* parent = nullptr);

    /// Ends a running engine (Close()).
    ~LiveSession() override;
    LiveSession(const LiveSession&) = delete;
    LiveSession(LiveSession&&) = delete;
    LiveSession& operator=(const LiveSession&) = delete;
    LiveSession& operator=(LiveSession&&) = delete;

    /**
     * @brief Replaces how the engine executable is found; platform::FindEngineExecutable() by default.
     * @param locator The new locator.
     */
    void SetEngineLocator(EngineLocator locator);

    /**
     * @brief Sets the GUI's session log; each run's engine writes its log next to it (report::EngineLogPath()).
     * @param session_log The session log; empty: the engine writes its log to the standard log folder.
     */
    void SetSessionLog(std::filesystem::path session_log);

    /**
     * @brief Sets how long Stop() and Close() wait for the engine before killing it.
     * @param timeout The timeout.
     */
    void SetStopTimeout(std::chrono::milliseconds timeout);

    /**
     * @brief Sets how long the run waits for FrameSetDrawn() after the first frame set arrived before it is offered
     * anyway (with a Warning), e.g. because models or textures take long to load.
     * @param timeout The timeout.
     */
    void SetFrameDrawTimeout(std::chrono::milliseconds timeout);

    /**
     * @brief Sets the GPU the engine prefers; applies from the next engine on.
     * @param preference The preference; platform::GpuPreference::kSystemDefault (the default) changes nothing.
     */
    void SetGpuPreference(platform::GpuPreference preference);

    /**
     * @brief Sets the settings that remember the user's pacing choice (SetPacing()) and restores the choice stored there.
     * @param settings The settings, owned by the caller and alive as long as this session; nullptr remembers the choice
     * only in this session.
     */
    void SetSettings(QSettings* settings);

    /**
     * @brief Opens a system, ending the current run first (Close()): starts the engine, which loads, checks and
     * initializes the system and waits in Ready.
     * @param ssd Path of the SSD file.
     * @param run_when_ready True to run the system as soon as it is ready, as if Play had been pressed while it was
     * prepared (Run); false to wait in Ready for Play.
     * @param system_pacing The pacing stored in the system, which the run starts with; no value if it has none,
     * then the user's last choice applies.
     */
    void Open(const QString& ssd, bool run_when_ready = false, std::optional<cosim::PacingMode> system_pacing = std::nullopt);

    /// @brief Runs or resumes the system; after the end of a run, starts a new run that runs as soon as it is ready.
    void Play();

    /// @brief Pauses between two ticks, or withdraws a Play pressed before the run was ready.
    void Pause();

    /// @brief Runs until the next frame of the ground-truth source, then pauses.
    void Step();

    /// @brief Ends the run cleanly; the engine is killed if it has not ended after the stop timeout.
    void Stop();

    /**
     * @brief Changes the pacing of the run and of all following runs, also of other systems; the choice is
     * written to the settings (SetSettings()).
     * @param pacing The pacing.
     */
    void SetPacing(cosim::PacingMode pacing);

    /// @return The pacing of the current run: as the engine resolved it (the system's, else the user's choice), else Real time.
    [[nodiscard]] cosim::PacingMode Pacing() const { return pacing_; }

    /**
     * @brief Sets whether the run is offered only after FrameSetDrawn() (the main window, which draws the frame sets);
     * otherwise (the default, e.g. without a view) the first frame set counts as drawn as soon as it arrives.
     * @param wait True to wait for FrameSetDrawn().
     */
    void SetWaitForDrawing(bool wait) { wait_for_drawing_ = wait; }

    /**
     * @brief Tells the session that the frame set announced last was drawn completely, with all models, textures and
     * the sky. While preparing, this offers the run (Ready), and starts it if Play() was pressed meanwhile.
     */
    void FrameSetDrawn();

    /**
     * @brief Makes a stream the ground-truth source of the view and of Step(); announces its current
     * frame with FrameChanged(). Only the GUI's composition changes; the engine is not involved.
     * @param id The stream; ignored if unknown.
     */
    void SetGroundTruthStream(data::StreamId id);

    /**
     * @brief Shows or hides the sensor output of a stream; announces the current frame set with FrameChanged().
     * @param id The stream.
     * @param visible True to show it.
     */
    void SetStreamVisible(data::StreamId id, bool visible);

    /// @brief Asks a running engine to stop, kills it if it has not ended within the stop timeout, and forgets the system.
    /// Does not block.
    void Close();

    /// @return Whether a system is open.
    [[nodiscard]] bool IsOpen() const { return !ssd_.isEmpty(); }

    /// @return Whether an engine process runs for this session.
    [[nodiscard]] bool IsEngineActive() const;

    /// @return The state of the current run.
    [[nodiscard]] link::RunState State() const { return machine_.State(); }

    /// @return How the last run ended, as the engine said; no value before the end or after a crash.
    [[nodiscard]] std::optional<cosim::RunResult> Result() const { return machine_.Result(); }

    /// @return The controls offered now.
    [[nodiscard]] link::LiveControlsState Commands() const;

    /// @return The number of engines that were ended (Close()) but have not ended yet.
    [[nodiscard]] std::size_t EndingEngineCount() const { return ending_.size(); }

    /// @return The open SSD file; empty if none.
    [[nodiscard]] const QString& SystemPath() const { return ssd_; }

    /// @return The data model with the newest frame of every stream of the visualizer.
    [[nodiscard]] const data::DataModel& Model() const { return model_; }

    /// @return The stream of the ground-truth source, or no value without a visualizer.
    [[nodiscard]] std::optional<data::StreamId> GroundTruthStream() const;

    /**
     * @return The folder relative model references of the ground-truth source are resolved against:
     * see ssp::ModelBaseDirectory(); the SSD's folder if the system cannot be read here. Empty without a system.
     */
    [[nodiscard]] const std::filesystem::path& ModelBaseDirectory() const { return model_base_directory_; }

    /// @return The engine's PID of the current run; 0 if none runs.
    [[nodiscard]] qint64 EngineProcessId() const;

    /// @return Whether the current or last engine was ended on purpose (Stop before its Hello, a link failure, a kill
    /// after the stop timeout), so its end without Finished is no crash of its own.
    [[nodiscard]] bool EndedOnPurpose() const { return expected_end_; }

    /// @return The engine's log file of the current or last run; empty if unknown.
    [[nodiscard]] const std::filesystem::path& EngineLog() const { return engine_log_; }

   signals:
    /// Emitted whenever State() or Commands() changed.
    void StateChanged();

    /**
     * @brief Emitted when the engine has loaded the system.
     * @param name The system's name.
     * @param has_visualizer Whether the system has a visualizer with at least one stream; without one, nothing is shown.
     */
    void SystemLoaded(const QString& name, bool has_visualizer);

    /**
     * @brief Emitted when the simulation time advanced or the run paused.
     * @param time Simulation time in nanoseconds.
     * @param end_time End time in nanoseconds; -1 without end time.
     * @param real_time_factor Simulation time over wall time; 0 if unknown.
     */
    void ProgressChanged(qint64 time, qint64 end_time, double real_time_factor);

    /**
     * @brief Emitted when a new frame of the ground-truth source arrived, which completes a frame set, or when the frame
     * set changed otherwise (SetGroundTruthStream(), SetStreamVisible()); Model().Snapshot() gives the frame set.
     * @param frame The frame; its time is the simulation time in nanoseconds.
     */
    void FrameChanged(const vecosim::data::Frame& frame);

    /**
     * @brief Emitted at the end of a run with the trace files it wrote.
     * @param traces The trace files; may be empty.
     */
    void TracesWritten(const QStringList& traces);

   private:
    struct PendingEnd {
        link::EngineExit exit;
        std::uint64_t empty_polls = 0;
        std::chrono::steady_clock::time_point deadline;
    };

    /// An engine that was asked to stop (Close()), with its channels, until its process has ended.
    struct EndingEngine {
        std::uint64_t id = 0;
        EngineProcess* process = nullptr;  ///< A child of this session.
        std::unique_ptr<link::EngineLinkClient> client;
        std::unique_ptr<link::EngineStreamReceiver> receiver;
        std::chrono::steady_clock::time_point deadline;  ///< When it is killed.
    };

    void StartRun();
    void Launch();
    void ReleaseProcess();
    void ForgetEndingEngine(std::uint64_t id);
    void WaitForEndingEngines();
    void OnFrameDrawTimeout();
    [[nodiscard]] bool EngineDone() const;
    [[nodiscard]] bool IsWaitingForEngine() const;
    void FailStart(const report::Report& report);
    void SendCommand(link::proto::ControlMessage message);
    void ProcessReceipts();
    void HandleMessage(const link::proto::ControlMessage& message);
    void HandleLoaded(const link::proto::Loaded& loaded);
    void HandleFinished(const link::proto::Finished& finished);
    void ApplyEvent(const link::LinkEvent& event, const char* what);
    void TakeFrames();
    void OnProcessEnded(int exit_code, bool crashed);
    void CheckProcessEnd();
    void OnStopTimeout();
    void ReportCrash(const link::EngineExit& exit);
    void EndLink();
    void EmitProgress(const cosim::Rational& time, double real_time_factor);
    void StartPreparation();
    void OnReadyMaybe(link::RunState before);
    void UpdateModelBaseDirectory();

    std::shared_ptr<report::Reporter> reporter_;
    EngineLocator locator_;
    std::filesystem::path session_log_;
    std::chrono::milliseconds stop_timeout_ = kDefaultStopTimeout;
    std::chrono::milliseconds frame_draw_timeout_ = kDefaultFrameDrawTimeout;
    platform::GpuPreference gpu_ = platform::GpuPreference::kSystemDefault;

    QString ssd_;
    std::filesystem::path engine_;
    std::filesystem::path engine_log_;
    std::size_t run_ = 0;  ///< Number of engines started in this session, for the engine log names.
    link::RunStateMachine machine_;
    EngineProcess* process_ = nullptr;  ///< The current run's engine; a child of this session.
    std::unique_ptr<net::SocketFactory> factory_;
    std::unique_ptr<link::EngineLinkClient> client_;
    std::unique_ptr<link::EngineStreamReceiver> receiver_;
    std::optional<link::SessionToken> token_;
    quint64 generation_ = 0;  ///< Incremented per run; notifications of older runs are dropped.

    data::DataModel model_;
    std::map<std::uint32_t, data::StreamId> streams_;       ///< Visualizer input -> stream.
    std::map<data::StreamId, std::string> producer_nodes_;  ///< Stream -> its producing component.
    std::optional<ssp::SsdDocument> document_;              ///< The system, read for the model base folder.
    std::filesystem::path model_base_directory_;            ///< ModelBaseDirectory(), updated with the ground-truth source.
    std::map<std::uint32_t, std::size_t> frame_counts_;
    std::optional<std::uint32_t> ground_truth_input_;
    cosim::Rational start_time_;
    std::optional<cosim::Rational> stop_time_;

    cosim::PacingMode pacing_ = cosim::PacingMode::kRealTimeLimited;
    std::optional<cosim::PacingMode> pacing_choice_;  ///< The user's pacing for all following runs (SetPacing()).
    std::optional<cosim::PacingMode> system_pacing_;  ///< The pacing stored in the open system (Open()).
    QSettings* settings_ = nullptr;                   ///< Remembers pacing_choice_ (SetSettings()); not owned.

    bool run_when_ready_ = false;               ///< Play() after the end or while preparing: run as soon as the run is ready.
    bool start_deferred_ = false;               ///< The run waits in Starting until the engines being ended have ended.
    bool ground_truth_frame_received_ = false;  ///< While preparing: the first frame of the ground-truth source arrived.
    bool wait_for_drawing_ = false;             ///< Ready waits for FrameSetDrawn() (SetWaitForDrawing()).
    bool expected_end_ = false;                 ///< The engine is ended on purpose (protocol error, kill after Stop): no crash report.
    std::optional<PendingEnd> pending_end_;
    QTimer end_timer_;    ///< Polls until every control message sent before the process ended has been read.
    QTimer stop_timer_;   ///< Kills the engine if a stop takes longer than the stop timeout.
    QTimer drain_timer_;  ///< Keeps reading the data channel for a while after Finished.
    QTimer draw_timer_;   ///< Offers the run if the first frame set is not drawn completely in time.

    std::vector<EndingEngine> ending_;  ///< After the channels and the factory they use, so it is destroyed before them.
    std::uint64_t next_ending_id_ = 0;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_LIVE_SESSION_H_
