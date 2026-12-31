// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/engine_server.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "cli/console_sink.h"
#include "cli/data_channel_sink.h"
#include "cli/interrupt.h"
#include "cli/link_outbox.h"
#include "cli/parent_process.h"
#include "cli/run_common.h"
#include "cli/status_forwarder.h"
#include "cosim/cosim_error.h"
#include "cosim/run_control.h"
#include "engine/run_directory.h"
#include "engine/system_runner.h"
#include "link/engine_link.h"
#include "link/session_token.h"
#include "net/message_socket.h"
#include "report/reporter.h"
#include "ssp/ssd_system.h"
#include "version.h"

namespace vecosim::cli {

namespace {

using Clock = std::chrono::steady_clock;
namespace proto = link::proto;

constexpr const char* kSource = "vecosim-cli";

/// How the engine thread ended; written by it, read by the main thread after joining it.
struct EngineOutcome {
    std::optional<cosim::RunResult> result;  ///< No value: the run did not start.
    int exit_code = kExitRunFailed;
    std::vector<std::string> trace_files;
};

proto::ControlMessage StreamsLoaded(const std::string& name, const engine::SystemRunner& runner) {
    proto::ControlMessage message;
    proto::Loaded& loaded = *message.mutable_loaded();
    const cosim::RunSettings& settings = runner.Settings();
    loaded.set_system_name(name);
    *loaded.mutable_start_time() = link::ToProto(settings.start_time);
    if (settings.stop_time) {
        *loaded.mutable_stop_time() = link::ToProto(*settings.stop_time);
    }
    loaded.set_end_type(link::ToProto(settings.end_type));
    loaded.set_pacing(link::ToProto(settings.pacing));
    *loaded.mutable_base_period() = link::ToProto(runner.BasePeriod());
    for (const engine::VisualizedStream& stream : runner.VisualizedStreams()) {
        proto::StreamInfo& info = *loaded.add_streams();
        info.set_input(static_cast<std::uint32_t>(stream.input));
        info.set_producer_node(stream.producer_node);
        info.set_producer_port(stream.producer_port);
        info.set_message_type(stream.message_type);
        info.set_osi_version(stream.osi_version);
    }
    if (const std::optional<std::size_t> input = runner.GroundTruthInput()) {
        loaded.set_ground_truth_input(static_cast<std::uint32_t>(*input));
    }
    return message;
}

proto::ControlMessage StateMessage(const proto::EngineState state) {
    proto::ControlMessage message;
    message.mutable_state_changed()->set_state(state);
    return message;
}

/// The engine process of one GUI run; see Serve().
class EngineServer {
   public:
    EngineServer(CommandLine command_line, const std::vector<std::string>& arguments, const CliEnvironment& environment)
        : command_line_(std::move(command_line)), environment_(&environment), control_(command_line_.pacing.value_or(cosim::PacingMode::kRealTimeLimited), true) {
        reporter_.AddSink(std::make_shared<ConsoleSink>(*environment.out, *environment.err, MinimumSeverity(command_line_.verbosity)));
        log_ = OpenRunLog(reporter_, command_line_, arguments, environment);
    }

    ~EngineServer() {
        if (engine_.joinable()) {
            control_.Stop();
            engine_.join();
        }
    }

    EngineServer(const EngineServer&) = delete;
    EngineServer(EngineServer&&) = delete;
    EngineServer& operator=(const EngineServer&) = delete;
    EngineServer& operator=(EngineServer&&) = delete;

    int Execute() {
        const std::optional<link::SessionToken> token = ReadToken();
        if (!token) {
            return kExitConfigurationError;
        }
        if (command_line_.parent_pid && environment_->set_parent_death_signal && !SetParentDeathSignal(*command_line_.parent_pid)) {
            reporter_.Submit({report::Severity::kWarning, kSource, "The Vecosim GUI that started the engine has ended already.", "Start the simulation again in the GUI."});
            return kExitInterrupted;
        }
        if (!Connect()) {
            return kExitConfigurationError;
        }
        outbox_.Post(Hello(*token));
        reporter_.AddSink(std::make_shared<ForwardingSink>(outbox_));
        RemoveStaleRunDirectories(reporter_, *environment_);
        Loop();
        return Finish();
    }

