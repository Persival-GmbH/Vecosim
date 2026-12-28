// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Editing in the properties panel of the Orchestration tab: values committed on Enter as one undo step, invalid text marked and not committed, reset, paths marked
// automatically, the system settings, recording, Update Node and Locate FMU, and editing shortcuts that leave text fields
// alone. Uses the synthetic fixture three_nodes.ssd with Vecosim's test FMUs TestSource and TestSensor.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTest>
#include <QTreeWidget>

#include "editor/parameter_table.h"
#include "editor/system_edits.h"
#include "gui/canvas_items.h"
#include "gui/design_tokens.h"
#include "gui/orchestration_tab.h"
#include "gui/parameter_table_view.h"
#include "gui/properties_panel.h"
#include "gui/sidebar_form.h"
#include "gui/system_canvas_view.h"
#include "gui/system_scene.h"
#include "gui/validated_line_edit.h"
#include "support/collecting_reporter.h"
#include "support/key_input.h"
#include "support/temp_directory.h"

namespace vecosim::gui {

namespace {

constexpr int kInterfaceTimeoutMilliseconds = 20000;

std::filesystem::path TestFmu(const std::string& name) { return std::filesystem::u8path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu"); }

QString Path(const std::filesystem::path& path) { return QString::fromStdString(path.u8string()); }

std::string ReadFile(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

std::string ReadFixture() { return ReadFile(std::filesystem::u8path(VECOSIM_SOURCE_DIR) / "tests" / "data" / "ssp" / "canvas" / "three_nodes.ssd"); }

const ssp::SsdParameter* Parameter(const ssp::SsdDocument& document, const std::string& component, const std::string& name) {
    const ssp::SsdComponent* found = editor::FindComponent(document, component);
    if (found == nullptr) {
        return nullptr;
    }
    for (const auto& parameter : found->parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

bool HasProblem(const std::vector<editor::SystemProblem>& problems, const std::string& text) {
    return std::any_of(problems.begin(), problems.end(), [&text](const editor::SystemProblem& problem) { return problem.report.message.find(text) != std::string::npos; });
}

}  // namespace

class PropertiesEditingTest : public QObject {
    Q_OBJECT

   private slots:

    void init() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        temp_ = std::make_unique<test::TempDirectory>();
        sink_ = std::make_shared<test::CollectingSink>();
        auto reporter = std::make_shared<report::Reporter>();
        reporter->AddSink(sink_);
        tab_ = std::make_unique<OrchestrationTab>(reporter);
        tab_->resize(1200, 700);
        // The menus of the main window, for the shortcuts.
        tab_->addActions({tab_->UndoAction(), tab_->RedoAction(), tab_->DeleteAction(), tab_->SelectAllAction()});
    }

    void cleanup() {  // NOLINT(readability-identifier-naming): name required by Qt Test
        tab_.reset();
        temp_.reset();
    }

    void TheStepSizeIsCommittedOnEnterAsOneUndoStep() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("sensor");
        ValidatedLineEdit* field = tab_->Properties()->Field(QStringLiteral("step_size"));
        QVERIFY(field != nullptr);
        QCOMPARE(field->text(), QString());
        QCOMPARE(field->placeholderText(), QStringLiteral("0.1 (default)"));

        field->setFocus();
        Type(QStringLiteral("1/30"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Step size")), QStringLiteral("30 Hz"));  // the rate follows the text
        QVERIFY(!tab_->System()->UndoLabel());
        Key(Qt::Key_Return);

        QTRY_VERIFY(tab_->System()->UndoLabel().has_value());
        QCOMPARE(*tab_->System()->UndoLabel(), std::string("Set Step Size of sensor"));
        QCOMPARE(editor::FindComponent(*tab_->Document(), "sensor")->step_size, std::optional<std::string>("1/30"));
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Step size")), QStringLiteral("1/30 s (30 Hz)"));
        // The panel was filled again; the field keeps the focus.
        QCOMPARE(QApplication::focusWidget(), tab_->Properties()->Field(QStringLiteral("step_size")));

        QVERIFY(tab_->Undo());
        QVERIFY(!tab_->System()->UndoLabel());  // one step
        QVERIFY(!editor::FindComponent(*tab_->Document(), "sensor")->step_size);
    }

    void InvalidTextIsMarkedAndNotCommitted() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("sensor");
        ValidatedLineEdit* field = tab_->Properties()->Field(QStringLiteral("step_size"));
        QVERIFY(field != nullptr);
        const QColor normal = field->palette().color(QPalette::Text);
        for (const QString& text : {QStringLiteral("0"), QStringLiteral("-1"), QStringLiteral("abc")}) {
            field->setFocus();
            field->selectAll();
            Type(text);
            Key(Qt::Key_Return);
            QVERIFY2(!field->IsValid(), qPrintable(text));
            // Marked with the error color of the design tokens and the reason as tooltip (no style sheet).
            QCOMPARE(field->palette().color(QPalette::Text), design_tokens::ErrorColor(field->parentWidget()->palette()));
            QVERIFY(field->styleSheet().isEmpty());
            QVERIFY(!field->toolTip().isEmpty());
        }
        QCoreApplication::processEvents();  // the queued edits, if any
        QVERIFY(!tab_->System()->UndoLabel());
        QVERIFY(!editor::FindComponent(*tab_->Document(), "sensor")->step_size);

        // Corrected text is accepted again.
        field->selectAll();
        Type(QStringLiteral("0.05"));
        QVERIFY(field->IsValid());
        QCOMPARE(field->palette().color(QPalette::Text), normal);
    }

    void AParameterIsEditedInPlace() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("sensor");
        QTreeWidget* table = tab_->Properties()->Table();
        QTreeWidgetItem* item = tab_->Properties()->Parameters()->Item("error_at");
        QVERIFY(item != nullptr);

        table->setCurrentItem(item, PropertiesPanel::kValueColumn);
        table->editItem(item, PropertiesPanel::kValueColumn);
        auto* editor = table->findChild<ValidatedLineEdit*>();
        QVERIFY(editor != nullptr);
        QCOMPARE(editor->text(), QStringLiteral("-1"));
        editor->selectAll();
        Type(QStringLiteral("abc"));
        Key(Qt::Key_Return);
        // Not committed: the editor stays open with the text marked.
        QVERIFY(!editor->IsValid());
        QCOMPARE(editor->palette().color(QPalette::Text), design_tokens::ErrorColor(editor->parentWidget()->palette()));
        QVERIFY(editor->toolTip().contains(QStringLiteral("not a number")));
        QCoreApplication::processEvents();  // the queued edits, if any
        QVERIFY(!tab_->System()->UndoLabel());

        editor->selectAll();
        Type(QStringLiteral("4.5"));
        Key(Qt::Key_Return);
        QTRY_VERIFY(Parameter(*tab_->Document(), "sensor", "error_at") != nullptr);
        QCOMPARE(Parameter(*tab_->Document(), "sensor", "error_at")->value, std::string("4.5"));
        QCOMPARE(Parameter(*tab_->Document(), "sensor", "error_at")->type, ssp::ParameterType::kReal);
        QCOMPARE(*tab_->System()->UndoLabel(), std::string("Set error_at"));
        QTreeWidgetItem* edited = tab_->Properties()->Parameters()->Item("error_at");
        QVERIFY(edited->font(PropertiesPanel::kValueColumn).bold());
    }

    void ABooleanIsACheckBox() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("sensor");
        QTreeWidgetItem* item = tab_->Properties()->Parameters()->Item("log_every_step");
        QVERIFY(item != nullptr);
        QCOMPARE(item->checkState(PropertiesPanel::kValueColumn), Qt::Checked);

        item->setCheckState(PropertiesPanel::kValueColumn, Qt::Unchecked);

        QTRY_COMPARE(Parameter(*tab_->Document(), "sensor", "log_every_step")->value, std::string("false"));
    }

    void ResetRemovesTheBinding() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("sensor");
        ParameterTableView* parameters = tab_->Properties()->Parameters();
        QVERIFY(Parameter(*tab_->Document(), "sensor", "warning_at") != nullptr);
        parameters->Table()->setCurrentItem(parameters->Item("warning_at"));
        QVERIFY(parameters->ResetButton()->isEnabled());

        QTest::mouseClick(parameters->ResetButton(), Qt::LeftButton);

        QTRY_VERIFY(Parameter(*tab_->Document(), "sensor", "warning_at") == nullptr);
        QCOMPARE(tab_->Properties()->Parameters()->Item("warning_at")->text(PropertiesPanel::kValueColumn), QStringLiteral("-1"));  // the default
        // A value the FMU does not know is removed the same way.
        parameters = tab_->Properties()->Parameters();
        parameters->Table()->setCurrentItem(parameters->Item("mounting_pos_x"));
        QCOMPARE(parameters->ResetButton()->text(), QStringLiteral("Remove"));
        QTest::mouseClick(parameters->ResetButton(), Qt::LeftButton);
        QTRY_VERIFY(Parameter(*tab_->Document(), "sensor", "mounting_pos_x") == nullptr);
    }

