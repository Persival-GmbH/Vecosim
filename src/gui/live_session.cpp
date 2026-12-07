// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/live_session.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iterator>
#include <ratio>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSignalBlocker>
#include <QTimer>

#include "gui/engine_process.h"
#include "gui/settings_store.h"
#include "link/engine_link.h"
#include "osi/osi_message_type.h"
#include "platform/engine_executable.h"
#include "report/log_location.h"
#include "ssp/model_directory.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_reader.h"

namespace vecosim::gui {

namespace {

constexpr const char* kEngineSource = "engine";

// Reads the system for what only the GUI needs (the model base folder). The engine checks the system and reports its
// problems, so they are not repeated here; that the GUI cannot read it is reported as an Info.
std::optional<ssp::SsdDocument> ReadSystem(const QString& ssd, report::Reporter& reporter) {
    const std::filesystem::path path = std::filesystem::u8path(ssd.toStdString());
    std::optional<ssp::SsdDocument> document;
    try {
        const std::ifstream file(path, std::ios::binary);
        if (file) {
            std::ostringstream text;
            text << file.rdbuf();
            document = ssp::ParseSsd(text.str(), ssp::SsdDirectory(path), path.filename().u8string()).document;
        }
    } catch (const std::exception&) {
        document.reset();
    }
    if (!document) {
        reporter.Submit({report::Severity::kInfo, path.filename().u8string(),
                         "The view cannot read the system's parameters; relative model references are resolved against the system's folder.",
                         "Check that the system file is readable and valid; the engine reports its problems."});
    }
    return document;
}

constexpr double kNanosecondsPerSecond = 1e9;

// How often the end of the engine process is checked against the control channel, and how long that may take.
constexpr std::chrono::milliseconds kEndPoll {20};
constexpr std::chrono::milliseconds kEndDeadline {2000};
// Empty polls of the control channel after the process ended before every earlier message counts as read.
constexpr std::uint64_t kQuietPolls = 2;

// After Finished, the data channel is read this much longer: Finished is last on the control channel only.
constexpr std::chrono::milliseconds kDrainTimeout {2000};

// The end of the engine log that is searched for the crash line.
constexpr std::streamoff kLogTailSize = std::streamoff {64} * 1024;

qint64 Nanoseconds(const cosim::Rational& time) { return std::llround(time.ToDouble() * kNanosecondsPerSecond); }

std::filesystem::path DefaultEngineLocation() {
#ifdef VECOSIM_BUILD_ENGINE_PATH
    const std::filesystem::path build_tree_engine = std::filesystem::u8path(VECOSIM_BUILD_ENGINE_PATH);
#else
    const std::filesystem::path build_tree_engine;
#endif
    return platform::FindEngineExecutable(std::filesystem::u8path(QCoreApplication::applicationDirPath().toStdString()), build_tree_engine,
                                          [](const char* name) { return std::getenv(name); });  // NOLINT(concurrency-mt-unsafe): read on the GUI thread only
}

std::string ReadTail(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    file.seekg(size > kLogTailSize ? size - kLogTailSize : 0);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

link::proto::ControlMessage Command(void (*set)(link::proto::ControlMessage&)) {
    link::proto::ControlMessage message;
    set(message);
    return message;
}

QString PacingArgument(const cosim::PacingMode pacing) { return pacing == cosim::PacingMode::kUnlimited ? QStringLiteral("unlimited") : QStringLiteral("realtime"); }

// A duration for messages, e.g. "5 s" or "0.5 s".
std::string Seconds(const std::chrono::milliseconds duration) {
    std::ostringstream text;
    text << static_cast<double>(duration.count()) / static_cast<double>(std::milli::den) << " s";
    return text.str();
}

// The Warning for an engine that was ended (Close()) and had not stopped within the stop timeout.
report::Report KilledEndingEngineReport(const std::chrono::milliseconds timeout) {
    return {report::Severity::kWarning, kEngineSource, "The engine did not stop within " + Seconds(timeout) + " and was ended at once.",
            "A component may hang inside a call; its trace files may be incomplete."};
}

}  // namespace

LiveSession::LiveSession(std::shared_ptr<report::Reporter> reporter, QObject* parent) : QObject(parent), reporter_(std::move(reporter)), locator_(DefaultEngineLocation) {
    qRegisterMetaType<data::Frame>();
    end_timer_.setInterval(kEndPoll);
    connect(&end_timer_, &QTimer::timeout, this, &LiveSession::CheckProcessEnd);
    stop_timer_.setSingleShot(true);
    // A coarse timer may fire up to 5 % early; the engine gets its full stop timeout.
    stop_timer_.setTimerType(Qt::PreciseTimer);
    connect(&stop_timer_, &QTimer::timeout, this, &LiveSession::OnStopTimeout);
    drain_timer_.setSingleShot(true);
    drain_timer_.setInterval(kDrainTimeout);
    connect(&drain_timer_, &QTimer::timeout, this, [this] {
        TakeFrames();
        receiver_.reset();
    });
    draw_timer_.setSingleShot(true);
    connect(&draw_timer_, &QTimer::timeout, this, &LiveSession::OnFrameDrawTimeout);
}

LiveSession::~LiveSession() {
    // The owner may be half destroyed already (e.g. the main window), so nothing is emitted any more.
    const QSignalBlocker blocker(this);
    Close();
    WaitForEndingEngines();
}

void LiveSession::SetEngineLocator(EngineLocator locator) { locator_ = std::move(locator); }

void LiveSession::SetSessionLog(std::filesystem::path session_log) { session_log_ = std::move(session_log); }

void LiveSession::SetStopTimeout(const std::chrono::milliseconds timeout) { stop_timeout_ = timeout; }

void LiveSession::SetFrameDrawTimeout(const std::chrono::milliseconds timeout) { frame_draw_timeout_ = timeout; }

void LiveSession::SetGpuPreference(const platform::GpuPreference preference) { gpu_ = preference; }

void LiveSession::SetSettings(QSettings* settings) {
    settings_ = settings;
    if (settings_ == nullptr) {
        return;
    }
    if (const auto pacing = LoadPacingChoice(*settings_)) {
        pacing_choice_ = pacing;
        if (!IsOpen()) {
            pacing_ = *pacing;
        }
    }
}

void LiveSession::Open(const QString& ssd, const bool run_when_ready, const std::optional<cosim::PacingMode> system_pacing) {
    Close();
    ssd_ = ssd;
    system_pacing_ = system_pacing;
    if (system_pacing_) {
        pacing_ = *system_pacing_;
    }
    StartRun();
    if (run_when_ready && machine_.State() == link::RunState::kStarting) {
        run_when_ready_ = true;
        emit StateChanged();
    }
}

void LiveSession::Play() {
    switch (machine_.State()) {
        case link::RunState::kReady:
        case link::RunState::kPaused:
            SendCommand(Command([](auto& message) { message.mutable_run(); }));
            break;
        case link::RunState::kPreparing:
            // The run starts once the first frame set is drawn completely.
            run_when_ready_ = true;
            emit StateChanged();
            break;
        case link::RunState::kFinished:
        case link::RunState::kFailed:
        case link::RunState::kCrashed:
            // One engine per run: a new one starts only when the last one has ended and its end was handled.
            if (IsOpen() && EngineDone()) {
                StartRun();
                run_when_ready_ = true;
            }
            break;
        default:
            break;
    }
}

void LiveSession::Pause() {
    if (run_when_ready_ && Commands().pause && !machine_.Commands().pause) {
        // Play was pressed before the run was ready: it is withdrawn.
        run_when_ready_ = false;
        emit StateChanged();
        return;
    }
    if (machine_.Commands().pause) {
        SendCommand(Command([](auto& message) { message.mutable_pause(); }));
    }
}

void LiveSession::Step() {
    if (!machine_.Commands().step) {
        return;
    }
    link::proto::ControlMessage message;
    link::proto::Step& step = *message.mutable_step();
    if (ground_truth_input_) {
        step.set_input(*ground_truth_input_);
    }
    SendCommand(std::move(message));
}

void LiveSession::Stop() {
    if (!machine_.Commands().stop) {
        return;
    }
    run_when_ready_ = false;
    if (machine_.State() == link::RunState::kStarting) {
        // Before its Hello, the engine cannot receive Stop: it has loaded nothing yet, so it is simply ended.
        expected_end_ = true;
        ApplyEvent(link::StopRequested {}, "Stop");
        if (process_ != nullptr) {
            process_->Kill();
        } else if (start_deferred_) {
            // No engine was started yet: the run ends at once.
            start_deferred_ = false;
            ApplyEvent(link::ProcessEnded {}, "end of process");
        }
        emit StateChanged();
        return;
    }
    SendCommand(Command([](auto& message) { message.mutable_stop(); }));
    ApplyEvent(link::StopRequested {}, "Stop");
    stop_timer_.start(stop_timeout_);
    emit StateChanged();
}

void LiveSession::SetPacing(const cosim::PacingMode pacing) {
    pacing_choice_ = pacing;
    if (settings_ != nullptr) {
        SavePacingChoice(*settings_, pacing);
    }
    const bool changed = pacing != pacing_;
    pacing_ = pacing;
    if (Commands().pacing) {
        link::proto::ControlMessage message;
        message.mutable_set_pacing()->set_pacing(link::ToProto(pacing));
        SendCommand(std::move(message));
    }
    if (changed) {
        emit StateChanged();
    }
}

void LiveSession::Close() {
    stop_timer_.stop();
    end_timer_.stop();
    drain_timer_.stop();
    draw_timer_.stop();
    run_when_ready_ = false;
    start_deferred_ = false;
    ReleaseProcess();
    EndLink();
    receiver_.reset();
    ++generation_;
    pending_end_.reset();
    const bool changed = machine_.State() != link::RunState::kNone || IsOpen();
    machine_ = link::RunStateMachine {};
    model_.Clear();
    streams_.clear();
    producer_nodes_.clear();
    document_.reset();
    model_base_directory_.clear();
    frame_counts_.clear();
    ground_truth_input_.reset();
    ground_truth_frame_received_ = false;
    stop_time_.reset();
    ssd_.clear();
    system_pacing_.reset();
    // The user's pacing choice stays for the following runs, also of other systems.
    pacing_ = pacing_choice_.value_or(cosim::PacingMode::kRealTimeLimited);
    if (changed) {
        emit StateChanged();
    }
}

bool LiveSession::IsEngineActive() const { return process_ != nullptr && process_->IsRunning(); }

bool LiveSession::EngineDone() const { return !IsEngineActive() && !pending_end_; }

link::LiveControlsState LiveSession::Commands() const { return link::LiveControlsState::For({machine_.State(), IsOpen(), EngineDone(), run_when_ready_}); }

void LiveSession::ReleaseProcess() {
    if (process_ == nullptr) {
        return;
    }
    EngineProcess* process = std::exchange(process_, nullptr);
    // The engine is ended on purpose; its end is neither reported nor shown as a crash.
    process->disconnect(this);
    if (!process->IsRunning()) {
        // Ended already; deleted later, since this may run inside one of its own signals (e.g. a slot of StateChanged).
        process->deleteLater();
        return;
    }
    // Before its Hello the engine cannot receive Stop (it has loaded nothing yet), so it is simply ended.
    const bool reachable = client_ && machine_.State() != link::RunState::kStarting;
    if (reachable) {
        client_->Send(Command([](auto& message) { message.mutable_stop(); }));
    } else {
        process->Kill();
    }
    // The engine keeps its channels until it has ended: the control channel delivers Stop, and the data channel lets it
    // finish its last sends instead of waiting for them. Their notifications belong to an older run.
    const std::uint64_t id = ++next_ending_id_;
    ending_.push_back({id, process, std::move(client_), std::move(receiver_), std::chrono::steady_clock::now() + stop_timeout_});
    // Queued: the process object is deleted in ForgetEndingEngine(), never inside its own signal. A start that fails
    // after this point ends the engine as well.
    connect(process, &EngineProcess::Ended, this, [this, id] { ForgetEndingEngine(id); }, Qt::QueuedConnection);
    connect(process, &EngineProcess::FailedToStart, this, [this, id] { ForgetEndingEngine(id); }, Qt::QueuedConnection);
    if (reachable) {
        // An engine that does not stop in time is killed; the timer ends with the process object.
        QTimer::singleShot(stop_timeout_, Qt::PreciseTimer, process, [this, process, timeout = stop_timeout_] {
            if (process->IsRunning()) {
                reporter_->Submit(KilledEndingEngineReport(timeout));
                process->Kill();
            }
        });
    }
}

void LiveSession::ForgetEndingEngine(const std::uint64_t id) {
    const auto it = std::find_if(ending_.begin(), ending_.end(), [id](const EndingEngine& engine) { return engine.id == id; });
    if (it == ending_.end()) {
        return;
    }
    EndingEngine engine = std::move(*it);
    ending_.erase(it);
    // What the engine reported while it stopped; its state changes belong to a run that is over.
    if (engine.client) {
        for (const link::ControlReceipt& receipt : engine.client->TakeReceipts()) {
            if (receipt.message && receipt.message->has_report()) {
                reporter_->Submit(link::FromProto(receipt.message->report()));
            }
        }
    }
    // Joins the threads of its channels (both poll with short timeouts and never block on a send); the factory they use
    // outlives them.
    engine.receiver.reset();
    engine.client.reset();
    delete engine.process;  // NOLINT(cppcoreguidelines-owning-memory): direct delete of a finished Qt child
    if (start_deferred_ && ending_.empty()) {
        start_deferred_ = false;
        Launch();
    }
}

void LiveSession::WaitForEndingEngines() {
    // Only when the session ends (e.g. with the application): the window is closed already, so waiting freezes nothing.
    for (EndingEngine& engine : ending_) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(engine.deadline - std::chrono::steady_clock::now());
        if (!engine.process->WaitForEnd(std::max(remaining, std::chrono::milliseconds {0}))) {
            reporter_->Submit(KilledEndingEngineReport(stop_timeout_));
        }
        // Kills an engine that still runs and reaps it.
        engine.process->disconnect(this);
        delete engine.process;  // NOLINT(cppcoreguidelines-owning-memory): direct delete of a Qt child
        engine.process = nullptr;
    }
    ending_.clear();
}

std::optional<data::StreamId> LiveSession::GroundTruthStream() const {
    if (!ground_truth_input_) {
        return std::nullopt;
    }
    const auto it = streams_.find(*ground_truth_input_);
    return it != streams_.end() ? std::optional<data::StreamId>(it->second) : std::nullopt;
}

qint64 LiveSession::EngineProcessId() const { return process_ != nullptr ? process_->ProcessId() : 0; }

void LiveSession::StartRun() {
    // The previous engine has ended (Play() starts a new run only then); its process object and channels are replaced.
    ReleaseProcess();
    EndLink();
    drain_timer_.stop();
    draw_timer_.stop();
    TakeFrames();
    receiver_.reset();
    ++generation_;
    pending_end_.reset();
    expected_end_ = false;
    run_when_ready_ = false;
    ApplyEvent(link::EngineStarted {}, "start");
    emit StateChanged();
    if (!ending_.empty()) {
        // An engine this session ended is still stopping and may still write the same traces; the run waits for it.
        start_deferred_ = true;
        return;
    }
    Launch();
}

void LiveSession::Launch() {
    const quint64 generation = generation_;

    engine_ = locator_ ? locator_() : std::filesystem::path();
    if (engine_.empty()) {
        FailStart({report::Severity::kError, kEngineSource, "The engine vecosim-cli was not found, so the system cannot be run.",
                   "Reinstall Vecosim. In a build folder, build the target vecosim-cli, or set the environment variable VECOSIM_ENGINE to the engine executable."});
        return;
    }
    token_ = link::SessionToken::Random();
    try {
        if (!factory_) {
            factory_ = net::CreateZmqSocketFactory();
        }
        client_ = std::make_unique<link::EngineLinkClient>(*factory_, *token_, engine_.u8string(), [this, generation] {
            QMetaObject::invokeMethod(
                this,
                [this, generation] {
                    if (generation == generation_) {
                        ProcessReceipts();
                    }
                },
                Qt::QueuedConnection);
        });
        std::unique_ptr<net::MessageSocket> data_socket = factory_->CreateEngineSocket(net::EngineSocket::kGuiData);
        data_socket->Bind("tcp://127.0.0.1:*");
        receiver_ = std::make_unique<link::EngineStreamReceiver>(std::move(data_socket), *token_, reporter_, [this, generation] {
            QMetaObject::invokeMethod(
                this,
                [this, generation] {
                    if (generation == generation_) {
                        TakeFrames();
                    }
                },
                Qt::QueuedConnection);
        });
    } catch (const std::exception& error) {
        FailStart({report::Severity::kError, kEngineSource, std::string("The link to the engine cannot be set up: ") + error.what(),
                   "Restart Vecosim; if this repeats, check the firewall settings for connections on 127.0.0.1."});
        return;
    }

    ++run_;
    engine_log_ = session_log_.empty() ? std::filesystem::path() : report::EngineLogPath(session_log_, run_);
    QStringList arguments {QStringLiteral("serve"),        ssd_,
                           QStringLiteral("--control"),    QString::fromStdString(client_->Endpoint()),
                           QStringLiteral("--data"),       QString::fromStdString(receiver_->Endpoint()),
                           QStringLiteral("--parent-pid"), QString::number(QCoreApplication::applicationPid())};
    // The pacing stored in the system wins, and the engine resolves it; only for a system without one, the user's
    // last choice is passed, else the engine runs in Real time.
    if (!system_pacing_ && pacing_choice_) {
        arguments << QStringLiteral("--pacing") << PacingArgument(*pacing_choice_);
    }
    if (!engine_log_.empty()) {
        arguments << QStringLiteral("--log-file") << QString::fromStdString(engine_log_.u8string());
    }
    // The token goes through the environment, where other users cannot read it.
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QString::fromLatin1(link::kSessionTokenVariable), QString::fromStdString(token_->Hex()));
    // The engine follows the GUI's GPU choice; nothing is set for the system default.
    for (const auto& [name, value] : platform::EngineGpuEnvironment(gpu_)) {
        environment.insert(QString::fromStdString(name), QString::fromStdString(value));
    }

