// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// The live session with the real engine `vecosim-cli serve` and Vecosim's test FMUs:
// the lifecycle, a runtime error, a crash of the engine, a missing engine, and the main window's session rules.

#include "gui/live_session.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QMenu>
#include <QProcess>
#include <QRadioButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#ifndef _WIN32
#include <cerrno>
#include <csignal>

#include <sys/types.h>
#endif

#include "cli/cli_test_support.h"
#include "gui/main_window.h"
#include "gui/orchestration_tab.h"
#include "gui/playback_bar.h"
#include "gui/scene_view.h"
#include "gui/settings_store.h"
#include "gui/streams_panel.h"
#include "report/reporter.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_writer.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::gui {

namespace {

using link::RunState;

// Long enough for loading the FMUs under the sanitizers.
constexpr int kWaitMilliseconds = 30000;

// How long a state is watched to see that it stays.
constexpr int kSettleMilliseconds = 300;

// The argument that makes this executable hold an engine for the death test (see main()).
constexpr const char* kEngineHolderArgument = "--engine-holder";

std::filesystem::path Engine() { return std::filesystem::u8path(VECOSIM_CLI_EXECUTABLE); }

// A reporter that collects every report.
std::shared_ptr<report::Reporter> CollectingReporter(const std::shared_ptr<test::CollectingSink>& sink) {
    auto reporter = std::make_shared<report::Reporter>();
    reporter->AddSink(sink);
    return reporter;
}

bool HasReport(const test::CollectingSink& sink, const report::Severity severity, const std::string& source_part, const std::string& message_part) {
    const auto reports = sink.Reports();
    return std::any_of(reports.begin(), reports.end(), [&](const report::Report& report) {
        return report.severity == severity && report.source.find(source_part) != std::string::npos && report.message.find(message_part) != std::string::npos;
    });
}

std::size_t CountErrors(const test::CollectingSink& sink, const std::string& source) {
    std::size_t count = 0;
    for (const auto& report : sink.Reports()) {
        count += report.severity == report::Severity::kError && report.source == source ? 1 : 0;
    }
    return count;
}

// Waits until a condition holds, processing events meanwhile (QTRY_* would be far beyond clang-tidy's complexity limit).
bool Eventually(const std::function<bool()>& condition) { return QTest::qWaitFor(condition, kWaitMilliseconds); }

QString Ssd(const std::filesystem::path& ssd) { return QString::fromStdString(ssd.u8string()); }

std::string ReadFile(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// Opens a system in the Orchestration tab and runs it waiting for Play at the start (MainWindow::RunStart::kPaused).
bool StartPaused(MainWindow& window, const QString& ssd) { return window.OpenSystem(ssd) && window.RunSystem(MainWindow::RunStart::kPaused); }

#ifndef _WIN32
// Whether a process has ended: it does not exist anymore, or is a zombie waiting for its new parent.
bool ProcessEnded(const qint64 pid) {
    if (kill(static_cast<pid_t>(pid), 0) != 0) {
        return true;
    }
    std::ifstream stat("/proc/" + std::to_string(pid) + "/stat");
    std::string text((std::istreambuf_iterator<char>(stat)), std::istreambuf_iterator<char>());
    const auto end_of_name = text.rfind(')');
    return end_of_name != std::string::npos && end_of_name + 2 < text.size() && text[end_of_name + 2] == 'Z';
}

// Whether a child process has ended and was reaped: it does not exist anymore, not even as a zombie.
bool ProcessGone(const qint64 pid) { return kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH; }
#endif

// The action of the playback bar with an object name, e.g. "play_pause_action".
QAction* PlaybackAction(const MainWindow& window, const QString& name) {
    for (QAction* action : window.findChild<PlaybackBar*>()->Actions()) {
        if (action->objectName() == name) {
            return action;
        }
    }
    return nullptr;
}

// Lets the engine hang: runs until the sensor (hang_at) stops sending and a little longer.
bool WaitUntilHanging(LiveSession& session, const QSignalSpy& frames) {
    if (!QTest::qWaitFor([&] { return frames.count() >= 1 && session.State() == link::RunState::kRunning; }, kWaitMilliseconds)) {
        return false;
    }
    QTest::qWait(kSettleMilliseconds);
    return session.State() == link::RunState::kRunning;
}

}  // namespace

class LiveSessionTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        temp_ = std::make_unique<test::TempDirectory>();
        sink_ = std::make_shared<test::CollectingSink>();
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        temp_.reset();
    }

    void OpenLoadsTheSystemAndWaitsUntilPlay() {
        // Opening loads, checks and initializes the system, then waits paused at the start time.
        auto session = Session();
        const QSignalSpy loaded(session.get(), &LiveSession::SystemLoaded);

        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "1")));

        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QCOMPARE(loaded.count(), 1);
        QVERIFY(loaded.at(0).at(1).toBool());
        QCOMPARE(session->Model().Streams().size(), std::size_t {2});
        QVERIFY(session->GroundTruthStream().has_value());
        QVERIFY(session->Commands().play);
        QVERIFY(session->Commands().step);
        QVERIFY(!session->Commands().pause);
        QVERIFY(session->IsEngineActive());
    }

    void TheRunIsOfferedOnlyAfterTheFirstFrameSetIsDrawn() {
        // Readiness gate: one step produces the first frame set; Ready only after it was drawn; an early Play waits.
        auto session = Session();
        session->SetWaitForDrawing(true);
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        const QSignalSpy progress(session.get(), &LiveSession::ProgressChanged);

        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600")));

        QVERIFY(Eventually([&] { return frames.count() == 1 && session->State() == RunState::kPreparing; }));
        QTest::qWait(kSettleMilliseconds);
        QCOMPARE(session->State(), RunState::kPreparing);
        QVERIFY(session->Commands().play);
        QVERIFY(!session->Commands().step);
        const data::FrameSet first = session->Model().Snapshot();
        QVERIFY(first.ground_truth.has_value());
        QCOMPARE(first.streams.size(), std::size_t {2});

        session->Play();
        QTest::qWait(kSettleMilliseconds);
        QCOMPARE(session->State(), RunState::kPreparing);
        QCOMPARE(frames.count(), 1);

        session->FrameSetDrawn();

        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));
        QVERIFY(Eventually([&] { return frames.count() > 1; }));
    }

    void ReadyAfterTheFirstFrameSetWithoutAnEarlyPlay() {
        auto session = Session();
        session->SetWaitForDrawing(true);
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600")));
        QVERIFY(Eventually([&] { return session->State() == RunState::kPreparing && session->Model().Snapshot().ground_truth.has_value(); }));

        session->FrameSetDrawn();

        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QTest::qWait(kSettleMilliseconds);
        QCOMPARE(session->State(), RunState::kReady);
        QVERIFY(session->Commands().step);
    }

    void TheFrameSetsHoldEveryStreamOfTheVisualizer() {
        // The ground-truth source's frame and the sensor's frame, with the producers as names.
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "600"));

        const data::FrameSet frame_set = session->Model().Snapshot();

        QCOMPARE(frame_set.streams.size(), std::size_t {2});
        QCOMPARE(frame_set.streams[0].stream.producer, std::string("source.OSMPSensorViewOut"));
        QCOMPARE(frame_set.streams[1].stream.producer, std::string("sensor.OSMPSensorDataOut"));
        QCOMPARE(frame_set.streams[1].age, std::int64_t {0});
        QCOMPARE(session->ModelBaseDirectory(), std::filesystem::path(Folder()).lexically_normal());

        // Switching the ground-truth source changes the composition and the target of Step.
        const data::StreamId sensor = frame_set.streams[1].stream.id;
        session->SetGroundTruthStream(sensor);
        QCOMPARE(session->GroundTruthStream(), std::optional<data::StreamId>(sensor));
        QCOMPARE(session->Model().Snapshot().streams[0].stream.id, sensor);
        session->SetStreamVisible(sensor, false);
        QCOMPARE(session->Model().Snapshot().streams.size(), std::size_t {1});
    }

    void ARealTimeRunKeepsUpWithRealTime() {
        // Regression check: with a GUI that keeps up, a run paced to real time takes as long as its simulated time and
        // reports a real-time factor near 1.00 (the view never slows the engine).
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        auto* session = window.GetLiveSession();
        double last_factor = 0.0;
        connect(session, &LiveSession::ProgressChanged, this, [&last_factor](qint64 /*time*/, qint64 /*end_time*/, const double factor) {
            if (factor > 0.0) {
                last_factor = factor;
            }
        });
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "2"))));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QElapsedTimer clock;
        clock.start();

        session->Play();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        const double seconds = static_cast<double>(clock.elapsed()) / 1000.0;
        QVERIFY2(seconds > 1.8 && seconds < 4.0, qPrintable(QStringLiteral("%1 s").arg(seconds)));
        QVERIFY2(last_factor > 0.9 && last_factor < 1.1, qPrintable(QStringLiteral("factor %1").arg(last_factor)));
    }

    void TheStreamsSectionListsTheStreamsAndDrivesTheView() {
        // The Streams section at the top of the left menu, with the ground-truth choice and visibility.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        window.SetConfirmer([](const QString& /*title*/, const QString& /*question*/) { return true; });
        auto* session = window.GetLiveSession();
        auto* panel = window.findChild<StreamsPanel*>();
        QVERIFY(panel != nullptr);
        QVERIFY(panel->isHidden());
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "600"))));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));

        QVERIFY(!panel->isHidden());
        QCOMPARE(panel->StreamCount(), 2);
        const std::vector<data::StreamInfo> streams = session->Model().Streams();
        QCOMPARE(panel->ChosenGroundTruth(), std::optional<data::StreamId>(streams[0].id));
        QCOMPARE(panel->AgeLabel(streams[1].id)->text(), QStringLiteral("+0 ms"));

        panel->ChooseGroundTruth(streams[1].id);
        QCOMPARE(session->GroundTruthStream(), std::optional<data::StreamId>(streams[1].id));
        panel->VisibilityBox(streams[0].id)->click();
        QVERIFY(!session->Model().Streams()[0].visible);
        QVERIFY(session->Model().Snapshot().ground_truth_visible);
        // Hiding the ground-truth source hides its 3D scene; it stays the ground-truth source.
        panel->VisibilityBox(streams[1].id)->click();
        QVERIFY(!session->Model().Snapshot().ground_truth_visible);
        QCOMPARE(session->GroundTruthStream(), std::optional<data::StreamId>(streams[1].id));
        QCOMPARE(panel->ChosenGroundTruth(), std::optional<data::StreamId>(streams[1].id));

        // A trace has a single stream: the section disappears.
        window.OpenTrace(QString::fromStdString((temp_->Path() / "missing_sd.osi").u8string()));
        QVERIFY(panel->isHidden());
    }

    void PlayRunsToTheEndAndKeepsTheLastFrame() {
        auto session = Session();
        QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        const QSignalSpy traces(session.get(), &LiveSession::TracesWritten);
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1"));

        session->Play();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kCompleted));
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
        QVERIFY(Eventually([&] { return frames.count() >= 2; }));
        // The view shows the newest frame; the times only grow.
        const auto last = qvariant_cast<data::Frame>(frames.last().at(0));
        QVERIFY(last.time > qvariant_cast<data::Frame>(frames.first().at(0)).time);
        QVERIFY(last.data != nullptr);
        QVERIFY(session->Model().CurrentFrame(*session->GroundTruthStream()) != nullptr);
        QCOMPARE(traces.count(), 1);
        QCOMPARE(traces.at(0).at(0).toStringList().size(), 1);
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {0});
        QVERIFY(session->Commands().play);
    }

    void StopEndsTheRunCleanly() {
        auto session = Session();
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "600"));
        session->Play();
        QVERIFY(Eventually([&] { return frames.count() >= 1; }));

        session->Stop();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kInterrupted));
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
        QVERIFY(session->Model().CurrentFrame(*session->GroundTruthStream()) != nullptr);
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {0});
    }

    void StepRunsToTheNextGroundTruthFrameAndPauses() {
        // Next frame in a live run.
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "600"));
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        const std::int64_t first_time = session->Model().Snapshot().ground_truth->time;

        session->Step();

        QVERIFY(Eventually([&] { return frames.count() == 1; }));
        QVERIFY(qvariant_cast<data::Frame>(frames.last().at(0)).time > first_time);
        QVERIFY(Eventually([&] { return session->State() == RunState::kPaused; }));
        session->Step();
        QVERIFY(Eventually([&] { return frames.count() == 2; }));
    }

    void PlayAfterTheEndStartsANewRun() {
        // One engine process per run; Play after the end runs the system again from the start.
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1/2"));
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
        // The first run's trace gets an earlier timestamp, so the second run's trace has another name even within the
        // same second.
        const auto first_traces = cli::test::Traces(Folder() / "output");
        QCOMPARE(first_traces.size(), std::size_t {1});
        std::filesystem::rename(first_traces.front(), first_traces.front().parent_path() / ("20000101T000000Z" + first_traces.front().filename().u8string().substr(16)));
        QSignalSpy frames(session.get(), &LiveSession::FrameChanged);

        session->Play();

        QVERIFY(Eventually([&] { return session->State() != RunState::kFinished; }));
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QVERIFY(Eventually([&] { return frames.count() >= 1; }));
        QCOMPARE(qvariant_cast<data::Frame>(frames.first().at(0)).index, std::size_t {0});
        QVERIFY(std::filesystem::exists(temp_->Path() / "vecosim_test_engine2.log"));
        // The second run kept the recording of the first one.
        QCOMPARE(cli::test::Traces(Folder() / "output").size(), std::size_t {2});
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kCompleted));
    }

    void ARuntimeErrorIsForwardedAndTheRunFails() {
        // The engine's Error keeps its source and reaches the GUI's reporter (and so the error dialog).
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1", {engine::test::RealParameter("error_at", 0.3)}));

        session->Play();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kFailed));
        QVERIFY(HasReport(*sink_, report::Severity::kError, "sensor", ""));
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {0});
    }

    void ACrashOfTheEngineIsReportedAndTheFramesStay() {
        // The GUI stays alive, reports one Error with the crash line and the engine log, keeps the frames.
        auto session = Session();
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1", {engine::test::RealParameter("crash_at", 0.3)}));

        session->Play();

        QVERIFY(Eventually([&] { return session->State() == RunState::kCrashed; }));
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {1});
        QVERIFY(HasReport(*sink_, report::Severity::kError, "engine", "sensor: fmi2DoStep at t = "));
        bool names_log = false;
        for (const auto& report : sink_->Reports()) {
            names_log = names_log || (report.source == "engine" && report.hint.find(session->EngineLog().u8string()) != std::string::npos);
        }
        QVERIFY(names_log);
        QVERIFY(!session->EngineLog().empty());
        QVERIFY(frames.count() >= 1);
        QVERIFY(session->Model().CurrentFrame(*session->GroundTruthStream()) != nullptr);
        QVERIFY(session->Commands().play);
    }

    void AMissingEngineIsReportedWithAHint() {
        auto session = Session();
        session->SetEngineLocator([] { return std::filesystem::path(); });

        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "1")));

        QCOMPARE(session->State(), RunState::kFailed);
        QVERIFY(HasReport(*sink_, report::Severity::kError, "engine", "vecosim-cli was not found"));
        QVERIFY(!session->IsEngineActive());
    }

    void AnEngineThatCannotStartIsReported() {
        auto session = Session();
        const std::filesystem::path not_executable = temp_->Path() / "not_an_engine.txt";
        std::ofstream(not_executable) << "text";
        session->SetEngineLocator([not_executable]() -> std::filesystem::path { return std::filesystem::u8path(not_executable.u8string()); });

        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "1")));

        QVERIFY(Eventually([&] { return session->State() == RunState::kFailed; }));
        QVERIFY(HasReport(*sink_, report::Severity::kError, "engine", "could not be started"));
    }

    void ClosingAnEngineThatFailsToStartForgetsIt() {
        // An engine whose start fails after Close() must not keep the next run waiting.
        auto session = Session();
        const std::filesystem::path not_executable = temp_->Path() / "not_an_engine.txt";
        std::ofstream(not_executable) << "text";
        session->SetEngineLocator([not_executable]() -> std::filesystem::path { return std::filesystem::u8path(not_executable.u8string()); });
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "1")));

        session->Close();

        QVERIFY(Eventually([&] { return session->EndingEngineCount() == 0; }));
        session->SetEngineLocator(Engine);
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "1")));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
    }

    void ASystemThatCannotBeLoadedFails() {
        auto session = Session();
        const std::filesystem::path ssd = temp_->Path() / "broken.ssd";
        std::ofstream(ssd) << "<not an ssd/>";

        session->Open(Ssd(ssd));

        QVERIFY(Eventually([&] { return session->State() == RunState::kFailed; }));
        QVERIFY(sink_->Count(report::Severity::kError) >= 1);
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {0});
    }

    void ASystemWhoseFmuCannotBeInitializedIsNeverOfferedAsReady() {
        // The engine says Ready only after every node is initialized, so a failing initialization goes from Loading to
        // Failed; the status bar never says "Ready" for a run that cannot start.
        auto session = Session();
        std::vector<RunState> states;
        connect(session.get(), &LiveSession::StateChanged, this, [&states, &session] { states.push_back(session->State()); });

        session->Open(Ssd(cli::test::WriteTestSystem(Folder(), std::string("1"), {cosim::ParameterValue {"fail_initialization", true, false}})));

        QVERIFY(Eventually([&] { return session->State() == RunState::kFailed; }));
        QVERIFY(std::find(states.begin(), states.end(), RunState::kLoading) != states.end());
        QVERIFY(std::find(states.begin(), states.end(), RunState::kReady) == states.end());
        QVERIFY(HasReport(*sink_, report::Severity::kError, "sensor", ""));
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
    }

    void ASystemWithoutAVisualizerIsReadyAfterItsInitialization() {
        // Without a visualizer there is no first frame to prepare, so Ready follows the initialization directly.
        auto session = Session();
        const QSignalSpy loaded(session.get(), &LiveSession::SystemLoaded);

        session->Open(Ssd(cli::test::WriteTestSystem(Folder(), std::string("1"))));

        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QCOMPARE(loaded.count(), 1);
        QVERIFY(!loaded.at(0).at(1).toBool());
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kCompleted));
    }

    void CloseEndsARunningEngine() {
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "600"));
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));

        session->Close();

        QVERIFY(!session->IsEngineActive());
        QVERIFY(!session->IsOpen());
        QCOMPARE(session->State(), RunState::kNone);
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {0});
    }

    void CloseBeforeTheEnginesHelloEndsItAtOnce() {
        // Review H2: before its Hello the engine cannot receive Stop, so closing must not wait for the stop timeout.
        auto session = Session();
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600")));
        QCOMPARE(session->State(), RunState::kStarting);
        const auto start = std::chrono::steady_clock::now();

        session->Close();

        QVERIFY(std::chrono::steady_clock::now() - start < LiveSession::kDefaultStopTimeout);
        QVERIFY(!session->IsEngineActive());
        QCOMPARE(sink_->Count(report::Severity::kWarning), std::size_t {0});
        QCOMPARE(sink_->Count(report::Severity::kError), std::size_t {0});
    }

    void StopBeforeTheEnginesHelloEndsItWithoutError() {
        auto session = Session();
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600")));
        QCOMPARE(session->State(), RunState::kStarting);

        session->Stop();

        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));
        QVERIFY(Eventually([&] { return session->State() == RunState::kCrashed; }));
        QVERIFY(session->EndedOnPurpose());
        QCOMPARE(sink_->Count(report::Severity::kError), std::size_t {0});
        QVERIFY(session->Commands().play);
    }

    void PlayIsOfferedOnlyOnceTheEngineHasEnded() {
        // Review H1: one engine per run; a new run never overlaps the end of the last one.
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1/2"));
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));

        QCOMPARE(session->Commands().play, !session->IsEngineActive());
        QVERIFY(Eventually([&] { return session->Commands().play; }));
        QVERIFY(!session->IsEngineActive());
    }

    void OpeningATraceWhileRunningAsksAndEndsTheEngine() {
        // A trace and a live system are not shown together; a running system is only ended after confirmation.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        window.GetLiveSession()->SetSessionLog(temp_->Path() / "vecosim_test.log");
        int questions = 0;
        bool answer = false;
        window.SetConfirmer([&questions, &answer](const QString& /*title*/, const QString& /*question*/) {
            ++questions;
            return answer;
        });
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "600"))));
        auto* session = window.GetLiveSession();
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QVERIFY(window.findChild<PlaybackBar*>()->IsLiveMode());
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));

        window.OpenTrace(QString::fromStdString((temp_->Path() / "missing_sd.osi").u8string()));
        QCOMPARE(questions, 1);
        QVERIFY(session->IsEngineActive());

        answer = true;
        window.OpenTrace(QString::fromStdString((temp_->Path() / "missing_sd.osi").u8string()));

        QCOMPARE(questions, 2);
        QVERIFY(!session->IsEngineActive());
        QVERIFY(!session->IsOpen());
        QVERIFY(!window.findChild<PlaybackBar*>()->IsLiveMode());
    }

    void TheLiveControlsOfThePlaybackBarRunTheSystem() {
        // Play/Pause and Stop of the playback bar drive the run.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "600"))));
        auto* session = window.GetLiveSession();
        auto* bar = window.findChild<PlaybackBar*>();
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));

        emit bar->PlayPauseRequested();
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));
        emit bar->PlayPauseRequested();
        QVERIFY(Eventually([&] { return session->State() == RunState::kPaused; }));
        emit bar->StopRequested();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kInterrupted));
    }

    void RunSelectsTheVisualizationTabRunsAtOnceAndLocksTheSystem() {
        // Open shows the system without an engine; Run selects Visualization, runs at once and
        // locks the Orchestration tab until the run has ended.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        auto* session = window.GetLiveSession();
        auto* tab = window.GetOrchestrationTab();
        QVERIFY(window.OpenSystem(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600"))));
        QVERIFY(window.ShowsOrchestration());
        QVERIFY(!session->IsOpen());
        QCOMPARE(session->State(), RunState::kNone);
        QVERIFY(tab->RunAction()->isEnabled());
        QVERIFY(!tab->StopAction()->isEnabled());

        tab->RunAction()->trigger();

        // The run starts once the FMU interfaces are read (their problems could refuse it).
        QVERIFY(Eventually([&] { return tab->IsLocked(); }));
        QVERIFY(!window.ShowsOrchestration());
        QVERIFY(!tab->LockBanner()->isHidden());
        QVERIFY(!tab->RunAction()->isEnabled());
        QVERIFY(tab->StopAction()->isEnabled());
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));
        QVERIFY(tab->IsLocked());

        tab->StopAction()->trigger();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QVERIFY(!tab->IsLocked());
        QVERIFY(tab->LockBanner()->isHidden());
        QVERIFY(tab->RunAction()->isEnabled());
    }

    void RunWithUnsavedChangesAsksToSaveAndRunsTheSavedFile() {
        // Edit, save when asked, run; the canvas is locked while running and editable afterwards.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        std::vector<QString> titles;
        bool save = false;
        window.SetConfirmer([&](const QString& title, const QString& /*question*/) {
            titles.push_back(title);
            return save;
        });
        auto* session = window.GetLiveSession();
        auto* tab = window.GetOrchestrationTab();
        const std::filesystem::path ssd = cli::test::WriteVisualizerSystem(Folder(), "600");
        QVERIFY(window.OpenSystem(Ssd(ssd)));
        QVERIFY(Eventually([&] { return tab->InterfacesComplete(); }));
        QVERIFY(tab->RenameComponent("sensor", "lidar"));
        QVERIFY(tab->IsModified());

        // Cancelled: nothing runs and the file stays as it was.
        QVERIFY(!window.RunSystem());
        QCOMPARE(titles.size(), std::size_t {1});
        QCOMPARE(titles[0], QStringLiteral("Save changes before running?"));
        QVERIFY(!session->IsOpen());
        QVERIFY(ReadFile(ssd).find("lidar") == std::string::npos);

        save = true;
        const QSignalSpy frames(session, &LiveSession::FrameChanged);
        QVERIFY(window.RunSystem());

        QVERIFY(!tab->IsModified());
        QVERIFY(ReadFile(ssd).find(R"(name="lidar")") != std::string::npos);
        QVERIFY(Eventually([&] { return frames.count() > 0; }));
        QVERIFY(!window.ShowsOrchestration());
        QVERIFY(tab->IsLocked());
        QVERIFY(!tab->AddBuiltIn(cosim::NodeKind::kTraceWriter, QPointF(0, 0)));
        QVERIFY(!tab->UndoAction()->isEnabled());
        // The run's streams come from the saved file: the renamed sensor sends.
        const auto streams = session->Model().Streams();
        QVERIFY(std::any_of(streams.begin(), streams.end(), [](const auto& stream) { return stream.producer.find("lidar") != std::string::npos; }));

        tab->StopAction()->trigger();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QVERIFY(!tab->IsLocked());
        QVERIFY(tab->AddBuiltIn(cosim::NodeKind::kTraceWriter, QPointF(0, 0)));
        QVERIFY(tab->IsModified());
        // A saved system runs without asking.
        titles.clear();
        QVERIFY(tab->Undo());
        QVERIFY(!tab->IsModified());
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));  // the last engine has ended
        QVERIFY(window.RunSystem());
        QVERIFY(titles.empty());
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));
        tab->StopAction()->trigger();
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
    }

    void ThePacingSwitchReachesTheEngine() {
        // A 5 s system paced to real time; switched to Unlimited in the playback bar, it finishes much faster.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        auto* session = window.GetLiveSession();
        auto* box = window.findChild<QComboBox*>(QStringLiteral("pacing"));
        QVERIFY(box != nullptr);
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "5"))));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QCOMPARE(session->Pacing(), cosim::PacingMode::kRealTimeLimited);
        QVERIFY(box->isEnabled());
        QElapsedTimer clock;
        clock.start();
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));

        box->setCurrentIndex(box->findText(QStringLiteral("Unlimited")));
        emit box->activated(box->currentIndex());

        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        const double seconds = static_cast<double>(clock.elapsed()) / 1000.0;
        QVERIFY2(seconds < 4.0, qPrintable(QStringLiteral("%1 s").arg(seconds)));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kCompleted));
    }

    void ThePacingChoiceAppliesToTheNextRun() {
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1"));
        session->SetPacing(cosim::PacingMode::kUnlimited);
        session->Play();
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished && session->Commands().play; }));
        QElapsedTimer clock;
        clock.start();

        session->Play();

        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning || session->State() == RunState::kFinished; }));
        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(session->Result(), std::optional<cosim::RunResult>(cosim::RunResult::kCompleted));
    }

    void ThePacingChoiceSurvivesOpeningAnotherSystem() {
        // The user's choice applies to every following run, also of another system.
        auto session = Session();
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(temp_->Path() / "first", "1"));
        session->SetPacing(cosim::PacingMode::kUnlimited);

        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(temp_->Path() / "second", "1"));

        // Loaded reports the pacing the engine runs with, so the choice was passed with --pacing.
        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
        session->Close();
        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
    }

    void ThePacingChoiceIsRestoredFromTheSettings() {
        // The choice is remembered in the settings and applies to a new session, e.g. after a restart.
        QSettings settings(QString::fromStdString((temp_->Path() / "settings.ini").u8string()), QSettings::IniFormat);
        {
            auto session = Session();
            session->SetSettings(&settings);
            QCOMPARE(session->Pacing(), cosim::PacingMode::kRealTimeLimited);
            session->SetPacing(cosim::PacingMode::kUnlimited);
        }
        QCOMPARE(LoadPacingChoice(settings), std::optional<cosim::PacingMode>(cosim::PacingMode::kUnlimited));

        auto session = Session();
        session->SetSettings(&settings);
        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "1"));

        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
    }

    void ThePacingStoredInTheSystemIsTheInitialPacing() {
        // The system's stored pacing wins over the remembered choice, which applies to systems
        // without one.
        MainWindow window(CollectingReporter(sink_));
        auto* session = window.GetLiveSession();
        session->SetEngineLocator(Engine);
        session->SetPacing(cosim::PacingMode::kRealTimeLimited);  // the remembered choice
        const std::filesystem::path ssd = cli::test::WriteVisualizerSystem(Folder(), "1");
        report::Reporter reporter;
        ssp::SsdDocument document = ssp::ReadSsdDocument(ssd, reporter);
        document.experiment.pacing = cosim::PacingMode::kUnlimited;
        ssp::WriteSsdDocument(document, ssd);
        QVERIFY(ReadFile(ssd).find("pacing=\"unlimited\"") != std::string::npos);

        QVERIFY(StartPaused(window, Ssd(ssd)));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QCOMPARE(session->Pacing(), cosim::PacingMode::kUnlimited);
        auto* box = window.findChild<QComboBox*>(QStringLiteral("pacing"));
        QVERIFY(box != nullptr);
        QCOMPARE(box->currentText(), QStringLiteral("Unlimited"));
        session->Close();
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));

        // Without a stored pacing, the remembered choice applies again.
        const std::filesystem::path plain = cli::test::WriteVisualizerSystem(temp_->Path() / "plain", "1");
        QVERIFY(StartPaused(window, Ssd(plain)));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QCOMPARE(session->Pacing(), cosim::PacingMode::kRealTimeLimited);
        session->Close();
    }

    void TheRunIsOfferedAnywayAfterTheFrameDrawTimeout() {
        // A view that never completes the first frame set (e.g. an asset that loads forever) delays the run at most until
        // the frame draw timeout; a Play pressed meanwhile starts it then.
        auto session = Session();
        session->SetWaitForDrawing(true);
        session->SetFrameDrawTimeout(std::chrono::milliseconds {2000});
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600")));
        QVERIFY(Eventually([&] { return session->State() == RunState::kPreparing && session->Model().Snapshot().ground_truth.has_value(); }));
        session->Play();
        QVERIFY(session->Commands().pause);
        QVERIFY(!session->Commands().play);
        QCOMPARE(sink_->Count(report::Severity::kWarning), std::size_t {0});

        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));
        QVERIFY(HasReport(*sink_, report::Severity::kWarning, "system.ssd", "was not drawn completely within 2 s"));
        QCOMPARE(sink_->Count(report::Severity::kWarning), std::size_t {1});
    }

    void PauseWithdrawsAPlayQueuedWhilePreparing() {
        auto session = Session();
        session->SetWaitForDrawing(true);
        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "600")));
        QVERIFY(Eventually([&] { return session->State() == RunState::kPreparing && session->Model().Snapshot().ground_truth.has_value(); }));
        session->Play();
        QVERIFY(session->Commands().pause);

        session->Pause();
        session->FrameSetDrawn();

        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QTest::qWait(kSettleMilliseconds);
        QCOMPARE(session->State(), RunState::kReady);
    }

    void StopKillsAHangingEngineAfterTheStopTimeout() {
#ifdef _WIN32
        QSKIP("Needs POSIX process control (kill, /proc), which this test uses to check the engine process.");
#else
        // An FMU hangs inside fmi2DoStep; Stop waits 5 s, kills the engine and says so; no zombie stays.
        auto session = Session();
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "600", {engine::test::RealParameter("hang_at", 0.3)}));
        session->Play();
        QVERIFY(WaitUntilHanging(*session, frames));
        const qint64 pid = session->EngineProcessId();
        QVERIFY(pid > 0);
        QElapsedTimer clock;
        clock.start();

        session->Stop();

        QCOMPARE(session->State(), RunState::kStopping);
        QVERIFY(Eventually([&] { return session->State() == RunState::kCrashed; }));
        QVERIFY2(clock.elapsed() >= 4900, qPrintable(QString::number(clock.elapsed())));
        QVERIFY(HasReport(*sink_, report::Severity::kError, "engine", "did not stop within 5 s"));
        QCOMPARE(CountErrors(*sink_, "engine"), std::size_t {1});
        QVERIFY(session->EndedOnPurpose());
        QVERIFY(Eventually([&] { return ProcessGone(pid); }));
        QVERIFY(session->Model().CurrentFrame(*session->GroundTruthStream()) != nullptr);
        QVERIFY(Eventually([&] { return session->Commands().play; }));
