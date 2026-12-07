// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_editor.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "editor/system_edits.h"
#include "editor_test_support.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_writer.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::editor {
namespace {

using testing::HasSubstr;

std::filesystem::path ForeignFixture() { return std::filesystem::path(VECOSIM_SSP_TEST_DATA_DIR) / "foreign" / "easyssp_openmcx.ssd"; }

std::string ReadText(const std::filesystem::path& file) {
    const std::ifstream stream(file, std::ios::binary);
    std::ostringstream text;
    text << stream.rdbuf();
    return text.str();
}

// An FMU on the drive of the temporary folder, where the tests save their systems: on Windows, an FMU on another drive
// cannot be saved relative to the system file.
std::string LidarFmu() { return std::filesystem::temp_directory_path().root_name().generic_u8string() + "/fmus/lidar.fmu"; }

auto AddLidar() {
    return [](const ssp::SsdDocument& document) {
        return AddFmu(document, LidarFmu(), *test::Interface({test::Port("OSMPSensorViewIn", fmi::OsmpPortKind::kInput, "SensorView")}), CanvasPoint {});
    };
}

TEST(SystemEditorTest, StartsWithAnUntitledEmptySystem) {
    const SystemEditor editor;
    EXPECT_EQ(editor.DisplayName(), "Untitled");
    EXPECT_EQ(editor.Document().name, "Untitled");
    EXPECT_TRUE(editor.Document().components.empty());
    EXPECT_FALSE(editor.Document().experiment.stop_time);
    EXPECT_FALSE(editor.IsModified());
    EXPECT_FALSE(editor.Path());
    EXPECT_TRUE(editor.Issues().empty());
}

TEST(SystemEditorTest, EveryEditIsOneUndoStepAndChecksTheSystem) {
    SystemEditor editor;
    ASSERT_TRUE(editor.Apply(AddLidar(), "Add FMU"));
    EXPECT_TRUE(editor.IsModified());
    EXPECT_EQ(editor.UndoLabel(), "Add FMU");
    // The unconnected input and the missing visualizer are problems now.
    EXPECT_EQ(editor.Issues().size(), 2U);
    const ssp::SsdDocument added = editor.Document();

    EXPECT_TRUE(editor.Undo());
    EXPECT_TRUE(editor.Document() == SystemEditor().Document());
    EXPECT_TRUE(editor.Issues().empty());
    EXPECT_FALSE(editor.IsModified());
    EXPECT_EQ(editor.RedoLabel(), "Add FMU");
    EXPECT_TRUE(editor.Redo());
    EXPECT_TRUE(editor.Document() == added);
    EXPECT_EQ(editor.Issues().size(), 2U);
}

TEST(SystemEditorTest, ARefusedEditChangesNothing) {
    SystemEditor editor;
    editor.Apply([](const ssp::SsdDocument& document) { return AddBuiltIn(document, cosim::NodeKind::kVisualizer, CanvasPoint {}); }, "Add visualizer");
    const ssp::SsdDocument before = editor.Document();
    EXPECT_THROW(editor.Apply([](const ssp::SsdDocument& document) { return AddBuiltIn(document, cosim::NodeKind::kVisualizer, CanvasPoint {}); }, "Add visualizer"), EditError);
    EXPECT_TRUE(editor.Document() == before);
    EXPECT_EQ(editor.UndoLabel(), "Add visualizer");
    EXPECT_FALSE(editor.Apply([](const ssp::SsdDocument& document) { return document; }, "Nothing"));
}

TEST(SystemEditorTest, MovesOfOneDragAreOneUndoStep) {
    SystemEditor editor;
    editor.Apply(AddLidar(), "Add FMU");
    for (const double x : {10.0, 20.0, 30.0}) {
        editor.Apply([x](const ssp::SsdDocument& document) { return Move(document, {{"lidar", CanvasPoint {x, 0.0}}}, {}); }, "Move", "move:1");
    }
    EXPECT_EQ(CanvasPosition(*editor.Document().components[0].geometry), (CanvasPoint {30.0, 0.0}));
    editor.Undo();
    EXPECT_EQ(CanvasPosition(*editor.Document().components[0].geometry), (CanvasPoint {0.0, 0.0}));
}

TEST(SystemEditorTest, IsCleanAfterSavingAndAfterUndoingBackToTheSavedState) {
    const vecosim::test::TempDirectory folder;
    vecosim::test::CollectingReporter collecting;
    SystemEditor editor;
    EXPECT_THROW(editor.Save(collecting.reporter), std::logic_error);
    editor.Apply(AddLidar(), "Add FMU");
    const std::filesystem::path file = folder.Path() / "system.ssd";
    editor.SaveAs(file, collecting.reporter);
    EXPECT_FALSE(editor.IsModified());
    EXPECT_EQ(editor.DisplayName(), "system.ssd");
    EXPECT_EQ(editor.Issues().front().report.source, file.u8string());

    editor.Apply([](const ssp::SsdDocument& document) { return SetSystemName(document, "renamed"); }, "Rename system");
    EXPECT_TRUE(editor.IsModified());
    editor.Undo();
    EXPECT_FALSE(editor.IsModified());
    editor.Redo();
    editor.Save(collecting.reporter);
    EXPECT_FALSE(editor.IsModified());
    EXPECT_EQ(collecting.sink->Reports().size(), 0U);

    // Reopened, the saved system is the same document.
    const SystemEditor reopened = SystemEditor::Open(file, collecting.reporter);
    EXPECT_TRUE(reopened.Document() == editor.Document());
    EXPECT_FALSE(reopened.IsModified());
    EXPECT_EQ(reopened.FmuFiles(), std::vector<std::string> {LidarFmu()});
}

TEST(SystemEditorTest, SavingAFileOfAnotherToolSaysOnceThatItsCommentsAreDropped) {
    const vecosim::test::TempDirectory folder;
    const std::filesystem::path file = folder.Path() / "easy.ssd";
    std::filesystem::copy_file(ForeignFixture(), file);
    vecosim::test::CollectingReporter collecting;
    SystemEditor editor = SystemEditor::Open(file, collecting.reporter);
    const std::size_t read_reports = collecting.sink->Reports().size();
    editor.Apply([](const ssp::SsdDocument& document) { return SetStepSize(document, "sensor", "0.02"); }, "Step size");
    editor.Save(collecting.reporter);
    ASSERT_EQ(collecting.sink->Reports().size(), read_reports + 1);
    EXPECT_EQ(collecting.sink->Reports().back().severity, report::Severity::kInfo);
    EXPECT_THAT(collecting.sink->Reports().back().message, HasSubstr("comments"));
    editor.Save(collecting.reporter);
    EXPECT_EQ(collecting.sink->Reports().size(), read_reports + 1);

    // The other tools' content is still there, and the saved file is stable.
    const std::string saved = ReadText(file);
    EXPECT_THAT(saved, HasSubstr("com.easy-ssp.easy.ssp-model"));
    EXPECT_THAT(saved, HasSubstr(R"(<ssd:SystemGeometry x1="-904.0")"));
    SystemEditor again = SystemEditor::Open(file, collecting.reporter);
    again.Save(collecting.reporter);
    EXPECT_EQ(ReadText(file), saved);
}

TEST(SystemEditorTest, InterfacesFeedTheChecks) {
    SystemEditor editor;
    editor.Apply(AddLidar(), "Add FMU");
    editor.Apply([](const ssp::SsdDocument& document) { return SetParameter(document, "lidar", "range", ssp::ParameterType::kReal, "100"); }, "Parameter");
    const std::size_t without = editor.Issues().size();
    editor.SetInterface(LidarFmu(), test::Interface({test::Port("OSMPSensorViewIn", fmi::OsmpPortKind::kInput, "SensorView")}));
    ASSERT_EQ(editor.Issues().size(), without + 1);  // "range" is unknown to the FMU
    EXPECT_TRUE(std::any_of(editor.Issues().begin(), editor.Issues().end(), [](const ssp::ValidationIssue& issue) { return issue.parameter == "range"; }));
    EXPECT_EQ(editor.Interfaces().size(), 1U);
    editor.SetInterface(LidarFmu(), nullptr);
    EXPECT_EQ(editor.Issues().size(), without);
}

TEST(SystemEditorTest, AnFmuOnAnotherDriveCannotBeSavedRelativeToTheSystem) {
    // Windows paths: the FMU on D:, the system on C:; no relative path exists.
    SystemEditor editor;
    ASSERT_TRUE(editor.Apply(
        [](const ssp::SsdDocument& document) {
            return AddFmu(document, "D:/fmus/lidar.fmu", *test::Interface({test::Port("OSMPSensorViewIn", fmi::OsmpPortKind::kInput, "SensorView")}), CanvasPoint {});
        },
        "Add FMU"));

    try {
        static_cast<void>(ssp::FormatSsd(editor.Document(), "C:/systems", "C:/systems/system.ssd"));
        FAIL() << "the FMU on another drive was saved";
    } catch (const cosim::ConfigurationError& error) {
        EXPECT_THAT(error.Report().message, HasSubstr("another drive"));
        EXPECT_THAT(error.Report().hint, HasSubstr("drive"));
    }
    // The same drive works, in either letter case.
    EXPECT_THAT(ssp::FormatSsd(editor.Document(), "d:/systems", "d:/systems/system.ssd"), HasSubstr("source=\"../fmus/lidar.fmu\""));
}

TEST(SystemEditorTest, ANewSystemIsNamedAfterItsFirstFile) {
    const vecosim::test::TempDirectory folder;
    report::Reporter reporter;
    SystemEditor editor;
    ASSERT_TRUE(editor.Apply(AddLidar(), "Add FMU"));

    editor.SaveAs(folder.Path() / "lidar_test.ssd", reporter);

    EXPECT_EQ(editor.Document().name, "lidar_test");
    EXPECT_EQ(editor.UndoLabel(), "Name System");
    EXPECT_FALSE(editor.IsModified());
    EXPECT_THAT(ReadText(folder.Path() / "lidar_test.ssd"), HasSubstr(R"(name="lidar_test")"));
    // A second Save As keeps the name.
    editor.SaveAs(folder.Path() / "copy.ssd", reporter);
    EXPECT_EQ(editor.Document().name, "lidar_test");
}

TEST(SystemEditorTest, SaveAsRefusesAnFmuOnAnotherRootAndKeepsTheState) {
    const vecosim::test::TempDirectory temp;
    SystemEditor editor;
    ASSERT_TRUE(editor.Apply(
        [](const ssp::SsdDocument& document) {
            return AddFmu(document, "//server/share/lidar.fmu", *test::Interface({test::Port("OSMPSensorViewIn", fmi::OsmpPortKind::kInput, "SensorView")}), CanvasPoint {});
        },
        "Add FMU"));
    report::Reporter reporter;

    EXPECT_THROW(editor.SaveAs(temp.Path() / "system.ssd", reporter), cosim::ConfigurationError);

    EXPECT_FALSE(editor.Path());
    EXPECT_TRUE(editor.IsModified());
    EXPECT_EQ(editor.Document().name, "Untitled");
    EXPECT_EQ(editor.UndoLabel(), "Add FMU");
    EXPECT_FALSE(editor.RedoLabel());
    EXPECT_FALSE(std::filesystem::exists(temp.Path() / "system.ssd"));
}

const ssp::SsdParameter* OutputFolder(const ssp::SsdDocument& document, const std::string& writer) {
    const ssp::SsdComponent* component = FindComponent(document, writer);
    if (component == nullptr) {
        return nullptr;
    }
    const auto found = std::find_if(component->parameters.begin(), component->parameters.end(),
                                    [](const ssp::SsdParameter& parameter) { return parameter.name == ssp::kTraceWriterOutputFolder; });
    return found == component->parameters.end() ? nullptr : &*found;
}

bool HasMissingFolderError(const SystemEditor& editor) {
    return std::any_of(editor.Issues().begin(), editor.Issues().end(), [](const ssp::ValidationIssue& issue) {
        return issue.report.severity == report::Severity::kError && issue.report.message.find("has no output folder") != std::string::npos;
    });
}

// An untitled system with two trace writers, "TraceWriter" without a folder and "Recorder" with one.
SystemEditor UntitledWithTraceWriters(const std::filesystem::path& recorder_folder) {
    SystemEditor editor;
    EXPECT_TRUE(editor.Apply([](const ssp::SsdDocument& document) { return AddBuiltIn(document, cosim::NodeKind::kTraceWriter, CanvasPoint {}); }, "Add Trace Writer"));
    EXPECT_TRUE(editor.Apply(
        [&recorder_folder](const ssp::SsdDocument& document) {
            const ssp::SsdDocument added = AddBuiltIn(document, cosim::NodeKind::kTraceWriter, CanvasPoint {0.0, 200.0}, kDefaultNodeSize, recorder_folder.generic_u8string());
            return Rename(added, added.components.back().name, "Recorder");
        },
        "Add Trace Writer"));
    return editor;
}

TEST(SystemEditorTest, SaveAsGivesTraceWritersWithoutAFolderTheDefaultOutputFolder) {
    // the first save of an untitled system sets the folder a trace writer of a saved system gets when added.
    const vecosim::test::TempDirectory folder;
    const std::filesystem::path traces = folder.Path() / "traces";
    SystemEditor editor = UntitledWithTraceWriters(traces);
    ASSERT_TRUE(HasMissingFolderError(editor));
    report::Reporter reporter;
    const std::filesystem::path file = folder.Path() / "recording.ssd";

    editor.SaveAs(file, reporter);

    const ssp::SsdParameter* filled = OutputFolder(editor.Document(), "TraceWriter");
    ASSERT_NE(filled, nullptr);
    EXPECT_EQ(filled->value, (folder.Path() / "output").generic_u8string());
    EXPECT_TRUE(filled->is_path);
    const ssp::SsdParameter* kept = OutputFolder(editor.Document(), "Recorder");
    ASSERT_NE(kept, nullptr);
    EXPECT_EQ(kept->value, traces.generic_u8string());
    EXPECT_FALSE(HasMissingFolderError(editor));
    // Part of the saved document: unmodified, written as a path relative to the file, and one undo step with the name.
    EXPECT_FALSE(editor.IsModified());
    EXPECT_EQ(editor.UndoLabel(), "Name System and Set Output Folders");
    const std::string saved = ReadText(file);
    EXPECT_THAT(saved, HasSubstr(R"(<ssv:String value="output"/>)"));
    EXPECT_THAT(saved, HasSubstr(R"(<vc:Path parameter="output_folder"/>)"));
    vecosim::test::CollectingReporter collecting;
    const SystemEditor reopened = SystemEditor::Open(file, collecting.reporter);
    const ssp::SsdParameter* read = OutputFolder(reopened.Document(), "TraceWriter");
    ASSERT_NE(read, nullptr);
    EXPECT_EQ(read->value, filled->value);
    EXPECT_TRUE(read->is_path);
    EXPECT_FALSE(HasMissingFolderError(reopened));

    // Undo brings back the state before Save As, which differs from the file.
    ASSERT_TRUE(editor.Undo());
    EXPECT_EQ(OutputFolder(editor.Document(), "TraceWriter"), nullptr);
    EXPECT_TRUE(editor.IsModified());
    EXPECT_TRUE(HasMissingFolderError(editor));
}

TEST(SystemEditorTest, SaveAsIntoAnotherFolderFillsOnlyMissingOutputFolders) {
    const vecosim::test::TempDirectory folder;
    SystemEditor editor = UntitledWithTraceWriters(folder.Path() / "traces");
    report::Reporter reporter;
    editor.SaveAs(folder.Path() / "first.ssd", reporter);
    editor.Apply([](const ssp::SsdDocument& document) { return SetOutputFolder(document, "TraceWriter", ""); }, "Clear Output Folder");
    std::filesystem::create_directories(folder.Path() / "copy");

    editor.SaveAs(folder.Path() / "copy" / "second.ssd", reporter);

    EXPECT_EQ(OutputFolder(editor.Document(), "TraceWriter")->value, (folder.Path() / "copy" / "output").generic_u8string());
    EXPECT_EQ(OutputFolder(editor.Document(), "Recorder")->value, (folder.Path() / "traces").generic_u8string());
    EXPECT_EQ(editor.UndoLabel(), "Set Output Folders");
    EXPECT_FALSE(editor.IsModified());
    // Nothing to fill: a further Save As adds no undo step.
    editor.SaveAs(folder.Path() / "third.ssd", reporter);
    EXPECT_EQ(editor.UndoLabel(), "Set Output Folders");
    EXPECT_EQ(OutputFolder(editor.Document(), "TraceWriter")->value, (folder.Path() / "copy" / "output").generic_u8string());
}

TEST(SystemEditorTest, AFailedSaveAsSetsNoOutputFolders) {
    const vecosim::test::TempDirectory folder;
    SystemEditor editor = UntitledWithTraceWriters(folder.Path() / "traces");
    const ssp::SsdDocument before = editor.Document();
    report::Reporter reporter;

    EXPECT_ANY_THROW(editor.SaveAs(folder.Path() / "missing" / "system.ssd", reporter));

    EXPECT_TRUE(editor.Document() == before);
    EXPECT_FALSE(editor.Path());
    EXPECT_TRUE(editor.IsModified());
    EXPECT_EQ(editor.UndoLabel(), "Add Trace Writer");
    EXPECT_FALSE(editor.RedoLabel());
    EXPECT_TRUE(HasMissingFolderError(editor));
}

// A system with everything the editor writes: FMUs with parameters of every type (one a path), a step size, a
// visualizer with a chosen ground-truth input, a recording trace writer, moved nodes and the system settings.
SystemEditor EditedSystem(const std::filesystem::path& folder) {
    const auto esmini = test::Interface({test::Port("OSMPSensorViewOut", fmi::OsmpPortKind::kOutput, "SensorView")});
    const auto lidar =
        test::Interface({test::Port("OSMPSensorViewIn", fmi::OsmpPortKind::kInput, "SensorView"), test::Port("OSMPSensorDataOut", fmi::OsmpPortKind::kOutput, "SensorData")});
    const std::string esmini_fmu = (folder / "fmus" / "esmini.fmu").generic_u8string();
    const std::string lidar_fmu = (folder / "fmus" / "lidar.fmu").generic_u8string();
    const InterfaceMap interfaces {{esmini_fmu, esmini}, {lidar_fmu, lidar}};
    SystemEditor editor;
    const auto apply = [&editor](const std::function<ssp::SsdDocument(const ssp::SsdDocument&)>& edit) { EXPECT_TRUE(editor.Apply(edit, "Edit")); };
    apply([&](const ssp::SsdDocument& document) { return AddFmu(document, esmini_fmu, *esmini, CanvasPoint {}); });
    apply([&](const ssp::SsdDocument& document) { return AddFmu(document, lidar_fmu, *lidar, CanvasPoint {300.0, 0.0}); });
    apply([](const ssp::SsdDocument& document) { return AddBuiltIn(document, cosim::NodeKind::kVisualizer, CanvasPoint {600.0, 0.0}); });
    apply([&](const ssp::SsdDocument& document) { return Connect(document, interfaces, {"esmini", "OSMPSensorViewOut"}, {"lidar", "OSMPSensorViewIn"}); });
    apply([&](const ssp::SsdDocument& document) { return ConnectToVisualizer(document, interfaces, {"lidar", "OSMPSensorDataOut"}); });
    apply([&](const ssp::SsdDocument& document) { return ConnectToVisualizer(document, interfaces, {"esmini", "OSMPSensorViewOut"}); });
    apply([](const ssp::SsdDocument& document) { return SetGroundTruthInput(document, "Visualizer", std::string("OSMPIn[2]")); });
    apply([](const ssp::SsdDocument& document) { return SetParameter(document, "lidar", "mounting_position_x", ssp::ParameterType::kReal, "1.5"); });
    apply([](const ssp::SsdDocument& document) { return SetParameter(document, "lidar", "beam_count", ssp::ParameterType::kInteger, "32"); });
    apply([](const ssp::SsdDocument& document) { return SetParameter(document, "lidar", "noise", ssp::ParameterType::kBoolean, "true"); });
    apply([&](const ssp::SsdDocument& document) {
        return SetParameter(document, "esmini", "xosc_path", ssp::ParameterType::kString, (folder / "scenarios" / "cut-in.xosc").generic_u8string());
    });
    apply([](const ssp::SsdDocument& document) { return SetPathParameter(document, "esmini", "xosc_path", true); });
    apply([](const ssp::SsdDocument& document) { return SetParameter(document, "esmini", "label", ssp::ParameterType::kString, "Straße <A&B>"); });
    apply([](const ssp::SsdDocument& document) { return SetStepSize(document, "lidar", "1/30"); });
    apply([&](const ssp::SsdDocument& document) {
        return RecordOutput(document, interfaces, {"lidar", "OSMPSensorDataOut"}, CanvasPoint {300.0, 300.0}, kDefaultNodeSize, (folder / "traces").generic_u8string());
    });
    apply([](const ssp::SsdDocument& document) { return Move(document, {{"esmini", CanvasPoint {-48.0, 24.0}}}, {{"esmini", kDefaultNodeSize}}); });
    apply([](const ssp::SsdDocument& document) { return Rename(document, "esmini", "scenario"); });
    apply([](const ssp::SsdDocument& document) {
        ssp::SsdExperiment settings;
        settings.start_time = "0.5";
        settings.stop_time = "30";
        settings.end_type = cosim::EndType::kEndTime;
        settings.pacing = cosim::PacingMode::kUnlimited;
        return SetExperiment(document, settings);
    });
    return editor;
}

TEST(SystemEditorTest, SaveAsAndReopenGiveTheSameDocument) {
    // the document the editor built equals the one read from its file, including parameter sets, and
    // saving the reopened document writes the same bytes.
    const vecosim::test::TempDirectory folder;
    SystemEditor editor = EditedSystem(folder.Path());
    vecosim::test::CollectingReporter collecting;
    const std::filesystem::path file = folder.Path() / "system.ssd";
    editor.SaveAs(file, collecting.reporter);

    SystemEditor reopened = SystemEditor::Open(file, collecting.reporter);

    EXPECT_TRUE(reopened.Document() == editor.Document());
    EXPECT_EQ(ssp::FormatSsd(reopened.Document(), file.parent_path().generic_u8string(), file.u8string()),
              ssp::FormatSsd(editor.Document(), file.parent_path().generic_u8string(), file.u8string()));
    const std::filesystem::path copy = folder.Path() / "copy.ssd";
    reopened.SaveAs(copy, collecting.reporter);
    EXPECT_EQ(ReadText(copy), ReadText(file));
    EXPECT_FALSE(reopened.IsModified());
}

TEST(SystemEditorTest, AParameterSetNameOfAnotherToolIsKept) {
    // The writer's own name "parameters" is no foreign content, another tool's name is.
    const vecosim::test::TempDirectory folder;
    const std::filesystem::path file = folder.Path() / "named.ssd";
    {
        std::ofstream stream(file, std::ios::binary);
        stream << R"(<?xml version="1.0" encoding="UTF-8"?>
<ssd:SystemStructureDescription xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssd="http://ssp-standard.org/SSP1/SystemStructureDescription" xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues" version="1.0" name="named">
  <ssd:System name="named">
    <ssd:Elements>
      <ssd:Component name="a" source="a.fmu">
        <ssd:ParameterBindings>
          <ssd:ParameterBinding>
            <ssd:ParameterValues>
              <ssv:ParameterSet version="1.0" name="easySSP set">
                <ssv:Parameters>
                  <ssv:Parameter name="x"><ssv:Real value="1"/></ssv:Parameter>
                </ssv:Parameters>
              </ssv:ParameterSet>
            </ssd:ParameterValues>
          </ssd:ParameterBinding>
        </ssd:ParameterBindings>
      </ssd:Component>
      <ssd:Component name="b" source="b.fmu">
        <ssd:ParameterBindings>
          <ssd:ParameterBinding>
            <ssd:ParameterValues>
              <ssv:ParameterSet version="1.0" name="parameters">
                <ssv:Parameters>
                  <ssv:Parameter name="x"><ssv:Real value="2"/></ssv:Parameter>
                </ssv:Parameters>
              </ssv:ParameterSet>
            </ssd:ParameterValues>
          </ssd:ParameterBinding>
        </ssd:ParameterBindings>
      </ssd:Component>
    </ssd:Elements>
  </ssd:System>
</ssd:SystemStructureDescription>
)";
    }
    vecosim::test::CollectingReporter collecting;
    const SystemEditor editor = SystemEditor::Open(file, collecting.reporter);

    const ssp::SsdComponent* a = FindComponent(editor.Document(), "a");
    const ssp::SsdComponent* b = FindComponent(editor.Document(), "b");
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_EQ(a->parameter_set.attributes.size(), std::size_t {1});
    EXPECT_EQ(a->parameter_set.attributes[0].value, "easySSP set");
    EXPECT_TRUE(b->parameter_set.Empty());
    const std::string written = ssp::FormatSsd(editor.Document(), folder.Path().generic_u8string(), file.u8string());
    EXPECT_THAT(written, HasSubstr(R"(<ssv:ParameterSet version="1.0" name="easySSP set">)"));
    EXPECT_THAT(written, HasSubstr(R"(<ssv:ParameterSet version="1.0" name="parameters">)"));
}

}  // namespace
}  // namespace vecosim::editor