    process_ = new EngineProcess(reporter_, this);  // NOLINT(cppcoreguidelines-owning-memory): owned by its Qt parent
    connect(process_, &EngineProcess::FailedToStart, this, [this](const QString& reason) {
        process_->disconnect(this);
        FailStart({report::Severity::kError, kEngineSource, "The engine \"" + engine_.u8string() + "\" could not be started: " + reason.toStdString(),
                   "Check that the file is the engine of this Vecosim and may be executed; reinstall Vecosim if needed."});
    });
    connect(process_, &EngineProcess::Ended, this, &LiveSession::OnProcessEnded);
    reporter_->Submit({report::Severity::kInfo, QFileInfo(ssd_).fileName().toStdString(), "Starting the engine \"" + engine_.u8string() + "\" for this system.",
                       engine_log_.empty() ? std::string() : "Its log is \"" + engine_log_.u8string() + "\"."});
    process_->Start(engine_, arguments, environment);
}

void LiveSession::FailStart(const report::Report& report) {
    reporter_->Submit(report);
    EndLink();
    receiver_.reset();
    ApplyEvent(link::EngineStartFailed {}, "start failure");
    emit StateChanged();
}

void LiveSession::SendCommand(link::proto::ControlMessage message) {
    if (client_) {
        client_->Send(std::move(message));
    }
}

