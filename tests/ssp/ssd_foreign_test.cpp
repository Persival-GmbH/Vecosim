// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Content of other tools (easySSP, OpenMCx) is kept through reading and writing, with the
// synthetic fixtures in tests/data/ssp/foreign.

#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "foreign_content_check.h"
#include "ssd_test_support.h"
#include "ssp/ssd_document.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_writer.h"

namespace vecosim::ssp {
namespace {

using testing::HasSubstr;
using testing::Not;

constexpr const char* kDirectory = "/systems/easy";

std::string Fixture() { return test::ReadText(test::SsdDataDirectory() / "foreign" / "easyssp_openmcx.ssd"); }

SsdDocument Read(const std::string& xml) {
    SsdReadResult result = ParseSsd(xml, kDirectory, "easy.ssd");
    EXPECT_EQ(test::CountReports(result.reports, report::Severity::kError), 0U);
    if (!result.document) {
        ADD_FAILURE() << "not read: " << (result.reports.empty() ? "" : result.reports.front().message);
        return {};
    }
    return std::move(*result.document);
}

std::string Write(const SsdDocument& document) { return FormatSsd(document, kDirectory, "easy.ssd"); }

const SsdComponent& Component(const SsdDocument& document, const std::string& name) {
    for (const SsdComponent& component : document.components) {
        if (component.name == name) {
            return component;
        }
    }
    throw std::out_of_range(name);
}

TEST(SsdForeignTest, ReadsTheContentOfOtherTools) {
    const SsdDocument document = Read(Fixture());
    EXPECT_TRUE(document.had_comments);
    ASSERT_EQ(document.root_foreign.attributes.size(), 1U);  // generationDateAndTime and xsi:schemaLocation are dropped
    EXPECT_EQ(document.root_foreign.attributes[0].name, "generationTool");
    EXPECT_EQ(document.root_foreign.attributes[0].value, "Synthetic Tool 1.2");
    ASSERT_EQ(document.root_foreign.annotations.size(), 1U);
    EXPECT_THAT(document.root_foreign.annotations[0].xml, HasSubstr(R"(xmlns:easySSP="http://xsd.easy-ssp.com/SSPModel")"));
    EXPECT_THAT(document.system_foreign.attributes, testing::ElementsAre(ForeignAttribute {"description", "A source, a sensor and a writer"}));
    // The system's empty parameter bindings are dropped; the signal dictionary, the geometry and the notes are kept.
    ASSERT_EQ(document.system_foreign.elements.size(), 3U);
    EXPECT_EQ(document.system_foreign.elements[0].name, "SignalDictionaries");
    EXPECT_EQ(document.system_foreign.elements[1].name, "SystemGeometry");
    EXPECT_EQ(document.system_foreign.elements[2].name, "GraphicalElements");
    ASSERT_EQ(document.system_foreign.annotations.size(), 1U);

    const SsdComponent& source = Component(document, "source");
    EXPECT_THAT(source.foreign.attributes, testing::ElementsAre(ForeignAttribute {"description", "Scenario player"}));
    ASSERT_EQ(source.foreign.annotations.size(), 2U);
    EXPECT_EQ(source.foreign.annotations[0].xml,
              R"(<ssc:Annotation type="com.avl.model.connect.ssp.component" xmlns:mc="com.avl.model.connect.ssp.component"><mc:Component deltaTime="0.05"/></ssc:Annotation>)");
    EXPECT_THAT(source.foreign.annotations[1].xml, HasSubstr(R"(Kept text &amp; more)"));
    EXPECT_THAT(source.foreign.annotations[1].xml, HasSubstr(R"(xmlns:acme="urn:example:acme")"));
    ASSERT_EQ(source.other_connectors.size(), 1U);
    EXPECT_THAT(source.other_connectors[0].xml, HasSubstr(R"(name="valid")"));
    ASSERT_TRUE(source.geometry);
    EXPECT_THAT(source.geometry->attributes, testing::ElementsAre(ForeignAttribute {"iconFixedAspectRatio", "true"}));
    EXPECT_EQ(source.ports[0].connectors[1].elements.at(0).xml, R"(<ssd:ConnectorGeometry x="1.0" y="0.5"/>)");
    ASSERT_EQ(source.parameter_binding.elements.size(), 1U);
    EXPECT_EQ(source.parameter_binding.elements[0].name, "ParameterMapping");
    EXPECT_THAT(source.parameter_binding.elements[0].xml, HasSubstr(R"(xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping")"));
    EXPECT_THAT(source.parameter_set.attributes,
                testing::ElementsAre(ForeignAttribute {"name", "Internal Parameter-Set"}, ForeignAttribute {"generationTool", "Synthetic Tool 1.2"}));
    EXPECT_THAT(source.parameters.at(0).foreign.attributes, testing::ElementsAre(ForeignAttribute {"description", "Scenario file name"}));
    // OpenMCx's component step size is read and the annotation kept.
    EXPECT_EQ(source.step_size, "0.05");

    ASSERT_EQ(document.connections.size(), 2U);
    EXPECT_THAT(document.connections[1].parts[0].attributes, testing::ElementsAre(ForeignAttribute {"suppressUnitConversion", "false"}));
    EXPECT_EQ(document.connections[1].parts[0].elements.at(0).name, "ConnectionGeometry");
    EXPECT_EQ(document.connections[1].parts[0].annotations.size(), 1U);
    EXPECT_THAT(Component(document, "sensor").parameters.at(0).value_attributes, testing::ElementsAre(ForeignAttribute {"unit", "m"}));
    ASSERT_EQ(document.ignored_connections.size(), 3U);
    EXPECT_EQ(document.ignored_connections[0].start_connector, "OSMPSensorViewInConfigRequest.base.lo");
    ASSERT_EQ(document.experiment.foreign.annotations.size(), 1U);
    EXPECT_EQ(document.experiment.end_type, cosim::EndType::kEndTime);
}

TEST(SsdForeignTest, WritesEveryElementAndAttributeBack) {
    const std::string original = Fixture();
    const std::string written = Write(Read(original));
    EXPECT_THAT(test::MissingContent(original, written), testing::IsEmpty());
    EXPECT_THAT(written, Not(HasSubstr("<!--")));
    EXPECT_THAT(written, Not(HasSubstr("generationDateAndTime")));
    EXPECT_THAT(written, HasSubstr(R"(<ssd:SystemStructureDescription version="1.0" name="Root-System" generationTool="Synthetic Tool 1.2")"));
    // Where the SSP 1.0 schema puts them: the system's annotations last, a connection's annotations wrapped.
    EXPECT_LT(written.find("<ssd:SystemGeometry"), written.find("<ssd:GraphicalElements>"));
    EXPECT_LT(written.find("<ssd:GraphicalElements>"), written.find("com.example.acme.system"));
    EXPECT_THAT(written, HasSubstr(R"(<ssd:Annotations><ssc:Annotation type="com.example.acme.connection" xmlns:acme="urn:example:acme">)"));
    EXPECT_THAT(written, HasSubstr(R"(<ssv:Real value="1.2" unit="m"/>)"));
}

TEST(SsdForeignTest, ReadingTheWrittenFileGivesAnEqualDocumentAndWritingIsIdempotent) {
    const SsdDocument first = Read(Fixture());
    const std::string written = Write(first);
    const SsdDocument second = Read(written);
    EXPECT_TRUE(second == first);
    EXPECT_FALSE(second.had_comments);
    EXPECT_EQ(Write(second), written);
}

TEST(SsdForeignTest, ChangingTheEndTypeUpdatesBothAnnotations) {
    SsdDocument document = Read(Fixture());
    document.experiment.end_type = cosim::EndType::kFirstComponent;
    EXPECT_TRUE(SetOpenMcxEndType(document.experiment, cosim::EndType::kFirstComponent));
    const std::string written = Write(document);
    EXPECT_THAT(written, HasSubstr(R"(<vc:Experiment endType="first-component"/>)"));
    EXPECT_THAT(written, HasSubstr(R"(<mc:Task stepType="sequential" deltaTime="0.1" endType="first_component"/>)"));
    EXPECT_EQ(Read(written).experiment.end_type, cosim::EndType::kFirstComponent);
    // Unchanged when it is already the value.
    EXPECT_FALSE(SetOpenMcxEndType(document.experiment, cosim::EndType::kFirstComponent));
}

TEST(SsdForeignTest, ChangingTheStepSizeUpdatesTheOpenMcxComponentAnnotation) {
    SsdDocument document = Read(Fixture());
    SsdComponent& source = document.components.at(0);
    EXPECT_TRUE(SetOpenMcxStepSize(source, std::string("0.02")));
    EXPECT_THAT(source.foreign.annotations[0].xml, HasSubstr(R"(<mc:Component deltaTime="0.02"/>)"));
    EXPECT_TRUE(SetOpenMcxStepSize(source, std::nullopt));
    EXPECT_THAT(source.foreign.annotations[0].xml, HasSubstr(R"(<mc:Component/>)"));
    // Nothing is added where OpenMCx has no annotation.
    EXPECT_FALSE(SetOpenMcxStepSize(document.components.at(1), std::string("0.02")));
    EXPECT_TRUE(document.components.at(1).foreign.annotations.empty());
}

TEST(SsdForeignTest, KeepsElementsOfADefaultNamespaceFileWithTheirDeclarations) {
    const std::string xml = R"(<?xml version="1.0"?>
<SystemStructureDescription xmlns="http://ssp-standard.org/SSP1/SystemStructureDescription" xmlns:c="http://ssp-standard.org/SSP1/SystemStructureCommon" version="1.0" name="s">
  <System name="s">
    <Connectors><Connector name="x" kind="input"><c:Real/></Connector></Connectors>
    <ElementGeometry x1="0" y1="0" x2="1" y2="1"/>
    <Elements>
      <Component name="a" source="a.fmu"><Connectors>
        <Connector name="Out.base.lo" kind="output"><c:Integer/><ConnectorGeometry x="1" y="0"/></Connector>
        <Connector name="Out.base.hi" kind="output"><c:Integer/></Connector>
        <Connector name="Out.size" kind="output"><c:Integer/></Connector>
      </Connectors></Component>
    </Elements>
    <GraphicalElements><Note x1="0" y1="0" x2="1" y2="1" text="hello"/></GraphicalElements>
  </System>
</SystemStructureDescription>)";
    const SsdDocument document = Read(xml);
    EXPECT_EQ(document.components.at(0).ports.at(0).connectors[0].elements.at(0).xml,
              R"(<ConnectorGeometry x="1" y="0" xmlns="http://ssp-standard.org/SSP1/SystemStructureDescription"/>)");
    const std::string written = Write(document);
    EXPECT_THAT(test::MissingContent(xml, written), testing::IsEmpty());
    // The system's connectors and element geometry come before the elements, the graphical elements after them.
    EXPECT_LT(written.find("<Connectors"), written.find("<ssd:Elements>"));
    EXPECT_LT(written.find("<ElementGeometry"), written.find("<ssd:Elements>"));
    EXPECT_GT(written.find("<GraphicalElements"), written.find("</ssd:Elements>"));
    const SsdDocument again = Read(written);
    EXPECT_TRUE(again == document);
    EXPECT_EQ(Write(again), written);
}

TEST(SsdForeignTest, AFileWithoutForeignContentHasNone) {
    const SsdDocument document = Read(test::ReadText(test::SsdDataDirectory() / "systems" / "all_features.ssd"));
    EXPECT_TRUE(document.root_foreign.Empty());
    EXPECT_TRUE(document.system_foreign.Empty());
    EXPECT_TRUE(document.experiment.foreign.Empty());
    for (const SsdComponent& component : document.components) {
        EXPECT_TRUE(component.foreign.Empty()) << component.name;
        EXPECT_TRUE(component.other_connectors.empty()) << component.name;
    }
}

}  // namespace
}  // namespace vecosim::ssp
