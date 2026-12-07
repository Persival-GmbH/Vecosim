// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Copies of the example systems for Help > Open Example System.

#include "editor/example_copy.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <gtest/gtest.h>

#include "cosim/cosim_error.h"
#include "editor/system_editor.h"
#include "ssp/ssd_paths.h"
#include "ssp/ssd_reader.h"
#include "support/collecting_reporter.h"
#include "support/temp_directory.h"

namespace vecosim::editor {
namespace {

// An example system in the installed layout: an FMU of the bundled folder (../../../fmus), one next to the system, a
// scenario in ../../xosc and a trace writer writing into "output".
constexpr const char* kExampleSsd = R"(<?xml version="1.0" encoding="UTF-8"?>
<ssd:SystemStructureDescription version="1.0" name="demo"
    xmlns:ssd="http://ssp-standard.org/SSP1/SystemStructureDescription"
    xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon"
    xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues"
    xmlns:vc="http://persival.de/vecosim/ssd/1">
  <ssd:System name="demo" description="A demo.">
    <ssd:Elements>
      <ssd:Component name="scenario" source="../../../fmus/bundled.fmu" implementation="CoSimulation">
        <ssd:Connectors>
          <ssd:Connector name="OSMPSensorViewOut.base.lo" kind="output"><ssc:Integer/></ssd:Connector>
          <ssd:Connector name="OSMPSensorViewOut.base.hi" kind="output"><ssc:Integer/></ssd:Connector>
          <ssd:Connector name="OSMPSensorViewOut.size" kind="output"><ssc:Integer/></ssd:Connector>
        </ssd:Connectors>
        <ssd:ParameterBindings>
          <ssd:ParameterBinding>
            <ssd:ParameterValues>
              <ssv:ParameterSet version="1.0" name="parameters">
                <ssv:Parameters>
                  <ssv:Parameter name="xosc_path"><ssv:String value="../../xosc/scenario.xosc"/></ssv:Parameter>
                  <ssv:Parameter name="label"><ssv:String value="output"/></ssv:Parameter>
                </ssv:Parameters>
              </ssv:ParameterSet>
            </ssd:ParameterValues>
          </ssd:ParameterBinding>
        </ssd:ParameterBindings>
        <ssd:Annotations>
          <ssc:Annotation type="de.persival.vecosim"><vc:Component><vc:Paths><vc:Path parameter="xosc_path"/></vc:Paths></vc:Component></ssc:Annotation>
        </ssd:Annotations>
      </ssd:Component>
      <ssd:Component name="local" source="fmus/local.fmu" implementation="CoSimulation"/>
      <ssd:Component name="writer" type="application/x-vecosim-trace-writer" source="urn:de.persival.vecosim:trace-writer">
        <ssd:Connectors>
          <ssd:Connector name="OSMPIn.base.lo" kind="input"><ssc:Integer/></ssd:Connector>
          <ssd:Connector name="OSMPIn.base.hi" kind="input"><ssc:Integer/></ssd:Connector>
          <ssd:Connector name="OSMPIn.size" kind="input"><ssc:Integer/></ssd:Connector>
        </ssd:Connectors>
        <ssd:ParameterBindings>
          <ssd:ParameterBinding>
            <ssd:ParameterValues>
              <ssv:ParameterSet version="1.0" name="parameters">
                <ssv:Parameters>
                  <ssv:Parameter name="output_folder"><ssv:String value="output"/></ssv:Parameter>
                </ssv:Parameters>
              </ssv:ParameterSet>
            </ssd:ParameterValues>
          </ssd:ParameterBinding>
        </ssd:ParameterBindings>
        <ssd:Annotations>
          <ssc:Annotation type="de.persival.vecosim"><vc:Component><vc:Paths><vc:Path parameter="output_folder"/></vc:Paths></vc:Component></ssc:Annotation>
        </ssd:Annotations>
      </ssd:Component>
    </ssd:Elements>
    <ssd:Connections>
      <ssd:Connection startElement="scenario" startConnector="OSMPSensorViewOut.base.lo" endElement="writer" endConnector="OSMPIn.base.lo"/>
      <ssd:Connection startElement="scenario" startConnector="OSMPSensorViewOut.base.hi" endElement="writer" endConnector="OSMPIn.base.hi"/>
      <ssd:Connection startElement="scenario" startConnector="OSMPSensorViewOut.size" endElement="writer" endConnector="OSMPIn.size"/>
    </ssd:Connections>
  </ssd:System>
</ssd:SystemStructureDescription>
)";

void WriteText(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string ReadText(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

const ssp::SsdComponent& Component(const ssp::SsdDocument& document, const std::string& name) {
    const auto found = std::find_if(document.components.begin(), document.components.end(), [&name](const ssp::SsdComponent& component) { return component.name == name; });
    if (found == document.components.end()) {
        throw std::runtime_error("no component " + name);
    }
    return *found;
}

const std::string& Parameter(const ssp::SsdComponent& component, const std::string& name) {
    const auto found = std::find_if(component.parameters.begin(), component.parameters.end(), [&name](const ssp::SsdParameter& parameter) { return parameter.name == name; });
    if (found == component.parameters.end()) {
        throw std::runtime_error("no parameter " + name);
    }
    return found->value;
}

std::string Generic(const std::filesystem::path& path) { return ssp::NormalizePath(path.generic_u8string()); }

class ExampleCopyTest : public ::testing::Test {
   protected:
    void SetUp() override {
        WriteText(Example(), kExampleSsd);
        WriteText(Installed() / "fmus" / "bundled.fmu", "bundled");
        WriteText(Installed() / "examples" / "xosc" / "scenario.xosc", "<OpenSCENARIO/>");
        WriteText(Example().parent_path() / "fmus" / "local.fmu", "local");
    }

    [[nodiscard]] std::filesystem::path Installed() const { return temp_.Path() / "share" / "vecosim"; }

    [[nodiscard]] std::filesystem::path Example() const { return Installed() / "examples" / "systems" / "demo" / "demo.ssd"; }

    [[nodiscard]] std::filesystem::path Copy() const { return ExampleCopyDirectory(temp_.Path() / "tmp", "demo"); }

    [[nodiscard]] ssp::SsdDocument ReadCopy(const std::filesystem::path& ssd) { return ssp::ReadSsdDocument(ssd, reporter_.reporter); }

    test::TempDirectory temp_;
    test::CollectingReporter reporter_;
};

TEST(ExampleCopyDirectoryTest, IsANamedFolderBelowTheTemporaryFolder) {
    EXPECT_EQ(ExampleCopyDirectory("/tmp", "two_vehicles"), std::filesystem::path("/tmp/vecosim-examples/two_vehicles"));
}

TEST(MovePathsInsideTest, MovesOnlyPathsInsideTheFolder) {
    ssp::SsdDocument document;
    ssp::SsdComponent fmu;
    fmu.name = "fmu";
    fmu.source = "/examples/systems/demo/fmus/a.fmu";
    fmu.parameters.push_back(ssp::SsdParameter {"inside", ssp::ParameterType::kString, "/examples/systems/demo/output", true, {}, {}});
    fmu.parameters.push_back(ssp::SsdParameter {"folder", ssp::ParameterType::kString, "/examples/systems/demo", true, {}, {}});
    fmu.parameters.push_back(ssp::SsdParameter {"sibling", ssp::ParameterType::kString, "/examples/systems/demo2/x", true, {}, {}});
    fmu.parameters.push_back(ssp::SsdParameter {"outside", ssp::ParameterType::kString, "/examples/xosc/s.xosc", true, {}, {}});
    fmu.parameters.push_back(ssp::SsdParameter {"text", ssp::ParameterType::kString, "/examples/systems/demo/x", false, {}, {}});
    ssp::SsdComponent bundled;
    bundled.name = "bundled";
    bundled.source = "/fmus/esmini.fmu";
    document.components = {fmu, bundled};

    const ssp::SsdDocument moved = MovePathsInside(document, "/examples/systems/demo", "/tmp/copy");

    const ssp::SsdComponent& component = moved.components.at(0);
    EXPECT_EQ(component.source, "/tmp/copy/fmus/a.fmu");
    EXPECT_EQ(component.parameters.at(0).value, "/tmp/copy/output");
    EXPECT_EQ(component.parameters.at(1).value, "/tmp/copy");
    EXPECT_EQ(component.parameters.at(2).value, "/examples/systems/demo2/x") << "a sibling folder with the same prefix";
    EXPECT_EQ(component.parameters.at(3).value, "/examples/xosc/s.xosc");
    EXPECT_EQ(component.parameters.at(4).value, "/examples/systems/demo/x") << "not a path parameter";
    EXPECT_EQ(moved.components.at(1).source, "/fmus/esmini.fmu");
}

TEST_F(ExampleCopyTest, TheCopyReferencesTheInstalledFilesAndWritesIntoItsOwnFolder) {
    const std::filesystem::path copy = CopyExampleSystem(Example(), Copy(), reporter_.reporter);

    EXPECT_EQ(copy, Copy() / "demo.ssd");
    const ssp::SsdDocument document = ReadCopy(copy);
    EXPECT_EQ(Component(document, "scenario").source, Generic(Installed() / "fmus" / "bundled.fmu"));
    EXPECT_EQ(Parameter(Component(document, "scenario"), "xosc_path"), Generic(Installed() / "examples" / "xosc" / "scenario.xosc"));
    EXPECT_EQ(Parameter(Component(document, "scenario"), "label"), "output") << "not a path";
    EXPECT_EQ(Parameter(Component(document, "writer"), "output_folder"), Generic(Copy() / "output"));
    // The FMU next to the example is copied along.
    EXPECT_EQ(Component(document, "local").source, Generic(Copy() / "fmus" / "local.fmu"));
    EXPECT_EQ(ReadText(Copy() / "fmus" / "local.fmu"), "local");
    // Paths inside the copy are written relative to it, the installed files by absolute path, and the copy keeps that
    // style when it is read and saved again.
    const std::string text = ReadText(copy);
    EXPECT_NE(text.find("source=\"fmus/local.fmu\""), std::string::npos) << text;
    EXPECT_NE(text.find("<ssv:String value=\"output\"/>"), std::string::npos) << text;
    EXPECT_NE(text.find("source=\"" + Generic(Installed() / "fmus" / "bundled.fmu") + "\""), std::string::npos) << text;
    EXPECT_NE(text.find("value=\"" + Generic(Installed() / "examples" / "xosc" / "scenario.xosc") + "\""), std::string::npos) << text;
    EXPECT_TRUE(document.absolute_outside_paths);
    EXPECT_EQ(reporter_.sink->Count(report::Severity::kWarning), 0U);
    EXPECT_EQ(reporter_.sink->Count(report::Severity::kError), 0U);
    // The example itself is unchanged.
    EXPECT_EQ(ReadText(Example()), kExampleSsd);
}

TEST_F(ExampleCopyTest, SavingTheCopyKeepsAbsolutePathsAndSaveAsElsewhereWritesThemRelative) {
    const std::filesystem::path copy = CopyExampleSystem(Example(), Copy(), reporter_.reporter);
    const std::string bundled = Generic(Installed() / "fmus" / "bundled.fmu");

    SystemEditor editor = SystemEditor::Open(copy, reporter_.reporter);
    editor.Apply([](const ssp::SsdDocument& document) { return document; }, "Nothing");
    editor.Save(reporter_.reporter);
    EXPECT_NE(ReadText(copy).find("source=\"" + bundled + "\""), std::string::npos) << ReadText(copy);

    // Save As into a project next to the installation: every path relative again, also the copy's own files.
    const std::filesystem::path project = temp_.Path() / "share" / "project" / "demo.ssd";
    std::filesystem::create_directories(project.parent_path());
    editor.SaveAs(project, reporter_.reporter);
    const std::string text = ReadText(project);
    EXPECT_NE(text.find("source=\"../vecosim/fmus/bundled.fmu\""), std::string::npos) << text;
    EXPECT_EQ(text.find(Generic(temp_.Path())), std::string::npos) << text;
    editor.Save(reporter_.reporter);
    EXPECT_EQ(ReadText(project), text);
}

TEST_F(ExampleCopyTest, CopyingAgainOverwritesTheCopyAndKeepsOtherFiles) {
    const std::filesystem::path copy = CopyExampleSystem(Example(), Copy(), reporter_.reporter);
    WriteText(copy, "changed");
    WriteText(Copy() / "output" / "trace.osi", "trace");

    CopyExampleSystem(Example(), Copy(), reporter_.reporter);

    EXPECT_EQ(ReadCopy(copy).name, "demo");
    EXPECT_EQ(ReadText(Copy() / "output" / "trace.osi"), "trace");
}

TEST_F(ExampleCopyTest, AMissingExampleIsAConfigurationError) {
    EXPECT_THROW(CopyExampleSystem(temp_.Path() / "missing.ssd", Copy(), reporter_.reporter), cosim::ConfigurationError);
}

TEST_F(ExampleCopyTest, CreatesTheCopyFoldersForThisUserOnly) {
#ifdef _WIN32
    GTEST_SKIP() << "Windows has no POSIX permission bits (std::filesystem reports 0777); %TEMP% is per user.";
#else
    PrepareExampleCopyDirectory(Copy());

    for (const std::filesystem::path& folder : {Copy(), Copy().parent_path()}) {
        const auto permissions = std::filesystem::status(folder).permissions();
        EXPECT_EQ(permissions & (std::filesystem::perms::group_all | std::filesystem::perms::others_all), std::filesystem::perms::none) << folder.u8string();
    }
#endif
}

TEST_F(ExampleCopyTest, RefusesASymbolicLinkAsCopyFolder) {
    // The temporary folder is shared on Linux: another user could plant a link to a folder of theirs.
    std::filesystem::create_directories(temp_.Path() / "elsewhere");
    std::filesystem::create_directories(Copy().parent_path());
    std::error_code error;
    std::filesystem::create_directory_symlink(temp_.Path() / "elsewhere", Copy(), error);
    if (error) {
        GTEST_SKIP() << "Symbolic links cannot be created here: " << error.message();
    }

    EXPECT_THROW(CopyExampleSystem(Example(), Copy(), reporter_.reporter), cosim::ConfigurationError);
    EXPECT_FALSE(std::filesystem::exists(temp_.Path() / "elsewhere" / "demo.ssd"));
}

#ifndef _WIN32
TEST_F(ExampleCopyTest, RefusesACopyFolderThatOthersCanWriteTo) {
    std::filesystem::create_directories(Copy());
    std::filesystem::permissions(Copy().parent_path(), std::filesystem::perms::owner_all | std::filesystem::perms::others_all, std::filesystem::perm_options::replace);

    EXPECT_THROW(PrepareExampleCopyDirectory(Copy()), cosim::ConfigurationError);
}
#endif

TEST_F(ExampleCopyTest, ReadsTheSystemsDescription) {
    EXPECT_EQ(ReadSystemDescription(Example()), std::optional<std::string>("A demo."));
    EXPECT_EQ(ReadSystemDescription(temp_.Path() / "missing.ssd"), std::nullopt);
    EXPECT_EQ(SystemDescription(ssp::SsdDocument {}), std::nullopt);
}

}  // namespace
}  // namespace vecosim::editor