void LiveSession::ProcessReceipts() {
    if (!client_) {
        return;
    }
    for (const link::ControlReceipt& receipt : client_->TakeReceipts()) {
        if (receipt.problem) {
            reporter_->Submit(*receipt.problem);
            if (receipt.problem->severity == report::Severity::kError) {
                // The engine cannot be used (wrong version, unreadable message): it is ended, its end is no crash.
                expected_end_ = true;
                if (process_ != nullptr) {
                    process_->Kill();
                }
                continue;
            }
        }
        if (receipt.message) {
            HandleMessage(*receipt.message);
        }
    }
}

void LiveSession::HandleMessage(const link::proto::ControlMessage& message) {
    using Body = link::proto::ControlMessage;
    switch (message.body_case()) {
        case Body::kHello:
            engine_log_ = message.hello().log_file().empty() ? engine_log_ : std::filesystem::u8path(message.hello().log_file());
            ApplyEvent(link::HelloReceived {}, "Hello");
            SendCommand(Command([](auto& load) { load.mutable_load(); }));
            break;
        case Body::kLoaded:
            HandleLoaded(message.loaded());
            break;
        case Body::kStateChanged: {
            const auto time = link::FromProto(message.state_changed().time());
            const link::RunState before = machine_.State();
            ApplyEvent(link::StateChangedReceived {message.state_changed().state()}, "StateChanged");
            if (time) {
                EmitProgress(*time, 0.0);
            }
            if (before == link::RunState::kLoading && machine_.State() == link::RunState::kReady) {
                StartPreparation();
            }
            OnReadyMaybe(before);
            break;
        }
        case Body::kProgress:
            if (const auto time = link::FromProto(message.progress().time())) {
                EmitProgress(*time, message.progress().real_time_factor());
            }
            return;
        case Body::kReport: {
            // Repeated reports: the engine forwards the first occurrence, and later the total; the first one is counted already.
            const std::uint64_t occurrences = message.report().occurrences();
            reporter_->Submit(link::FromProto(message.report()), occurrences > 1 ? static_cast<std::size_t>(occurrences - 1) : 1);
            return;
        }
        case Body::kFinished:
            HandleFinished(message.finished());
            break;
        default:
            reporter_->Submit({report::Severity::kWarning, kEngineSource, "The engine sent a message the GUI does not expect; it was ignored.",
                               "The engine may belong to another Vecosim version; reinstall Vecosim if this repeats."});
            return;
    }
    emit StateChanged();
}