   private:
    // Reads the session token from the environment into token_; reports a missing or invalid one.
    std::optional<link::SessionToken> ReadToken() {
        const char* text = environment_->lookup ? environment_->lookup(link::kSessionTokenVariable) : nullptr;
        token_ = text != nullptr ? link::SessionToken::FromHex(text) : std::nullopt;
        if (!token_) {
            reporter_.Submit({report::Severity::kError, kSource, std::string("The engine has no valid session token in ") + link::kSessionTokenVariable + ".",
                              "The command serve is used by the Vecosim GUI, which sets the token; to run a system yourself, use vecosim-cli run."});
        }
        return token_;
    }

    bool Connect() {
        try {
            factory_ = net::CreateZmqSocketFactory();
            socket_ = factory_->CreateEngineSocket(net::EngineSocket::kEngineControl);
            socket_->Connect(command_line_.control_endpoint);
            return true;
        } catch (const net::SocketError& error) {
            reporter_.Submit({report::Severity::kError, kSource, std::string("The engine cannot connect to the GUI: ") + error.what(), "Start the simulation again in the GUI."});
            return false;
        }
    }

    [[nodiscard]] proto::ControlMessage Hello(const link::SessionToken& token) const {
        proto::ControlMessage message;
        proto::Hello& hello = *message.mutable_hello();
        hello.set_token(token.Bytes());
        hello.set_protocol_version(link::kProtocolVersion);
        hello.set_vecosim_version(kVersion);
        hello.set_pid(engine::CurrentProcessId());
        hello.set_log_file(log_.u8string());
        return message;
    }

    // The main thread: commands in, messages out, until the run has ended (or ended before it was loaded).
    void Loop() {
        Clock::time_point next_parent_check = Clock::now();
        while (!engine_done_.load() && !ended_before_load_) {
            SendPending();
            ReceiveCommand();
            WatchStopRequests(next_parent_check);
            if (orphan_deadline_ && Clock::now() >= *orphan_deadline_) {
                EndAtOnce();
                return;
            }
        }
    }

    // False while messages wait; true when all are sent, or when the link failed and nothing can be sent any more.
    bool SendPending() {
        if (link_failed_) {
            return true;
        }
        try {
            return outbox_.SendPending([this](const proto::ControlMessage& message) { return socket_->Send(link::Encode(message)); });
        } catch (const std::exception& error) {
            link_failed_ = true;
            SubmitNoThrow(reporter_, {report::Severity::kError, kSource, std::string("The link to the GUI failed: ") + error.what(), "The run stops; start it again in the GUI."});
            RequestStop();
            return true;
        }
    }

    void ReceiveCommand() {
        if (link_failed_) {
            std::this_thread::sleep_for(kServePollInterval);
            return;
        }
        std::optional<std::string> bytes;
        try {
            bytes = socket_->Receive(kServePollInterval);
        } catch (const net::SocketError& error) {
            link_failed_ = true;
            reporter_.Submit({report::Severity::kError, kSource, std::string("The link to the GUI failed: ") + error.what(), "The run stops; start it again in the GUI."});
            RequestStop();
            return;
        }
        if (!bytes) {
            return;
        }
        const std::optional<proto::ControlMessage> message = link::DecodeControlMessage(*bytes);
        if (!message) {
            reporter_.Submit(
                {report::Severity::kWarning, kSource, "The engine received a command it cannot read; it is ignored.", "The GUI and the engine do not match; reinstall Vecosim."});
            return;
        }
        Handle(*message);
    }

    void Handle(const proto::ControlMessage& message) {
        switch (message.body_case()) {
            case proto::ControlMessage::kLoad:
                StartEngine();
                break;
            case proto::ControlMessage::kRun:
                control_.Resume();
                break;
            case proto::ControlMessage::kPause:
                control_.Pause();
                break;
            case proto::ControlMessage::kStep:
                Step(message.step());
                break;
            case proto::ControlMessage::kStop:
                RequestStop();
                break;
            case proto::ControlMessage::kSetPacing:
                control_.SetPacing(link::FromProto(message.set_pacing().pacing()));
                break;
            case proto::ControlMessage::kFrameSetDone:
                break;  // reserved for a lockstep with rendering
            default:
                reporter_.Submit({report::Severity::kWarning, kSource, "The engine received a message that is no command; it is ignored.",
                                  "The GUI and the engine do not match; reinstall Vecosim."});
                break;
        }
    }