    void TheLabelColumnHasOneWidthInEveryView() {
        // The panel's form is laid out like the left menu (sidebar_form): the fields line up in all views.
        QVERIFY(OpenAndShow());
        PropertiesPanel* panel = tab_->Properties();
        const auto field_left = [panel](const QString& name) {
            const QWidget* field = panel->Field(name);
            return field != nullptr ? field->mapTo(panel, QPoint(0, 0)).x() : -1;
        };
        QTRY_VERIFY(field_left(QStringLiteral("system_name")) > 0);
        const int system_left = field_left(QStringLiteral("system_name"));
        tab_->Scene()->SelectComponent("sensor");
        QTRY_VERIFY(field_left(QStringLiteral("component_name")) > 0);
        QCOMPARE(field_left(QStringLiteral("component_name")), system_left);
        for (const auto* label : panel->findChildren<QLabel*>()) {
            if (label->isVisible() && label->alignment().testFlag(Qt::AlignRight)) {
                QCOMPARE(label->width(), sidebar_form::LabelColumnWidth(*label));
            }
        }
    }

    void TheTableHasNoPathSwitch() {
        // Whether a String is a path is decided automatically; the table shows name, value and type only.
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("source");
        QTreeWidget* table = tab_->Properties()->Parameters()->Table();
        QCOMPARE(table->columnCount(), 3);
        const QTreeWidgetItem* label = tab_->Properties()->Parameters()->Item("label");
        QVERIFY(label != nullptr && !label->flags().testFlag(Qt::ItemIsUserCheckable));
        // "label" is no path (the FMU does not suggest one): a new value is saved as text, without vc:Path.
        QVERIFY(tab_->Properties()->Parameters()->CommitText("label", QStringLiteral("scenario2")).isEmpty());
        const auto saved = [this] {
            const ssp::SsdParameter* parameter = Parameter(*tab_->Document(), "source", "label");
            return parameter != nullptr ? std::optional<ssp::SsdParameter>(*parameter) : std::nullopt;
        };
        QTRY_VERIFY(saved().has_value() && saved()->value == "scenario2");
        QVERIFY(!saved()->is_path);
    }