void LiveSession::UpdateModelBaseDirectory() {
    if (ssd_.isEmpty()) {
        model_base_directory_.clear();
        return;
    }
    const std::filesystem::path ssd_directory = ssp::ToFilesystemPath(ssp::SsdDirectory(std::filesystem::u8path(ssd_.toStdString())));
    const auto ground_truth = model_.GroundTruthSource();
    const auto node = ground_truth ? producer_nodes_.find(*ground_truth) : producer_nodes_.end();
    model_base_directory_ = document_ && node != producer_nodes_.end() ? ssp::ModelBaseDirectory(*document_, node->second, ssd_directory) : ssd_directory;
}

void LiveSession::StartPreparation() {
    // Without a ground-truth source there is nothing to draw first.
    if (!ground_truth_input_ || streams_.count(*ground_truth_input_) == 0) {
        return;
    }
    ground_truth_frame_received_ = false;
    ApplyEvent(link::PreparationStarted {}, "preparation");
    link::proto::ControlMessage message;
    message.mutable_step()->set_input(*ground_truth_input_);
    SendCommand(std::move(message));
}

void LiveSession::OnReadyMaybe(const link::RunState before) {
    if (machine_.State() == link::RunState::kReady && before != link::RunState::kReady && run_when_ready_) {
        run_when_ready_ = false;
        SendCommand(Command([](auto& run) { run.mutable_run(); }));
    }
}