#endif
    }

    void ClosingTheWindowWithAHangingEngineReturnsAtOnce() {
#ifdef _WIN32
        QSKIP("Needs POSIX process control (kill, /proc), which this test uses to check the engine process.");
#else
        // A closed window must not freeze while a hanging engine is ended; it is killed after the stop timeout anyway.
        auto window = std::make_unique<MainWindow>(CollectingReporter(sink_));
        window->GetLiveSession()->SetEngineLocator(Engine);
        auto* session = window->GetLiveSession();
        const QSignalSpy frames(session, &LiveSession::FrameChanged);
        window->SetConfirmer([](const QString& /*title*/, const QString& /*question*/) { return true; });
        QVERIFY(StartPaused(*window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "600", {engine::test::RealParameter("hang_at", 0.3)}))));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        session->Play();
        QVERIFY(WaitUntilHanging(*session, frames));
        const qint64 pid = session->EngineProcessId();
        QElapsedTimer clock;
        clock.start();

        QCloseEvent close;
        QApplication::sendEvent(window.get(), &close);

        QVERIFY(close.isAccepted());
        QVERIFY2(clock.elapsed() < 1000, qPrintable(QString::number(clock.elapsed())));
        QVERIFY(!session->IsEngineActive());
        QCOMPARE(session->EndingEngineCount(), std::size_t {1});
        QVERIFY(!ProcessGone(pid));
        QVERIFY(Eventually([&] { return session->EndingEngineCount() == 0; }));
        QVERIFY(ProcessGone(pid));
        QVERIFY(HasReport(*sink_, report::Severity::kWarning, "engine", "did not stop within 5 s"));
        window.reset();