    void AGuessedPathIsMarkedWhenItsValueIsSet() {
        // A String the FMU suggests as path is saved with vc:Path and relative to the system file, without a switch.
        ParameterTableView view;
        ssp::SsdDocument document;
        document.name = "system";
        ssp::SsdComponent component;
        component.name = "lidar";
        component.kind = cosim::NodeKind::kFmu;
        component.source = "/fmus/lidar.fmu";
        document.components.push_back(component);
        editor::ParameterRow row;
        row.name = "config_file";
        row.type = "String";
        row.value_type = ssp::ParameterType::kString;
        row.value = "lidar.json";
        row.default_value = "lidar.json";
        row.is_path = true;  // fmi::LooksLikePathParameter()
        view.SetRows("lidar", {row}, temp_->Path());
        std::optional<DocumentEdit> committed;
        view.SetCommitter([&committed](const DocumentEdit& edit, const QString& /*label*/) { committed = edit; });

        QVERIFY(view.CommitText("config_file", QStringLiteral("scans/lidar.json")).isEmpty());

        QVERIFY(committed.has_value());
        const ssp::SsdDocument edited = (*committed)(document);
        const ssp::SsdParameter* parameter = Parameter(edited, "lidar", "config_file");
        QVERIFY(parameter != nullptr);
        QVERIFY(parameter->is_path);
        QCOMPARE(parameter->value, (temp_->Path() / "scans" / "lidar.json").lexically_normal().generic_u8string());
    }

    void BrowseSetsAPathRelativeToTheSystem() {
        QVERIFY(OpenAndShow());
        const std::filesystem::path chosen = temp_->Path() / "scenarios" / "cut-in.xosc";
        tab_->SetPathAsker([chosen](PathKind kind, const QString&, const QString&) { return kind == PathKind::kFile ? Path(chosen) : QString(); });
        tab_->Scene()->SelectComponent("source");
        ParameterTableView* parameters = tab_->Properties()->Parameters();
        parameters->Table()->setCurrentItem(parameters->Item("label"));

        QTest::mouseClick(parameters->BrowseButton(), Qt::LeftButton);

        QTRY_VERIFY(Parameter(*tab_->Document(), "source", "label")->is_path);
        QCOMPARE(Parameter(*tab_->Document(), "source", "label")->value, chosen.generic_u8string());
        QVERIFY(tab_->Save());
        QVERIFY(ReadFile(temp_->Path() / "three_nodes.ssd").find(R"(<ssv:String value="scenarios/cut-in.xosc"/>)") != std::string::npos);
    }

    void SystemSettingsChangeTheSavedDefaultExperiment() {
        // The settings are values of the SSD.
        QVERIFY(OpenAndShow());
        QCOMPARE(tab_->Properties()->Field(QStringLiteral("stop_time"))->text(), QStringLiteral("50"));
        QVERIFY(Enter(QStringLiteral("stop_time"), QStringLiteral("20")));
        QTRY_COMPARE(tab_->Document()->experiment.stop_time, std::optional<std::string>("20"));
        QVERIFY(Choose(QStringLiteral("end_type"), QStringLiteral("First component finishes")));
        QTRY_COMPARE(tab_->Document()->experiment.end_type, std::optional<cosim::EndType>(cosim::EndType::kFirstComponent));

        QVERIFY(tab_->Save());

        const std::string saved = ReadFile(temp_->Path() / "three_nodes.ssd");
        QVERIFY(saved.find(R"(<ssd:DefaultExperiment startTime="0" stopTime="20">)") != std::string::npos);
        QVERIFY(saved.find(R"(<vc:Experiment endType="first-component"/>)") != std::string::npos);
    }