void LiveSession::FrameSetDrawn() {
    if (machine_.State() != link::RunState::kPreparing || !ground_truth_frame_received_) {
        return;
    }
    draw_timer_.stop();
    const link::RunState before = machine_.State();
    ApplyEvent(link::PreparationDone {}, "preparation");
    OnReadyMaybe(before);
    emit StateChanged();
}

void LiveSession::OnFrameDrawTimeout() {
    if (machine_.State() != link::RunState::kPreparing || !ground_truth_frame_received_) {
        return;
    }
    reporter_->Submit({report::Severity::kWarning, QFileInfo(ssd_).fileName().toStdString(),
                       "The first frame was not drawn completely within " + Seconds(frame_draw_timeout_) + "; the run is offered anyway.",
                       "The scene may still be loading models, textures or the sky; they appear as soon as they are loaded. The log names assets that cannot be "
                       "loaded."});
    FrameSetDrawn();
}

void LiveSession::SetGroundTruthStream(const data::StreamId id) {
    if (!model_.SetGroundTruthSource(id)) {
        return;
    }
    for (const auto& [input, stream] : streams_) {
        if (stream == id) {
            ground_truth_input_ = input;
        }
    }
    UpdateModelBaseDirectory();
    if (const data::Frame* frame = model_.CurrentFrame(id)) {
        emit FrameChanged(*frame);
    }
}