    void StartEngine() {
        if (engine_.joinable()) {
            reporter_.Submit({report::Severity::kWarning, kSource, "The engine was asked to load the system a second time; it is ignored.", "Start a new engine for a new run."});
            return;
        }
        outbox_.Post(StateMessage(proto::ENGINE_STATE_LOADING));
        engine_ = std::thread([this] {
            EngineMain();
            engine_done_ = true;
        });
    }

    // The GUI names a visualizer input; the run control needs the visualizer's node and input.
    void Step(const proto::Step& step) {
        if (!step.has_input()) {
            control_.StepUntil(std::nullopt);
            return;
        }
        std::optional<cosim::PortIndex> target;
        {
            const std::lock_guard lock(ports_mutex_);
            if (!loaded_) {
                reporter_.Submit({report::Severity::kWarning, kSource, "The engine was asked to step before the system was loaded; it is ignored.", "Step once the run is ready."});
                return;
            }
            if (step.input() < visualizer_ports_.size()) {
                target = visualizer_ports_[step.input()];
            }
        }
        if (!target) {
            reporter_.Submit({report::Severity::kWarning, kSource, "The visualizer has no input " + std::to_string(step.input()) + "; the engine steps one tick instead.",
                              "Step to an input of the visualizer."});
        }
        control_.StepUntil(target);
    }

    void RequestStop() {
        control_.Stop();
        if (!engine_.joinable()) {
            ended_before_load_ = true;
            outcome_.exit_code = kExitInterrupted;
        }
    }

    void WatchStopRequests(Clock::time_point& next_parent_check) {
        if (environment_->stop_requested->load() && !stop_signal_seen_) {
            stop_signal_seen_ = true;
            RequestStop();
        }
        if (!command_line_.parent_pid || orphan_ || Clock::now() < next_parent_check) {
            return;
        }
        next_parent_check = Clock::now() + kParentWatchInterval;
        const bool running = environment_->is_process_running ? environment_->is_process_running(*command_line_.parent_pid) : engine::IsProcessRunning(*command_line_.parent_pid);
        if (running) {
            return;
        }
        orphan_ = true;
        reporter_.Submit({report::Severity::kWarning, kSource, "The Vecosim GUI (process " + std::to_string(*command_line_.parent_pid) + ") has ended; the run is stopped.",
                          "Start the simulation again in the GUI."});
        RequestStop();
        if (engine_.joinable()) {
            orphan_deadline_ = Clock::now() + kOrphanStopTimeout;
        }
    }

    // The GUI is gone and the run does not stop: an FMU hangs inside a call, which nothing but the end of the process
    // can interrupt. The traces stay readable up to their last flushed message.
    void EndAtOnce() {
        SubmitNoThrow(reporter_, {report::Severity::kError, kSource, "The run did not stop within 5 s after the GUI ended; the engine ends at once.",
                                  "An FMU may hang inside a call; the traces hold the messages up to now."});
        if (environment_->hard_exit) {
            environment_->hard_exit(kExitInterrupted);
        } else {
            std::_Exit(kExitInterrupted);
        }
    }

    int Finish() {
        if (engine_.joinable()) {
            engine_.join();
        }
        reporter_.FlushRepeats();
        proto::ControlMessage message;
        proto::Finished& finished = *message.mutable_finished();
        finished.set_result(outcome_.result ? link::ToProto(*outcome_.result) : proto::RUN_RESULT_UNSPECIFIED);
        finished.set_exit_code(outcome_.exit_code);
        for (const std::string& trace : outcome_.trace_files) {
            finished.add_trace_files(trace);
        }
        outbox_.Post(std::move(message));
        // Finished is the last message; the socket's linger delivers what ZeroMQ has queued when it closes.
        const Clock::time_point deadline = Clock::now() + kFinalSendTimeout;
        while (!SendPending() && Clock::now() < deadline) {
            std::this_thread::sleep_for(kServePollInterval);
        }
        return outcome_.exit_code;
    }

    // The engine thread: every FMU call, from loading to freeing. Never throws.
    void EngineMain() noexcept {
        try {
            LoadAndRun();
        } catch (const cosim::ReportedError& error) {
            SubmitNoThrow(reporter_, error.Report());
            outcome_.exit_code = kExitRunFailed;
        } catch (const std::exception& error) {
            SubmitNoThrow(reporter_,
                          {report::Severity::kError, command_line_.system.u8string(), std::string("The run failed: ") + error.what(), "See the log file for the messages before."});
            outcome_.exit_code = kExitRunFailed;
        } catch (...) {
            SubmitNoThrow(reporter_,
                          {report::Severity::kError, command_line_.system.u8string(), "The run failed for an unknown reason.", "See the log file for the messages before."});
            outcome_.exit_code = kExitRunFailed;
        }
    }