    void ThePacingIsSavedInTheSystem() {
        QVERIFY(OpenAndShow());
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Pacing")), QStringLiteral("Not set"));
        QVERIFY(Choose(QStringLiteral("system_pacing"), QStringLiteral("Unlimited")));
        QTRY_COMPARE(tab_->Document()->experiment.pacing, std::optional<cosim::PacingMode>(cosim::PacingMode::kUnlimited));

        QVERIFY(tab_->Save());

        QVERIFY(ReadFile(temp_->Path() / "three_nodes.ssd").find(R"(<vc:Experiment endType="end-time" pacing="unlimited"/>)") != std::string::npos);
        QVERIFY(Choose(QStringLiteral("system_pacing"), QStringLiteral("Not set")));
        QTRY_VERIFY(!tab_->Document()->experiment.pacing);
    }

    void TheExecutionModeIsSavedInTheSystem() {
        QVERIFY(OpenAndShow());
        QCOMPARE(tab_->Properties()->Property(QStringLiteral("Execution")), QStringLiteral("Sequential"));
        QVERIFY(Choose(QStringLiteral("system_execution"), QStringLiteral("Parallel")));
        QTRY_COMPARE(tab_->Document()->experiment.execution, std::optional<cosim::ExecutionMode>(cosim::ExecutionMode::kParallel));
        QCOMPARE(*tab_->System()->UndoLabel(), std::string("Set Execution Mode"));

        QVERIFY(tab_->Save());

        QVERIFY(ReadFile(temp_->Path() / "three_nodes.ssd").find(R"(<vc:Experiment endType="end-time" execution="parallel"/>)") != std::string::npos);
        // Back to the default, which is not stored.
        QVERIFY(Choose(QStringLiteral("system_execution"), QStringLiteral("Sequential")));
        QTRY_VERIFY(!tab_->Document()->experiment.execution);
    }

    void AnFmuCanBeExcludedFromParallelExecution() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("sensor");
        auto* exclude = tab_->Properties()->findChild<QCheckBox*>(QStringLiteral("exclude_from_parallel"));
        QVERIFY(exclude != nullptr);
        QVERIFY(!exclude->isChecked());

        exclude->click();

        QTRY_VERIFY(editor::FindComponent(*tab_->Document(), "sensor")->exclude_from_parallel);
        QCOMPARE(*tab_->System()->UndoLabel(), std::string("Exclude sensor from Parallel Execution"));
        QVERIFY(tab_->Save());
        QVERIFY(ReadFile(temp_->Path() / "three_nodes.ssd").find(R"(excludeFromParallelExecution="true")") != std::string::npos);
        QVERIFY(tab_->Undo());
        QVERIFY(!editor::FindComponent(*tab_->Document(), "sensor")->exclude_from_parallel);
        // Only FMUs have it.
        tab_->Scene()->SelectComponent("view");
        QVERIFY(tab_->Properties()->findChild<QCheckBox*>(QStringLiteral("exclude_from_parallel")) == nullptr);
    }

    void AnEmptyEndTimeRunsUntilStopped() {
        QVERIFY(OpenAndShow());
        QVERIFY(Enter(QStringLiteral("stop_time"), QString()));
        QTRY_VERIFY(!tab_->Document()->experiment.stop_time);
        QCOMPARE(tab_->Properties()->Field(QStringLiteral("stop_time"))->placeholderText(), QStringLiteral("None: runs until stopped"));
    }

    void AStartTimeAfterTheEndTimeIsRefusedAndMarked() {
        QVERIFY(OpenAndShow());
        QVERIFY(Enter(QStringLiteral("start_time"), QStringLiteral("60")));
        QTRY_VERIFY(!tab_->Properties()->Field(QStringLiteral("start_time"))->IsValid());
        QVERIFY(tab_->Properties()->Field(QStringLiteral("start_time"))->toolTip().contains(QStringLiteral("after the start time")));
        QCOMPARE(tab_->Document()->experiment.start_time, std::optional<std::string>("0"));
        QVERIFY(!tab_->System()->UndoLabel());
    }

