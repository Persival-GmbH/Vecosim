// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Files of the orchestration editor in the main window: New, Save As and reopening,
// relative paths after Save As into another folder, failed saves, Open Recent, the modified marker, and the
// Save / Discard / Cancel prompts on New, Open and close. Uses Vecosim's test FMUs TestSource and TestSensor.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include <QAction>
#include <QMenu>
#include <QSettings>
#include <QTest>

#include "editor/system_editor.h"
#include "gui/main_window.h"
#include "gui/orchestration_tab.h"
#include "gui/settings_store.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::gui {

namespace {

QString TestFmu(const std::string& name) { return QString::fromStdString((std::filesystem::u8path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu")).u8string()); }

QString Path(const std::filesystem::path& path) { return QString::fromStdString(path.u8string()); }

std::string ReadText(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// Copies a test FMU into a folder.
QString CopyFmu(const std::string& name, const std::filesystem::path& folder) {
    std::filesystem::create_directories(folder);
    const std::filesystem::path target = folder / (name + ".fmu");
    std::filesystem::copy_file(std::filesystem::u8path(TestFmu(name).toStdString()), target, std::filesystem::copy_options::overwrite_existing);
    return Path(target);
}

}  // namespace

class SystemFilesTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        temp_ = std::make_unique<test::TempDirectory>();
        sink_ = std::make_shared<test::CollectingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink_);
        settings_ = std::make_unique<QSettings>(Path(temp_->Path() / "settings.ini"), QSettings::IniFormat);
        window_ = std::make_unique<MainWindow>(reporter, settings_.get());
        window_->SetSavePrompter([this](const QString& /*title*/, const QString& question) {
            questions_.push_back(question);
            return answer_;
        });
        window_->SetSaveFileChooser([this](const QString& /*caption*/, const QString& /*suggested*/) {
            ++chooser_calls_;
            return chosen_file_;
        });
        questions_.clear();
        chooser_calls_ = 0;
        answer_ = MainWindow::SaveChoice::kCancel;
        chosen_file_.clear();
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        window_.reset();
        settings_.reset();
        temp_.reset();
    }

    void NewAddSaveAsAndReopenGivesTheSameSystem() {
        const QString source = CopyFmu("TestSource", temp_->Path() / "fmus");
        const QString sensor = CopyFmu("TestSensor", temp_->Path() / "fmus");
        QVERIFY(window_->NewSystem());
        OrchestrationTab* tab = window_->GetOrchestrationTab();
        QVERIFY(tab->IsUntitled());
        QCOMPARE(window_->windowTitle(), QStringLiteral("Untitled[*] - Vecosim"));
        QVERIFY(tab->AddFmu(source, QPointF(0, 0)));
        QVERIFY(tab->AddFmu(sensor, QPointF(300, 0)));
        QVERIFY(tab->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(600, 0)));
        QVERIFY(tab->ConnectPorts({"TestSource", "OSMPSensorViewOut"}, {"TestSensor", "OSMPSensorViewIn"}));
        QVERIFY(tab->ConnectPorts({"TestSensor", "OSMPSensorDataOut"}, {"Visualizer", "OSMPIn[1]"}));
        QVERIFY(window_->isWindowModified());

        const std::filesystem::path file = temp_->Path() / "system.ssd";
        QVERIFY(window_->SaveSystemAs(Path(temp_->Path() / "system")));  // the suffix is added

        QVERIFY(std::filesystem::exists(file));
        QVERIFY(!tab->IsModified());
        QVERIFY(!window_->isWindowModified());
        QCOMPARE(window_->windowTitle(), QStringLiteral("system.ssd[*] - Vecosim"));
        QVERIFY(ReadText(file).find(R"(source="fmus/TestSensor.fmu")") != std::string::npos);
        // The new system is named after its file.
        QCOMPARE(QString::fromStdString(tab->Document()->name), QStringLiteral("system"));
        report::Reporter reporter;
        const editor::SystemEditor reopened = editor::SystemEditor::Open(file, reporter);
        QVERIFY(reopened.Document() == *tab->Document());
        QCOMPARE(window_->RecentSystems().size(), 1);
        QVERIFY(window_->OpenSystem(Path(file)));
        QVERIFY(*window_->GetOrchestrationTab()->Document() == reopened.Document());
        QVERIFY(questions_.empty());  // nothing was modified
    }