void LiveSession::SetStreamVisible(const data::StreamId id, const bool visible) {
    model_.SetStreamVisible(id, visible);
    if (const auto ground_truth = model_.GroundTruthSource()) {
        if (const data::Frame* frame = model_.CurrentFrame(*ground_truth)) {
            emit FrameChanged(*frame);
        }
    }
}

void LiveSession::HandleLoaded(const link::proto::Loaded& loaded) {
    ApplyEvent(link::LoadedReceived {}, "Loaded");
    start_time_ = link::FromProto(loaded.start_time()).value_or(cosim::Rational {});
    pacing_ = link::FromProto(loaded.pacing());
    stop_time_ = loaded.has_stop_time() ? link::FromProto(loaded.stop_time()) : std::nullopt;
    ground_truth_input_ = loaded.has_ground_truth_input() ? std::optional<std::uint32_t>(loaded.ground_truth_input()) : std::nullopt;
    // A new run replaces the streams; the last frames of the previous run stay visible until new ones arrive.
    model_.Clear();
    streams_.clear();
    frame_counts_.clear();
    const std::vector<link::proto::StreamInfo> streams(loaded.streams().begin(), loaded.streams().end());
    // Listed in the order of the visualizer's inputs; the producer names the stream.
    producer_nodes_.clear();
    for (const auto& stream : streams) {
        const osi::OsiMessageType type = osi::MessageTypeFromName(stream.message_type()).value_or(osi::OsiMessageType::kSensorData);
        const std::string producer = stream.producer_node() + "." + stream.producer_port();
        const data::StreamId id = model_.AddStream(producer, type, producer);
        streams_[stream.input()] = id;
        producer_nodes_[id] = stream.producer_node();
    }
    document_ = ReadSystem(ssd_, *reporter_);
    if (ground_truth_input_ && streams_.count(*ground_truth_input_) != 0) {
        model_.SetGroundTruthSource(streams_.at(*ground_truth_input_));
    }
    UpdateModelBaseDirectory();
    if (receiver_) {
        receiver_->SetStreams(streams);
    }
    const QString name = QString::fromStdString(loaded.system_name());
    if (streams.empty()) {
        reporter_->Submit({report::Severity::kInfo, loaded.system_name(), "The system has no visualizer, so the 3D view stays empty; its results are written by its trace writers.",
                           "To see the system's streams, connect them to the inputs OSMPIn[1], OSMPIn[2], ... of a visualizer component."});
    }
    EmitProgress(start_time_, 0.0);
    emit SystemLoaded(name, !streams.empty());
}