    void TheSystemAndComponentsAreRenamed() {
        QVERIFY(OpenAndShow());
        ValidatedLineEdit* system = tab_->Properties()->Field(QStringLiteral("system_name"));
        system->setFocus();
        system->selectAll();
        Type(QStringLiteral("demo"));
        Key(Qt::Key_Return);
        QTRY_COMPARE(tab_->Document()->name, std::string("demo"));

        tab_->Scene()->SelectComponent("sensor");
        ValidatedLineEdit* name = tab_->Properties()->Field(QStringLiteral("component_name"));
        name->setFocus();
        name->selectAll();
        Type(QStringLiteral("source"));  // used already
        QVERIFY(!name->IsValid());
        name->selectAll();
        Type(QStringLiteral("lidar"));
        Key(Qt::Key_Return);
        QTRY_VERIFY(editor::FindComponent(*tab_->Document(), "lidar") != nullptr);
        QCOMPARE(tab_->Scene()->SelectedComponent(), std::optional<std::string>("lidar"));
    }

    void TheVisualizerChoosesItsGroundTruthSource() {
        QVERIFY(OpenAndShow());
        tab_->Scene()->SelectComponent("view");
        auto* first = tab_->Properties()->findChild<QRadioButton*>(QStringLiteral("ground_truth_OSMPIn[1]"));
        auto* second = tab_->Properties()->findChild<QRadioButton*>(QStringLiteral("ground_truth_OSMPIn[2]"));
        QVERIFY(first != nullptr && second != nullptr);
        QVERIFY(second->isChecked());

        first->click();

        QTRY_COMPARE(editor::FindComponent(*tab_->Document(), "view")->ground_truth_input, std::optional<std::string>("OSMPIn[1]"));
    }

    void ATraceWriterOfAnUntitledSystemNeedsAnOutputFolder() {
        // The folder is set in the properties; until then the system has an Error that blocks Run.
        QVERIFY(AddUntitledTraceWriter());
        QVERIFY(HasProblem(tab_->Problems(), "has no output folder"));
        ValidatedLineEdit* folder = tab_->Properties()->Field(QStringLiteral("output_folder"));
        QVERIFY(folder != nullptr && folder->text().isEmpty());
        QVERIFY(Enter(QStringLiteral("output_folder"), QStringLiteral("relative")));
        QVERIFY(!tab_->Properties()->Field(QStringLiteral("output_folder"))->IsValid());  // no system folder yet

        const std::filesystem::path output = temp_->Path() / "traces";
        QVERIFY(Enter(QStringLiteral("output_folder"), Path(output)));

        QTRY_VERIFY(!HasProblem(tab_->Problems(), "has no output folder"));
        const ssp::SsdParameter* parameter = Parameter(*tab_->Document(), "TraceWriter", "output_folder");
        QVERIFY(parameter != nullptr && parameter->is_path);
        QCOMPARE(parameter->value, output.generic_u8string());
    }

    void SaveAsGivesATraceWriterWithoutAFolderTheDefaultOutputFolder() {
        // The first save sets the system folder's "output", and the Error that blocks Run is gone.
        QVERIFY(AddUntitledTraceWriter());
        QVERIFY(HasProblem(tab_->Problems(), "has no output folder"));

        QVERIFY(tab_->SaveAs(Path(temp_->Path() / "recording.ssd")));

        QVERIFY(!HasProblem(tab_->Problems(), "has no output folder"));
        QVERIFY(!tab_->IsModified());
        const ssp::SsdParameter* parameter = Parameter(*tab_->Document(), "TraceWriter", "output_folder");
        QVERIFY(parameter != nullptr && parameter->is_path);
        QCOMPARE(parameter->value, (temp_->Path() / "output").generic_u8string());
    }

    void TheFormatOfATraceWriterIsChosenInItsProperties() {
        // Binary traces are the default and leave the parameter out; MCAP sets it.
        QVERIFY(AddUntitledTraceWriter());
        auto* format = tab_->Properties()->findChild<QComboBox*>(QStringLiteral("format"));
        QVERIFY(format != nullptr);
        QCOMPARE(format->currentText(), QStringLiteral("Binary trace (.osi)"));
        QVERIFY(Parameter(*tab_->Document(), "TraceWriter", "format") == nullptr);

        QVERIFY(Choose(QStringLiteral("format"), QStringLiteral("Multi channel trace (.mcap)")));
        QTRY_VERIFY(Parameter(*tab_->Document(), "TraceWriter", "format") != nullptr);
        QCOMPARE(Parameter(*tab_->Document(), "TraceWriter", "format")->value, std::string("mcap"));

        QVERIFY(Choose(QStringLiteral("format"), QStringLiteral("Binary trace (.osi)")));
        QTRY_VERIFY(Parameter(*tab_->Document(), "TraceWriter", "format") == nullptr);
    }

