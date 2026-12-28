// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QApplication>
#include <QByteArray>
#include <QCommandLineParser>
#include <QIcon>
#include <QSettings>
#include <QStringList>
#include <QSurfaceFormat>
#include <QSysInfo>
#include <QTimer>

#include "gui/error_dialog_sink.h"
#include "gui/gpu_info.h"
#include "gui/main_window.h"
#include "gui/orchestration_tab.h"
#include "gui/scene_view.h"
#include "gui/surface_format.h"
#include "gui/tcp_session.h"
#include "gui/trace_session.h"
#include "net/tcp_connection_settings.h"
#include "platform/asset_directory.h"
#include "platform/bundled_fmus.h"
#include "platform/display_platform.h"
#include "platform/example_systems.h"
#include "platform/example_trace.h"
#include "report/reporter.h"
#include "report/session_log.h"
#include "version.h"

namespace {

constexpr int kDefaultScreenshotTimeoutSeconds = 60;
/// Longest screenshot timeout, one day; keeps the milliseconds within an int.
constexpr int kMaximumScreenshotTimeoutSeconds = 86400;
constexpr int kMillisecondsPerSecond = 1000;
constexpr int kExitScreenshotFailed = 1;
constexpr int kExitScreenshotTimeout = 2;
constexpr qsizetype kTcpPositionalArguments = 3;

// Log file with bug report header. Returns the log file; empty if no log file is written.
std::filesystem::path AddLogFileSink(vecosim::report::Reporter& reporter, const QString& log_file_option, const QString& loaded_file) {
    const std::vector<std::string> header {
        std::string("Vecosim version: ") + vecosim::kVersion,
        "Operating system: " + QSysInfo::prettyProductName().toStdString(),
        std::string("Qt version: ") + qVersion(),
        "Qt platform: " + QGuiApplication::platformName().toStdString(),
        "GPU: " + vecosim::gui::QueryGpuDescription().toStdString(),
        "Loaded file: " + (loaded_file.isEmpty() ? std::string("none") : loaded_file.toStdString()),
    };
    const vecosim::report::SessionLog log = vecosim::report::AddSessionLog(
        reporter, std::filesystem::u8path(log_file_option.toStdString()), header, [](const char* name) { return std::getenv(name); }, std::chrono::system_clock::now());
    if (log.path.empty()) {
        std::cerr << "Warning: " << log.problem << '\n';
        return {};
    }
    return log.path;
}

// The example trace of the Help menu; empty if it is not installed.
std::filesystem::path ExampleTracePath() {
#ifdef VECOSIM_SOURCE_EXAMPLE_DIR
    const std::filesystem::path source_example_directory = std::filesystem::u8path(VECOSIM_SOURCE_EXAMPLE_DIR);
#else
    const std::filesystem::path source_example_directory;
#endif
    return vecosim::platform::FindExampleTrace(std::filesystem::u8path(QApplication::applicationDirPath().toStdString()), source_example_directory);
}

// The FMUs shipped with Vecosim for the library of the orchestration editor; development builds find them in the
// build tree.
QStringList BundledFmus() {
#ifdef VECOSIM_BUILD_FMU_DIR
    const std::filesystem::path build_tree_fmu_directory = std::filesystem::u8path(VECOSIM_BUILD_FMU_DIR);
#else
    const std::filesystem::path build_tree_fmu_directory;
#endif
    QStringList fmus;
    for (const auto& fmu : vecosim::platform::FindBundledFmus(std::filesystem::u8path(QApplication::applicationDirPath().toStdString()), build_tree_fmu_directory)) {
        fmus << QString::fromStdString(fmu.generic_u8string());
    }
    return fmus;
}

// The example systems of Help > Open Example System; development builds find them where the build copies them,
// next to the bundled FMUs.
std::vector<vecosim::platform::ExampleSystem> ExampleSystems() {
#ifdef VECOSIM_BUILD_EXAMPLE_DIR
    const std::filesystem::path build_tree_example_directory = std::filesystem::u8path(VECOSIM_BUILD_EXAMPLE_DIR);
#else
    const std::filesystem::path build_tree_example_directory;
#endif
    return vecosim::platform::FindExampleSystems(std::filesystem::u8path(QApplication::applicationDirPath().toStdString()), build_tree_example_directory);
}

// Folder of the runtime assets (sky lighting); reported if missing, the scene is then lit without sky.
std::filesystem::path FindRuntimeAssets(vecosim::report::Reporter& reporter) {
#ifdef VECOSIM_SOURCE_ASSET_DIR
    const std::filesystem::path source_asset_directory = std::filesystem::u8path(VECOSIM_SOURCE_ASSET_DIR);
#else
    const std::filesystem::path source_asset_directory;
#endif
    const auto executable_directory = std::filesystem::u8path(QApplication::applicationDirPath().toStdString());
    auto directory = vecosim::platform::FindAssetDirectory(executable_directory, source_asset_directory);
    if (directory.empty()) {
        reporter.Submit(
            {vecosim::report::Severity::kWarning, "Installation", "The runtime assets of Vecosim were not found; the scene is shown without sky lighting.", "Reinstall Vecosim."});
    }
    return directory;
}

// Saves the first rendered frame with content and quits; used by the render smoke test.
void TakeScreenshotAndQuit(vecosim::gui::MainWindow& window, const QString& screenshot_path, const int timeout_seconds) {
    auto* scene_view = window.GetSceneView();
    QObject::connect(scene_view, &vecosim::gui::SceneView::FrameRendered, scene_view, [scene_view, screenshot_path](const bool has_content) {
        if (!has_content) {
            return;
        }
        // Grab after the current paint has finished.
        QTimer::singleShot(0, scene_view, [scene_view, screenshot_path] {
            const bool saved = scene_view->grabFramebuffer().save(screenshot_path);
            QApplication::exit(saved ? EXIT_SUCCESS : kExitScreenshotFailed);
        });
    });
    QObject::connect(window.GetTraceSession(), &vecosim::gui::TraceSession::OpenFailed, [] { QApplication::exit(kExitScreenshotFailed); });
    QObject::connect(window.GetTcpSession(), &vecosim::gui::TcpSession::ConnectionFailed, [] { QApplication::exit(kExitScreenshotFailed); });
    QObject::connect(scene_view, &vecosim::gui::SceneView::InitializationFailed, [] { QApplication::exit(kExitScreenshotFailed); });
    QTimer::singleShot(timeout_seconds * kMillisecondsPerSecond, [] { QApplication::exit(kExitScreenshotTimeout); });
}

// The time --screenshot waits for a complete frame; invalid values end the program with an error.
int ScreenshotTimeoutFromCommandLine(const QCommandLineParser& parser, const QCommandLineOption& option) {
    if (!parser.isSet(option)) {
        return kDefaultScreenshotTimeoutSeconds;
    }
    bool ok = false;
    const int seconds = parser.value(option).toInt(&ok);
    if (!ok || seconds < 1 || seconds > kMaximumScreenshotTimeoutSeconds) {
        QCommandLineParser::showMessageAndExit(
            QCommandLineParser::MessageType::Error,
            QStringLiteral("--screenshot-timeout needs a whole number of seconds from 1 to %1, not \"%2\".\n").arg(kMaximumScreenshotTimeoutSeconds).arg(parser.value(option)),
            EXIT_FAILURE);
    }
    return seconds;
}

// The TCP connection of the command line: the option value is the host; port, message type and pattern follow
// as positional arguments, since an option takes a single value. Invalid arguments end the program with an error.
std::optional<vecosim::net::TcpConnectionSettings> TcpConnectionFromCommandLine(const QCommandLineParser& parser, const QCommandLineOption& option) {
    if (!parser.isSet(option)) {
        return std::nullopt;
    }
    const QStringList values = parser.positionalArguments();
    if (values.size() != kTcpPositionalArguments) {
        QCommandLineParser::showMessageAndExit(QCommandLineParser::MessageType::Error,
                                               QStringLiteral("--tcp-connection needs four values: <ip> <port> <sd|sv|gt> <pp|cs>, and no trace file.\n"), EXIT_FAILURE);
    }
    const auto result =
        vecosim::net::ParseTcpConnectionArguments(parser.value(option).toStdString(), values.at(0).toStdString(), values.at(1).toStdString(), values.at(2).toStdString());
    if (!result.settings) {
        QCommandLineParser::showMessageAndExit(QCommandLineParser::MessageType::Error, QString::fromStdString(result.error + "\n"), EXIT_FAILURE);
    }
    return result.settings;
}

}  // namespace