void LiveSession::HandleFinished(const link::proto::Finished& finished) {
    ApplyEvent(link::FinishedReceived {link::FromProto(finished.result())}, "Finished");
    stop_timer_.stop();
    // Data may still arrive after Finished (a separate socket); it is read for a while.
    drain_timer_.start();
    QStringList traces;
    std::string list;
    for (const std::string& trace : finished.trace_files()) {
        traces << QString::fromStdString(trace);
        list += "\n" + trace;
    }
    if (!traces.isEmpty()) {
        reporter_->Submit({report::Severity::kInfo, QFileInfo(ssd_).fileName().toStdString(), "The run wrote " + std::to_string(traces.size()) + " trace file(s):" + list,
                           "Open one with File > Traces of the Last Run, or with Open Trace in the status bar."});
    }
    emit TracesWritten(traces);
}

void LiveSession::ApplyEvent(const link::LinkEvent& event, const char* what) {
    if (!machine_.OnEvent(event)) {
        reporter_->Submit({report::Severity::kWarning, kEngineSource,
                           std::string("The engine's ") + what + " came in the state " + std::string(link::ToString(machine_.State())) + " and was ignored.",
                           "The engine may belong to another Vecosim version; reinstall Vecosim if this repeats."});
    }
}

void LiveSession::TakeFrames() {
    if (!receiver_) {
        return;
    }
    if (receiver_->Failed() && IsEngineActive() && !expected_end_) {
        // The data channel failed (reported by the receiver): the engine would soon wait for it forever.
        expected_end_ = true;
        process_->Kill();
    }
    std::optional<link::FrameSetUpdate> update = receiver_->TakeUpdate();
    if (!update) {
        return;
    }
    // The messages in the order received keep the streams in step with the ground-truth source.
    bool frame_set_complete = false;
    for (auto& message : update->messages) {
        const auto stream = streams_.find(message.input);
        if (stream == streams_.end()) {
            continue;
        }
        data::Frame frame {frame_counts_[message.input]++, Nanoseconds(message.frame.time), std::move(message.frame.data)};
        frame_set_complete = model_.AddFrame(stream->second, std::move(frame)) || frame_set_complete;
    }
    const auto ground_truth = model_.GroundTruthSource();
    const data::Frame* frame = ground_truth ? model_.CurrentFrame(*ground_truth) : nullptr;
    if (frame_set_complete && frame != nullptr) {
        const bool first = !ground_truth_frame_received_;
        ground_truth_frame_received_ = true;
        if (first && machine_.State() == link::RunState::kPreparing && wait_for_drawing_) {
            // The run is offered at the latest after the frame draw timeout, even if the view never completes it. Only
            // the preparation's frame counts: StartPreparation() resets the flag, so its first frame starts the timer.
            draw_timer_.start(frame_draw_timeout_);
        }
        emit FrameChanged(*frame);
        if (!wait_for_drawing_) {
            FrameSetDrawn();
        }
    }
}