#endif
    }

    void DestroyingTheSessionEndsAHangingEngine() {
#ifdef _WIN32
        QSKIP("Needs POSIX process control (kill, /proc), which this test uses to check the engine process.");
#else
        // The application quits: the session waits at most for the stop timeout, then kills and reaps the engine.
        auto session = Session();
        session->SetStopTimeout(std::chrono::milliseconds {1000});
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        OpenAndWaitUntilReady(*session, cli::test::WriteVisualizerSystem(Folder(), "600", {engine::test::RealParameter("hang_at", 0.3)}));
        session->Play();
        QVERIFY(WaitUntilHanging(*session, frames));
        const qint64 pid = session->EngineProcessId();
        session->Close();
        QElapsedTimer clock;
        clock.start();

        session.reset();

        QVERIFY2(clock.elapsed() < 3000, qPrintable(QString::number(clock.elapsed())));
        QVERIFY(ProcessGone(pid));
#endif
    }

    void OpeningASystemWhileTheLastEngineEndsWaitsForIt() {
#ifdef _WIN32
        QSKIP("Needs POSIX process control (kill, /proc), which this test uses to check the engine process.");
#else
        // One engine per window at a time: the new run starts once the ended engine has ended, so both never write the
        // same traces.
        auto session = Session();
        session->SetStopTimeout(std::chrono::milliseconds {1000});
        const QSignalSpy frames(session.get(), &LiveSession::FrameChanged);
        const std::filesystem::path hanging = cli::test::WriteVisualizerSystem(temp_->Path() / "hanging", "600", {engine::test::RealParameter("hang_at", 0.3)});
        OpenAndWaitUntilReady(*session, hanging);
        session->Play();
        QVERIFY(WaitUntilHanging(*session, frames));

        session->Open(Ssd(cli::test::WriteVisualizerSystem(Folder(), "1")));

        QCOMPARE(session->State(), RunState::kStarting);
        QCOMPARE(session->EngineProcessId(), qint64 {0});
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QCOMPARE(session->EndingEngineCount(), std::size_t {0});
#endif
    }

    void AfterARunTheWrittenTracesAreListedAndOpenOne() {
        // File > Traces of the Last Run and the status bar's "Open Trace" list the traces of the run.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        auto* session = window.GetLiveSession();
        auto* menu = window.findChild<QMenu*>(QStringLiteral("last_run_traces"));
        QVERIFY(menu != nullptr);
        QVERIFY(!menu->isEnabled());
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "1"))));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));

        session->Play();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QCOMPARE(window.LastRunTraces().size(), 1);
        const std::vector<std::filesystem::path> traces = cli::test::Traces(Folder() / "output");
        QCOMPARE(traces.size(), std::size_t {1});
        QCOMPARE(std::filesystem::path(window.LastRunTraces().front().toStdString()), traces.front());
        QVERIFY(menu->isEnabled());
        QCOMPARE(menu->actions().size(), 1);
        QCOMPARE(menu->actions().front()->text(), QString::fromStdString(traces.front().filename().u8string()));
        auto* button = window.findChild<QToolButton*>(QStringLiteral("open_last_run_trace"));
        QVERIFY(button != nullptr);
        QVERIFY(!button->isHidden());
        QVERIFY(Eventually([&] { return !session->IsEngineActive(); }));

        menu->actions().front()->trigger();

        QVERIFY(!window.findChild<PlaybackBar*>()->IsLiveMode());
        QVERIFY(window.windowTitle().startsWith(QString::fromStdString(traces.front().filename().u8string())));
        QCOMPARE(menu->actions().size(), 1);
    }

    void ThePlaybackActionsRunTheSystem() {
        // The actions of the playback bar with their shortcuts, on the 3D view and the bar; they drive the run.
        MainWindow window(CollectingReporter(sink_));
        window.GetLiveSession()->SetEngineLocator(Engine);
        auto* session = window.GetLiveSession();
        QAction* previous = PlaybackAction(window, QStringLiteral("previous_action"));
        QAction* play_pause = PlaybackAction(window, QStringLiteral("play_pause_action"));
        QAction* next = PlaybackAction(window, QStringLiteral("next_action"));
        QAction* stop = PlaybackAction(window, QStringLiteral("stop_action"));
        QVERIFY(play_pause != nullptr && next != nullptr && stop != nullptr);
        QVERIFY(window.GetSceneView()->parentWidget()->actions().contains(play_pause));
        QVERIFY(StartPaused(window, Ssd(cli::test::WriteVisualizerSystem(Folder(), "600"))));
        QVERIFY(Eventually([&] { return session->State() == RunState::kReady; }));
        QVERIFY(play_pause->isEnabled());
        QVERIFY(next->isEnabled());
        // No history buffer yet: Previous is disabled in every state of the run, following the state machine.
        QVERIFY(previous != nullptr && !previous->isEnabled());

        next->trigger();
        QVERIFY(Eventually([&] { return session->State() == RunState::kPaused; }));
        play_pause->trigger();
        QVERIFY(Eventually([&] { return session->State() == RunState::kRunning; }));
        QVERIFY(!next->isEnabled());
        QVERIFY(!previous->isEnabled());
        QCOMPARE(play_pause->text(), QStringLiteral("&Pause"));
        stop->trigger();

        QVERIFY(Eventually([&] { return session->State() == RunState::kFinished; }));
        QVERIFY(!stop->isEnabled());
    }

    void TheEngineEndsWhenItsGuiIsKilled() {
#ifdef _WIN32
        QSKIP("Needs POSIX process control (kill, /proc), which this test uses to check the engine process.");
#else
        // A helper process (this executable) holds an engine and is killed; the death signal ends it.
        QProcess holder;
        holder.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        holder.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(kEngineHolderArgument), Ssd(cli::test::WriteVisualizerSystem(Folder(), "600"))});
        QVERIFY(holder.waitForStarted(kWaitMilliseconds));
        qint64 engine_pid = 0;
        QVERIFY(Eventually([&] { return holder.canReadLine() || holder.state() != QProcess::Running; }));
        const QString line = QString::fromUtf8(holder.readLine()).trimmed();
        QVERIFY2(line.startsWith(QStringLiteral("ENGINE ")), qPrintable(line));
        engine_pid = line.mid(7).toLongLong();
        QVERIFY(engine_pid > 0);
        QVERIFY(!ProcessEnded(engine_pid));

        kill(static_cast<pid_t>(holder.processId()), SIGKILL);
        QVERIFY(holder.waitForFinished(kWaitMilliseconds));

        QVERIFY(Eventually([&] { return ProcessEnded(engine_pid); }));