    void LoadAndRun() {
        std::optional<cosim::SystemModel> system;
        try {
            system = ssp::ReadSsd(command_line_.system, reporter_);
        } catch (const cosim::ReportedError& error) {
            reporter_.Submit(error.Report());
            outcome_.exit_code = kExitConfigurationError;
            return;
        }
        const std::string name = system->name;
        engine::EngineOptions options = EngineOptionsOf(command_line_, *environment_, false);
        options.visualizer_sink = [this] {
            std::unique_ptr<net::MessageSocket> socket = factory_->CreateEngineSocket(net::EngineSocket::kEngineData);
            socket->Connect(command_line_.data_endpoint);
            return std::make_unique<DataChannelSink>(std::move(socket), token_.value());
        };
        engine::SystemRunner runner(std::move(*system), std::move(options), reporter_);
        try {
            runner.Load();
        } catch (const cosim::ConfigurationError&) {
            outcome_.exit_code = kExitConfigurationError;  // reported by Load()
            return;
        }
        // The run starts with the resolved pacing: --pacing, else the system's, else Real-time limited.
        control_.SetPacing(runner.Settings().pacing);
        PublishVisualizerPorts(runner);
        outbox_.Post(StreamsLoaded(name, runner));
        // No Ready here: the nodes are initialized inside Run(), and initializing FMUs can take long (GPU sensor
        // models). Ready comes from the run control once every node is initialized and the run waits before its first
        // tick, so the GUI says "loading" until then rather than offering a run that cannot start yet.
        control_.SetObserver([this](const cosim::RunStatus& status) {
            for (proto::ControlMessage& message : forwarder_.OnStatus(status, Clock::now())) {
                outbox_.Post(std::move(message));
            }
        });
        const cosim::RunResult result = runner.Run(control_);
        control_.SetObserver(nullptr);
        if (std::optional<proto::ControlMessage> progress = forwarder_.FinalProgress()) {
            outbox_.Post(std::move(*progress));
        }
        outcome_.result = result;
        for (const std::filesystem::path& trace : runner.TracePaths()) {
            outcome_.trace_files.push_back(trace.u8string());
        }
        outcome_.exit_code = ReportRunEnd(reporter_, name, result);
    }

    void PublishVisualizerPorts(const engine::SystemRunner& runner) {
        std::vector<cosim::PortIndex> ports;
        for (std::size_t input = 0;; ++input) {
            const std::optional<cosim::PortIndex> port = runner.VisualizerInputPort(input);
            if (!port) {
                break;
            }
            ports.push_back(*port);
        }
        const std::lock_guard lock(ports_mutex_);
        visualizer_ports_ = std::move(ports);
        loaded_ = true;
    }

    CommandLine command_line_;
    const CliEnvironment* environment_;
    LinkOutbox outbox_;
    report::Reporter reporter_;  // after the outbox, so its forwarding sink never outlives it
    std::filesystem::path log_;
    std::optional<link::SessionToken> token_;
    cosim::RunControl control_;
    std::unique_ptr<net::SocketFactory> factory_;  // before the sockets, which it must outlive
    std::unique_ptr<net::MessageSocket> socket_;
    StatusForwarder forwarder_;  // engine thread only
    EngineOutcome outcome_;      // engine thread until it is done; main thread before Load and after joining it
    std::mutex ports_mutex_;
    std::vector<cosim::PortIndex> visualizer_ports_;  // guarded by ports_mutex_
    bool loaded_ = false;                             // guarded by ports_mutex_
    std::atomic<bool> engine_done_ {false};
    bool ended_before_load_ = false;
    bool stop_signal_seen_ = false;
    bool orphan_ = false;
    bool link_failed_ = false;
    std::optional<Clock::time_point> orphan_deadline_;
    std::thread engine_;  // last: joined before everything it uses is destroyed
};

}  // namespace

int Serve(CommandLine command_line, const std::vector<std::string>& arguments, const CliEnvironment& environment) {
    EngineServer server(std::move(command_line), arguments, environment);
    return server.Execute();
}

}  // namespace vecosim::cli