int main(int argc, char* argv[]) {
    QSurfaceFormat::setDefaultFormat(vecosim::gui::DefaultSurfaceFormat());
    // On GNOME 46 Wayland sessions, the GUI runs on XWayland: there, closing a popup can crash GNOME Shell and end the
    // desktop session (see platform/display_platform.h). The variable is only set for the QApplication, so the engine
    // and its FMUs get the user's environment unchanged.
    const vecosim::platform::DisplayPlatformChoice display_platform =
        vecosim::platform::ChooseDisplayPlatform([](const char* name) { return std::getenv(name); }, vecosim::platform::QueryGnomeShellVersion);
    if (!display_platform.platform.empty()) {
        qputenv("QT_QPA_PLATFORM", QByteArray::fromStdString(display_platform.platform));
    }
    const QApplication application(argc, argv);
    if (!display_platform.platform.empty()) {
        qunsetenv("QT_QPA_PLATFORM");
    }
    QApplication::setApplicationName(QStringLiteral("Vecosim"));
    QApplication::setApplicationVersion(QString::fromLatin1(vecosim::kVersion));
    QApplication::setOrganizationName(QStringLiteral("Persival"));
    // Matches the desktop entry of the Linux package (packaging/linux), so desktops show its name and icon.
    QGuiApplication::setDesktopFileName(QStringLiteral("de.persival.Vecosim"));
#ifndef Q_OS_WIN
    // Window icon for title bars and task bars that take it from the window (e.g. X11): the installed theme icon, in
    // the build folder the embedded copy. On Windows, windows show the icon resource of the executable.
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("de.persival.Vecosim"), QIcon(QStringLiteral(":/vecosim/de.persival.Vecosim.svg"))));
#endif

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Co-simulation and visualization of OSI sensor models"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("OSI trace file (.osi or .mcap) or system (.ssd) to open."));
    const QCommandLineOption log_file_option(QStringLiteral("log-file"), QStringLiteral("Write the log to <file> instead of the default location."), QStringLiteral("file"));
    const QCommandLineOption screenshot_option(QStringLiteral("screenshot"), QStringLiteral("Save the first rendered frame to <file> and quit."), QStringLiteral("file"));
    const QCommandLineOption screenshot_timeout_option(
        QStringLiteral("screenshot-timeout"),
        QStringLiteral("Development and testing aid: with --screenshot, quit with exit code 2 if no complete frame was rendered after <seconds> (default %1).")
            .arg(kDefaultScreenshotTimeoutSeconds),
        QStringLiteral("seconds"));
    const QCommandLineOption tcp_option(QStringLiteral("tcp-connection"),
                                        QStringLiteral("Receive OSI messages over TCP from a sender bound to <ip>, followed by <port>, the message type (sd: SensorData, "
                                                       "sv: SensorView, gt: GroundTruth) and the message pattern (pp: Push/Pull, cs: Client/Server), e.g. "
                                                       "--tcp-connection 127.0.0.1 3456 sd pp."),
                                        QStringLiteral("ip"));
    const QCommandLineOption run_option(QStringLiteral("run"), QStringLiteral("Run the given system (.ssd) at once, as Run (F5) does."));
    parser.addOption(log_file_option);
    parser.addOption(run_option);
    parser.addOption(screenshot_option);
    parser.addOption(screenshot_timeout_option);
    parser.addOption(tcp_option);
    parser.process(application);
    const int screenshot_timeout_seconds = ScreenshotTimeoutFromCommandLine(parser, screenshot_timeout_option);

    const auto tcp_settings = TcpConnectionFromCommandLine(parser, tcp_option);
    const QString trace_path = tcp_settings ? QString() : parser.positionalArguments().value(0);
    if (parser.isSet(run_option) && !trace_path.endsWith(QStringLiteral(".ssd"), Qt::CaseInsensitive)) {
        QCommandLineParser::showMessageAndExit(QCommandLineParser::MessageType::Error, QStringLiteral("--run needs a system file (.ssd).\n"), EXIT_FAILURE);
    }
    const auto reporter = std::make_shared<vecosim::report::Reporter>();
    const auto session_log =
        AddLogFileSink(*reporter, parser.value(log_file_option),
                       tcp_settings ? QString::fromStdString(vecosim::net::Endpoint(*tcp_settings) + " (" + std::string(vecosim::osi::ToString(tcp_settings->type)) + ", " +
                                                             std::string(vecosim::net::ToString(tcp_settings->pattern)) + ")")
                                    : trace_path);
    if (!display_platform.platform.empty()) {
        reporter->Submit({vecosim::report::Severity::kInfo, "Display", display_platform.reason, display_platform.hint});
    }

    // Screenshots (render smoke test) use the default settings, so they do not depend on the user's choices.
    QSettings settings;
    vecosim::gui::MainWindow window(reporter, parser.isSet(screenshot_option) ? nullptr : &settings);
    window.GetSceneView()->SetAssetDirectory(FindRuntimeAssets(*reporter));
    // Also the folder of the engine logs of live runs.
    window.SetSessionLog(session_log);
    window.SetExampleTrace(ExampleTracePath());
    window.SetExampleSystems(ExampleSystems());
    window.GetOrchestrationTab()->SetBundledFmus(BundledFmus());
    if (parser.isSet(screenshot_option)) {
        TakeScreenshotAndQuit(window, parser.value(screenshot_option), screenshot_timeout_seconds);
    } else {
        reporter->AddSink(std::make_shared<vecosim::gui::ErrorDialogSink>(&window));
    }
    window.show();
    if (tcp_settings) {
        window.ConnectTcp(*tcp_settings);
    } else if (!trace_path.isEmpty()) {
        if (trace_path.endsWith(QStringLiteral(".ssd"), Qt::CaseInsensitive)) {
            // Opened in the Orchestration tab; --run also runs it.
            if (window.OpenSystem(trace_path) && parser.isSet(run_option)) {
                window.RunSystem();
            }
        } else {
            window.OpenTrace(trace_path);
        }
    }

    const int exit_code = QApplication::exec();
    reporter->FlushRepeats();
    return exit_code;
}