#endif
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    [[nodiscard]] std::filesystem::path Folder() const { return temp_->Path() / "system"; }

    std::unique_ptr<LiveSession> Session() {
        auto session = std::make_unique<LiveSession>(CollectingReporter(sink_));
        session->SetEngineLocator(Engine);
        session->SetSessionLog(temp_->Path() / "vecosim_test.log");
        return session;
    }

    static void OpenAndWaitUntilReady(LiveSession& session, const std::filesystem::path& ssd) {
        session.Open(Ssd(ssd));
        QVERIFY(Eventually([&] { return session.State() == RunState::kReady; }));
    }

    std::unique_ptr<test::TempDirectory> temp_;
    std::shared_ptr<test::CollectingSink> sink_;
};

}  // namespace vecosim::gui

namespace {

// Holds an engine for TheEngineEndsWhenItsGuiIsKilled(): opens the system, prints the engine's PID once it is ready and
// waits until it is killed.
int HoldEngine(int argc, char* argv[]) {
    const QCoreApplication application(argc, argv);
    vecosim::gui::LiveSession session(std::make_shared<vecosim::report::Reporter>());
    session.SetEngineLocator(vecosim::gui::Engine);
    QObject::connect(&session, &vecosim::gui::LiveSession::StateChanged, &session, [&session] {
        if (session.State() == vecosim::link::RunState::kReady) {
            std::cout << "ENGINE " << session.EngineProcessId() << std::endl;
        }
    });
    session.Open(QString::fromLocal8Bit(argv[2]));
    return QCoreApplication::exec();
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc == 3 && std::strcmp(argv[1], vecosim::gui::kEngineHolderArgument) == 0) {
        return HoldEngine(argc, argv);
    }
    const QApplication application(argc, argv);
    QTEST_SET_MAIN_SOURCE_PATH
    vecosim::gui::LiveSessionTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "live_session_test.moc"