    void BrowseChoosesTheOutputFolder() {
        QVERIFY(AddUntitledTraceWriter());
        const std::filesystem::path browsed = temp_->Path() / "browsed";
        tab_->SetPathAsker([browsed](PathKind kind, const QString&, const QString&) { return kind == PathKind::kFolder ? Path(browsed) : QString(); });
        auto* browse = tab_->Properties()->findChild<QPushButton*>(QStringLiteral("browse_output_folder"));
        QVERIFY(browse != nullptr);

        QTest::mouseClick(browse, Qt::LeftButton);

        QTRY_VERIFY(Parameter(*tab_->Document(), "TraceWriter", "output_folder") != nullptr);
        QCOMPARE(Parameter(*tab_->Document(), "TraceWriter", "output_folder")->value, browsed.generic_u8string());
    }

    void ATracePlayerOfANewSystemNeedsATraceFileChosenWithBrowse() {
        // Without a trace file the system has an Error that blocks Run; Browse asks for a trace, not any file.
        QVERIFY(AddUntitledTracePlayer());
        QVERIFY(HasProblem(tab_->Problems(), "has no trace file"));
        const std::filesystem::path trace = temp_->Path() / "drive.mcap";
        std::ofstream(trace) << "mcap";
        tab_->SetPathAsker([trace](PathKind kind, const QString&, const QString&) { return kind == PathKind::kTrace ? Path(trace) : QString(); });
        auto* browse = tab_->Properties()->findChild<QPushButton*>(QStringLiteral("browse_trace_file"));
        QVERIFY(browse != nullptr);

        QTest::mouseClick(browse, Qt::LeftButton);

        QTRY_VERIFY(Parameter(*tab_->Document(), "TracePlayer", "trace_file") != nullptr);
        const ssp::SsdParameter* file = Parameter(*tab_->Document(), "TracePlayer", "trace_file");
        QVERIFY(file->is_path);
        QCOMPARE(file->value, trace.generic_u8string());
        QTRY_VERIFY(!HasProblem(tab_->Problems(), "has no trace file"));
    }

    void ATracePlayerTakesAChannelAndAStepSize() {
        QVERIFY(AddUntitledTracePlayer());
        QCOMPARE(tab_->Properties()->Field(QStringLiteral("step_size"))->placeholderText(), QStringLiteral("Rate of the trace"));

        QVERIFY(Enter(QStringLiteral("channel"), QStringLiteral("Esmini.OSMPSensorViewOut")));
        QVERIFY(Enter(QStringLiteral("step_size"), QStringLiteral("1/30")));

        QTRY_VERIFY(Parameter(*tab_->Document(), "TracePlayer", "channel") != nullptr);
        QCOMPARE(Parameter(*tab_->Document(), "TracePlayer", "channel")->value, std::string("Esmini.OSMPSensorViewOut"));
        QTRY_COMPARE(editor::FindComponent(*tab_->Document(), "TracePlayer")->step_size, std::optional<std::string>("1/30"));
    }

    void RecordAddsConnectedTraceWriters() {
        // Ordinary trace writer nodes, writing to the system folder's "output".
        QVERIFY(OpenAndShow());
        QVERIFY(tab_->RecordOutput("sensor", "OSMPSensorDataOut"));
        const ssp::SsdDocument& document = *tab_->Document();
        const ssp::SsdComponent* writer = editor::FindComponent(document, "Record_sensor");
        QVERIFY(writer != nullptr);
        QCOMPARE(writer->kind, cosim::NodeKind::kTraceWriter);
        QCOMPARE(Parameter(document, "Record_sensor", "output_folder")->value, (temp_->Path() / "output").generic_u8string());
        QVERIFY(std::any_of(document.connections.begin(), document.connections.end(),
                            [](const ssp::SsdConnection& connection) { return connection.from.node == "sensor" && connection.to.node == "Record_sensor"; }));
        QCOMPARE(tab_->Scene()->SelectedComponent(), std::optional<std::string>("Record_sensor"));
        // The new node is right of its producer.
        QVERIFY(tab_->Scene()->Node("Record_sensor")->pos().x() > tab_->Scene()->Node("sensor")->pos().x());

        // Record all: only the stream not recorded yet gets a trace writer, in one undo step.
        tab_->Scene()->SelectComponent("view");
        auto* record_all = tab_->Properties()->findChild<QPushButton*>(QStringLiteral("record_all"));
        QVERIFY(record_all != nullptr && record_all->isEnabled());
        QTest::mouseClick(record_all, Qt::LeftButton);
        QTRY_VERIFY(editor::FindComponent(*tab_->Document(), "Record_source") != nullptr);
        QCOMPARE(tab_->Document()->components.size(), std::size_t {5});
        QVERIFY(tab_->Undo());
        QCOMPARE(tab_->Document()->components.size(), std::size_t {4});
    }