void LiveSession::OnProcessEnded(const int exit_code, const bool crashed) {
    // The engine exits right after Finished, which may still wait in the control channel: the end is applied once the
    // channel has been quiet.
    pending_end_ = PendingEnd {link::EngineExit {exit_code, crashed}, client_ ? client_->EmptyPolls() : 0, std::chrono::steady_clock::now() + kEndDeadline};
    end_timer_.start();
    CheckProcessEnd();
}

void LiveSession::CheckProcessEnd() {
    if (!pending_end_) {
        end_timer_.stop();
        return;
    }
    ProcessReceipts();
    // An engine that exited by itself said Finished before; only the deadline ends the wait for it. After a crash
    // nothing more is expected, so a quiet control channel is enough.
    const bool waiting_for_finished = IsWaitingForEngine();
    const bool done = pending_end_->exit.crashed ? !client_ || client_->EmptyPolls() >= pending_end_->empty_polls + kQuietPolls : !waiting_for_finished;
    if (!done && std::chrono::steady_clock::now() < pending_end_->deadline) {
        return;
    }
    ProcessReceipts();
    end_timer_.stop();
    stop_timer_.stop();
    const link::EngineExit exit = pending_end_->exit;
    pending_end_.reset();
    const link::RunState before = machine_.State();
    ApplyEvent(link::ProcessEnded {exit.exit_code, exit.crashed}, "end of process");
    if (machine_.State() == link::RunState::kCrashed && before != link::RunState::kCrashed && !expected_end_) {
        ReportCrash(exit);
    }
    EndLink();
    if (!drain_timer_.isActive()) {
        // No Finished: what arrived is kept, nothing more will come.
        TakeFrames();
        receiver_.reset();
    }
    emit StateChanged();
}

bool LiveSession::IsWaitingForEngine() const {
    switch (machine_.State()) {
        case link::RunState::kStarting:
        case link::RunState::kLoading:
        case link::RunState::kPreparing:
        case link::RunState::kReady:
        case link::RunState::kRunning:
        case link::RunState::kPaused:
        case link::RunState::kStopping:
            return client_ != nullptr && !expected_end_;
        default:
            return false;
    }
}

void LiveSession::OnStopTimeout() {
    if (process_ == nullptr || !process_->IsRunning() || machine_.State() != link::RunState::kStopping) {
        return;
    }
    reporter_->Submit({report::Severity::kError, kEngineSource, "The engine did not stop within " + Seconds(stop_timeout_) + " and was ended at once.",
                       "A component may hang inside a call; its trace files may be incomplete. Details are in " +
                           (engine_log_.empty() ? std::string("the log") : "the engine log \"" + engine_log_.u8string() + "\"") + "."});
    expected_end_ = true;
    ApplyEvent(link::StopTimedOut {}, "stop timeout");
    process_->Kill();
    emit StateChanged();
}

void LiveSession::ReportCrash(const link::EngineExit& exit) {
    std::optional<link::CrashLine> line;
    if (process_ != nullptr) {
        line = link::FindCrashLine(process_->CapturedStderr().toStdString());
    }
    if (!line && !engine_log_.empty()) {
        line = link::FindCrashLine(ReadTail(engine_log_));
    }
    reporter_->Submit(link::EngineCrashReport(line, exit, engine_log_));
}

void LiveSession::EndLink() { client_.reset(); }

void LiveSession::EmitProgress(const cosim::Rational& time, const double real_time_factor) {
    emit ProgressChanged(Nanoseconds(time), stop_time_ ? Nanoseconds(*stop_time_) : -1, real_time_factor);
}

}  // namespace vecosim::gui