    void SaveAsIntoAnotherFolderRewritesRelativePaths() {
        const QString sensor = CopyFmu("TestSensor", temp_->Path() / "fmus");
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddFmu(sensor, QPointF(0, 0)));
        QVERIFY(window_->SaveSystemAs(Path(temp_->Path() / "system.ssd")));
        std::filesystem::create_directories(temp_->Path() / "a" / "b");

        QVERIFY(window_->SaveSystemAs(Path(temp_->Path() / "a" / "b" / "copy.ssd")));

        QVERIFY(ReadText(temp_->Path() / "system.ssd").find(R"(source="fmus/TestSensor.fmu")") != std::string::npos);
        QVERIFY(ReadText(temp_->Path() / "a" / "b" / "copy.ssd").find(R"(source="../../fmus/TestSensor.fmu")") != std::string::npos);
        QVERIFY(window_->GetOrchestrationTab()->SystemPath().endsWith(QStringLiteral("copy.ssd")));
        QCOMPARE(window_->RecentSystems().size(), 2);
        QVERIFY(window_->RecentSystems().front().endsWith(QStringLiteral("copy.ssd")));
    }

    void AFailedSaveIsReportedAndKeepsTheState() {
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));

        QVERIFY(!window_->SaveSystemAs(Path(temp_->Path() / "missing" / "folder" / "system.ssd")));

        QVERIFY(window_->GetOrchestrationTab()->IsUntitled());
        QVERIFY(window_->GetOrchestrationTab()->IsModified());
        QCOMPARE(QString::fromStdString(window_->GetOrchestrationTab()->Document()->name), QStringLiteral("Untitled"));
        QCOMPARE(window_->GetOrchestrationTab()->UndoAction()->text(), QStringLiteral("&Undo Add Visualizer"));
        const auto reports = sink_->Reports();
        QCOMPARE(reports.size(), std::size_t {1});
        QCOMPARE(reports[0].severity, report::Severity::kError);
        QVERIFY(!reports[0].hint.empty());
    }

    void SaveOfAnUntitledSystemAsksForAFile() {
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));

        QVERIFY(!window_->SaveSystem());  // the chooser was cancelled
        QCOMPARE(chooser_calls_, 1);
        chosen_file_ = Path(temp_->Path() / "chosen.ssd");
        QVERIFY(window_->SaveSystem());

        QCOMPARE(chooser_calls_, 2);
        QVERIFY(std::filesystem::exists(temp_->Path() / "chosen.ssd"));
        // Saved: Save writes the file again without asking.
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kTraceWriter, QPointF(0, 200)));
        QVERIFY(window_->SaveSystem());
        QCOMPARE(chooser_calls_, 2);
        QVERIFY(ReadText(temp_->Path() / "chosen.ssd").find("TraceWriter") != std::string::npos);
        // A trace writer of a saved system records into its folder's "output".
        QVERIFY(ReadText(temp_->Path() / "chosen.ssd").find("output") != std::string::npos);
    }

    void ClosingWithModificationsAsksToSave() {
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));

        answer_ = MainWindow::SaveChoice::kCancel;
        QVERIFY(!window_->close());
        QCOMPARE(questions_.size(), std::size_t {1});

        // Save, but the file chooser is cancelled: still open.
        answer_ = MainWindow::SaveChoice::kSave;
        QVERIFY(!window_->close());
        QCOMPARE(chooser_calls_, 1);

        answer_ = MainWindow::SaveChoice::kSave;
        chosen_file_ = Path(temp_->Path() / "closing.ssd");
        QVERIFY(window_->close());
        QVERIFY(std::filesystem::exists(temp_->Path() / "closing.ssd"));
    }

    void ClosingAfterDiscardDoesNotSave() {
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));
        answer_ = MainWindow::SaveChoice::kDiscard;

        QVERIFY(window_->close());

        QCOMPARE(chooser_calls_, 0);
    }

    void AnUnmodifiedSystemClosesWithoutAsking() {
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));
        QVERIFY(window_->GetOrchestrationTab()->Undo());  // back to the saved (empty) state

        QVERIFY(window_->close());

        QVERIFY(questions_.empty());
    }

    void NewAndOpenAskToSaveAModifiedSystem() {
        QVERIFY(window_->NewSystem());
        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));
        const QString saved = Path(temp_->Path() / "other.ssd");
        {
            editor::SystemEditor other;
            report::Reporter reporter;
            other.SaveAs(temp_->Path() / "other.ssd", reporter);
        }

        answer_ = MainWindow::SaveChoice::kCancel;
        QVERIFY(!window_->NewSystem());
        QVERIFY(!window_->OpenSystem(saved));
        QCOMPARE(questions_.size(), std::size_t {2});
        QVERIFY(window_->GetOrchestrationTab()->IsModified());

        answer_ = MainWindow::SaveChoice::kDiscard;
        QVERIFY(window_->OpenSystem(saved));
        QVERIFY(!window_->GetOrchestrationTab()->IsModified());
        QVERIFY(window_->GetOrchestrationTab()->SystemPath().endsWith(QStringLiteral("other.ssd")));
    }

    void OpenRecentListsSystemsAndForgetsMissingOnes() {
        editor::SystemEditor system;
        report::Reporter reporter;
        system.SaveAs(temp_->Path() / "first.ssd", reporter);
        system.SaveAs(temp_->Path() / "second.ssd", reporter);
        QVERIFY(window_->OpenSystem(Path(temp_->Path() / "first.ssd")));
        QVERIFY(window_->OpenSystem(Path(temp_->Path() / "second.ssd")));
        auto* menu = window_->findChild<QMenu*>(QStringLiteral("recent_systems"));
        QVERIFY(menu != nullptr);
        QCOMPARE(menu->actions().size(), 2);
        QCOMPARE(menu->actions().at(0)->text(), QStringLiteral("second.ssd"));
        // Kept in the settings for the next start.
        QCOMPARE(LoadRecentSystems(*settings_).size(), 2);

        std::filesystem::remove(temp_->Path() / "first.ssd");
        menu->actions().at(1)->trigger();

        QCOMPARE(window_->RecentSystems().size(), 1);
        QCOMPARE(menu->actions().size(), 1);
        QVERIFY(window_->GetOrchestrationTab()->SystemPath().endsWith(QStringLiteral("second.ssd")));
        QCOMPARE(sink_->Reports().back().severity, report::Severity::kWarning);
    }

    void TheTitleShowsTheModifiedMarkerOfTheSystem() {
        QVERIFY(window_->NewSystem());
        QVERIFY(!window_->isWindowModified());

        QVERIFY(window_->GetOrchestrationTab()->AddBuiltIn(cosim::NodeKind::kVisualizer, QPointF(0, 0)));
        QVERIFY(window_->isWindowModified());
        QVERIFY(window_->GetOrchestrationTab()->Undo());
        QVERIFY(!window_->isWindowModified());
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    std::unique_ptr<test::TempDirectory> temp_;
    std::shared_ptr<test::CollectingSink> sink_;
    std::unique_ptr<QSettings> settings_;
    std::unique_ptr<MainWindow> window_;
    std::vector<QString> questions_;
    MainWindow::SaveChoice answer_ = MainWindow::SaveChoice::kCancel;
    QString chosen_file_;
    int chooser_calls_ = 0;
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::SystemFilesTest)
#include "system_files_test.moc"