    void AChangedFmuIsUpdatedAndAMissingOneLocated() {
        // The SSD's ports stay until "Update Node"; "Locate FMU..." points the node to another file.
        QVERIFY(OpenAndShow());
        QVERIFY(tab_->ApplyPropertyEdit(
                        [](const ssp::SsdDocument& document) {
                            ssp::SsdDocument edited = document;
                            for (auto& component : edited.components) {
                                if (component.name == "sensor") {
                                    component.ports.push_back(ssp::SsdPort {"OSMPOldOut", ssp::PortDirection::kOutput, {}});
                                }
                            }
                            return edited;
                        },
                        QStringLiteral("Old port"))
                    .isEmpty());
        tab_->Scene()->SelectComponent("sensor");
        auto* update = tab_->Properties()->findChild<QPushButton*>(QStringLiteral("update_node"));
        QVERIFY(update != nullptr);
        QVERIFY(tab_->Properties()->Property(QStringLiteral("Ports")).contains(QStringLiteral("OSMPOldOut")));

        QTest::mouseClick(update, Qt::LeftButton);

        const auto ports = [this] { return editor::FindComponent(*tab_->Document(), "sensor")->ports.size(); };
        QTRY_COMPARE(ports(), std::size_t {2});
        QVERIFY(tab_->Properties()->findChild<QPushButton*>(QStringLiteral("update_node")) == nullptr);

        // Locate: the FMU was moved.
        const std::filesystem::path moved = temp_->Path() / "moved" / "TestSensor.fmu";
        std::filesystem::create_directories(moved.parent_path());
        std::filesystem::rename(temp_->Path() / "fmus" / "TestSensor.fmu", moved);
        tab_->SetPathAsker([moved](PathKind kind, const QString&, const QString&) { return kind == PathKind::kFmu ? Path(moved) : QString(); });
        QVERIFY(tab_->LocateFmu("sensor"));
        QCOMPARE(editor::FindComponent(*tab_->Document(), "sensor")->source, moved.generic_u8string());
        QCOMPARE(*tab_->System()->UndoLabel(), std::string("Locate FMU of sensor"));
        QVERIFY(QTest::qWaitFor([this] { return tab_->InterfacesComplete(); }, kInterfaceTimeoutMilliseconds));
    }

    void TheUndoKeyUndoesTheTextOfAFocusedField() {
        // Undo, Redo, Delete and Select All act on the text of a focused field, not on the system.
        QVERIFY(OpenWithStepSizeEdit());
        ValidatedLineEdit* name = FocusName();
        QVERIFY(name != nullptr);
        Type(QStringLiteral("_x"));
        QCOMPARE(name->text(), QStringLiteral("sensor_x"));

        Key(Qt::Key_Z, Qt::ControlModifier);

        QCOMPARE(name->text(), QStringLiteral("sensor"));
        QCOMPARE(editor::FindComponent(*tab_->Document(), "sensor")->step_size, std::optional<std::string>("0.2"));
    }

    void TheUndoMenuEntryIsForwardedToAFocusedField() {
        QVERIFY(OpenWithStepSizeEdit());
        ValidatedLineEdit* name = FocusName();
        QVERIFY(name != nullptr);
        Type(QStringLiteral("_y"));

        tab_->UndoAction()->trigger();

        QCOMPARE(name->text(), QStringLiteral("sensor"));
        QCOMPARE(editor::FindComponent(*tab_->Document(), "sensor")->step_size, std::optional<std::string>("0.2"));
    }

    void SelectAllAndDeleteEditTheTextOfAFocusedField() {
        QVERIFY(OpenWithStepSizeEdit());
        ValidatedLineEdit* name = FocusName();
        QVERIFY(name != nullptr);

        tab_->SelectAllAction()->trigger();
        QCOMPARE(name->selectedText(), QStringLiteral("sensor"));
        Key(Qt::Key_Delete);
        QCOMPARE(name->text(), QString());
        tab_->DeleteAction()->trigger();

        QVERIFY(editor::FindComponent(*tab_->Document(), "sensor") != nullptr);
    }

    void DeleteInThePropertiesKeepsTheNode() {
        // Delete with the focus in the parameter table (no text field) does not remove the selected node.
        QVERIFY(OpenWithStepSizeEdit());
        QTreeWidget* table = tab_->Properties()->Table();
        table->setFocus();
        QVERIFY(QTest::qWaitFor([table] { return QApplication::focusWidget() == table; }));

        QKeyEvent press(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
        QApplication::sendEvent(table, &press);
        tab_->DeleteAction()->trigger();  // as the shortcut does

        QVERIFY(editor::FindComponent(*tab_->Document(), "sensor") != nullptr);
    }

    void OnTheCanvasTheShortcutsEditTheSystem() {
        QVERIFY(OpenWithStepSizeEdit());
        tab_->View()->setFocus();
        QVERIFY(QTest::qWaitFor([this] { return QApplication::focusWidget() == static_cast<QWidget*>(tab_->View()); }));

        tab_->UndoAction()->trigger();

        QVERIFY(!editor::FindComponent(*tab_->Document(), "sensor")->step_size);
    }

    void NothingCanBeEditedWhileLocked() {
        QVERIFY(OpenAndShow());
        tab_->SetLocked(true);
        tab_->Scene()->SelectComponent("sensor");
        QVERIFY(tab_->Properties()->Field(QStringLiteral("step_size"))->isReadOnly());
        QVERIFY(!tab_->Properties()->findChild<QPushButton*>(QStringLiteral("locate_fmu"))->isEnabled());
        QVERIFY(!(tab_->Properties()->Parameters()->Item("error_at")->flags() & Qt::ItemIsEditable));
        tab_->SetLocked(false);
        QVERIFY(!tab_->Properties()->Field(QStringLiteral("step_size"))->isReadOnly());
    }

   private:  // NOLINT(readability-redundant-access-specifiers): ends the moc slot section
    void Key(const Qt::Key key, const Qt::KeyboardModifiers modifiers = Qt::NoModifier) { test::PressKey(tab_.get(), key, modifiers); }

    void Type(const QString& text) { test::TypeText(tab_.get(), text); }

    // Types a text into a field of the properties panel and presses Enter.
    bool Enter(const QString& field_name, const QString& text) {
        ValidatedLineEdit* field = tab_->Properties()->Field(field_name);
        if (field == nullptr) {
            return false;
        }
        field->setFocus();
        field->selectAll();
        if (text.isEmpty()) {
            Key(Qt::Key_Delete);
        } else {
            Type(text);
        }
        Key(Qt::Key_Return);
        return true;
    }

    // Chooses an entry of a choice of the properties panel as the user does.
    bool Choose(const QString& name, const QString& text) {
        auto* box = tab_->Properties()->findChild<QComboBox*>(name);
        if (box == nullptr || box->findText(text) < 0) {
            return false;
        }
        box->setCurrentIndex(box->findText(text));
        emit box->activated(box->currentIndex());
        return true;
    }

    // An untitled system with a trace writer, which is selected.
    bool AddUntitledTracePlayer() {
        if (!tab_->NewSystem()) {
            return false;
        }
        tab_->show();
        return QTest::qWaitForWindowExposed(tab_.get()) && tab_->AddBuiltIn(cosim::NodeKind::kTracePlayer, QPointF());
    }

    bool AddUntitledTraceWriter() {
        if (!tab_->NewSystem()) {
            return false;
        }
        tab_->show();
        return QTest::qWaitForWindowExposed(tab_.get()) && tab_->AddBuiltIn(cosim::NodeKind::kTraceWriter, QPointF());
    }

    // The fixture with the sensor's step size set to 0.2 in the panel (one undo step), the sensor selected.
    bool OpenWithStepSizeEdit() {
        if (!OpenAndShow()) {
            return false;
        }
        tab_->Scene()->SelectComponent("sensor");
        return Enter(QStringLiteral("step_size"), QStringLiteral("0.2")) &&
               QTest::qWaitFor([this] { return tab_->System()->UndoLabel().has_value() && tab_->UndoAction()->isEnabled(); });
    }

    // Puts the focus into the selected component's name field, with the cursor at the end.
    ValidatedLineEdit* FocusName() {
        ValidatedLineEdit* name = tab_->Properties()->Field(QStringLiteral("component_name"));
        if (name == nullptr) {
            return nullptr;
        }
        name->setFocus();
        if (!QTest::qWaitFor([name] { return QApplication::focusWidget() == name; })) {
            return nullptr;
        }
        name->end(false);
        return name;
    }

    bool OpenAndShow() {
        const std::filesystem::path folder = temp_->Path();
        std::filesystem::create_directories(folder / "fmus");
        std::ofstream(folder / "three_nodes.ssd") << ReadFixture();
        for (const char* fmu : {"TestSource", "TestSensor"}) {
            std::filesystem::copy_file(TestFmu(fmu), folder / "fmus" / (std::string(fmu) + ".fmu"), std::filesystem::copy_options::overwrite_existing);
        }
        if (!tab_->OpenSystem(Path(folder / "three_nodes.ssd"))) {
            return false;
        }
        tab_->show();
        tab_->activateWindow();
        return QTest::qWaitForWindowActive(tab_.get()) && QTest::qWaitFor([this] { return tab_->InterfacesComplete(); }, kInterfaceTimeoutMilliseconds);
    }

    std::unique_ptr<test::TempDirectory> temp_;
    std::shared_ptr<test::CollectingSink> sink_;
    std::unique_ptr<OrchestrationTab> tab_;
};

}  // namespace vecosim::gui

QTEST_MAIN(vecosim::gui::PropertiesEditingTest)
#include "properties_editing_test.moc"
