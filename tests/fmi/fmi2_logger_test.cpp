// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmi2_logger.h"

#include <cstdarg>
#include <string>

#include <gtest/gtest.h>

#include "fmi/model_description.h"
#include "support/collecting_reporter.h"

namespace vecosim::fmi {
namespace {

using vecosim::test::CollectingReporter;

// Calls FormatLogMessage with C variadic arguments, as the FMI logger callback does.
std::string Format(const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    std::string text = FormatLogMessage(format, arguments);
    va_end(arguments);
    return text;
}

// A status outside the standard, as a faulty FMU may pass it.
fmi2Status UnknownStatus() {
    constexpr int kUnknown = 42;
    return static_cast<fmi2Status>(kUnknown);  // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange): deliberately out of range.
}

ModelDescription DescriptionWithVariables() {
    ModelDescription description;
    description.variables = {
        Variable {"speed", 3, VariableType::kReal},     Variable {"count", 3, VariableType::kInteger}, Variable {"mode", 7, VariableType::kEnumeration},
        Variable {"active", 3, VariableType::kBoolean}, Variable {"label", 3, VariableType::kString},
    };
    return description;
}

TEST(FormatLogMessageTest, FormatsPrintfArguments) {
    EXPECT_EQ(Format("step %d at t = %g s: %s", 3, 0.25, "ok"), "step 3 at t = 0.25 s: ok");
    EXPECT_EQ(Format("no arguments"), "no arguments");
    EXPECT_EQ(Format(""), "");
}

TEST(FormatLogMessageTest, NullFormatGivesEmptyText) { EXPECT_EQ(Format(nullptr), ""); }

TEST(FormatLogMessageTest, FormatsMessagesLongerThanTheStackBuffer) {
    const std::string long_text(5000, 'x');
    EXPECT_EQ(Format("<%s|%d>", long_text.c_str(), 42), "<" + long_text + "|42>");
}

TEST(FormatLogMessageTest, CutsOverlongMessages) {
    const std::string huge(kMaxLogMessageLength + 100, 'y');
    const std::string text = Format("%s", huge.c_str());
    EXPECT_EQ(text, std::string(kMaxLogMessageLength, 'y') + " [...]");
}

TEST(ResolveVariableReferencesTest, ReplacesReferencesByNamesOfTheMatchingType) {
    const ModelDescription description = DescriptionWithVariables();
    EXPECT_EQ(ResolveVariableReferences("#r3# = 2, #i3# = 1, #i7# = 2, #b3#, #s3#", description), "speed = 2, count = 1, mode = 2, active, label");
}

TEST(ResolveVariableReferencesTest, KeepsUnknownReferencesAndOtherHashes) {
    const ModelDescription description = DescriptionWithVariables();
    EXPECT_EQ(ResolveVariableReferences("#r99# #x3# #r# #r3 # ## #", description), "#r99# #x3# #r# #r3 # # #");
    EXPECT_EQ(ResolveVariableReferences("ends with #r3", description), "ends with #r3");
    EXPECT_EQ(ResolveVariableReferences("issue ##12 of #r3#", description), "issue #12 of speed");
    EXPECT_EQ(ResolveVariableReferences("", description), "");
}

TEST(LogSeverityTest, MapsFmiStatusAsErr05Requires) {
    EXPECT_EQ(LogSeverity(fmi2OK), report::Severity::kInfo);
    EXPECT_EQ(LogSeverity(fmi2Pending), report::Severity::kInfo);
    EXPECT_EQ(LogSeverity(fmi2Warning), report::Severity::kWarning);
    EXPECT_EQ(LogSeverity(fmi2Discard), report::Severity::kError);
    EXPECT_EQ(LogSeverity(fmi2Error), report::Severity::kError);
    EXPECT_EQ(LogSeverity(fmi2Fatal), report::Severity::kError);
    EXPECT_EQ(LogSeverity(UnknownStatus()), report::Severity::kError);
}

TEST(StatusNameTest, NamesEveryStatus) {
    EXPECT_EQ(StatusName(fmi2OK), "fmi2OK");
    EXPECT_EQ(StatusName(fmi2Warning), "fmi2Warning");
    EXPECT_EQ(StatusName(fmi2Discard), "fmi2Discard");
    EXPECT_EQ(StatusName(fmi2Error), "fmi2Error");
    EXPECT_EQ(StatusName(fmi2Fatal), "fmi2Fatal");
    EXPECT_EQ(StatusName(fmi2Pending), "fmi2Pending");
    EXPECT_EQ(StatusName(UnknownStatus()), "unknown status");
}

TEST(Fmi2CallbackContextTest, ProvidesTheCallbacksWithItselfAsEnvironment) {
    CollectingReporter collecting;
    const ModelDescription description;
    const Fmi2CallbackContext context("node", description, collecting.reporter);
    const fmi2CallbackFunctions* callbacks = context.Callbacks();
    ASSERT_NE(callbacks->logger, nullptr);
    ASSERT_NE(callbacks->allocateMemory, nullptr);
    ASSERT_NE(callbacks->freeMemory, nullptr);
    EXPECT_EQ(callbacks->stepFinished, nullptr);
    EXPECT_EQ(callbacks->componentEnvironment, &context);

    void* memory = callbacks->allocateMemory(4, sizeof(int));
    ASSERT_NE(memory, nullptr);
    EXPECT_EQ(static_cast<const int*>(memory)[3], 0);  // calloc semantics
    callbacks->freeMemory(memory);
}

TEST(Fmi2CallbackContextTest, LoggerForwardsFormattedMessagesWithNodeAndCategory) {
    CollectingReporter collecting;
    const ModelDescription description = DescriptionWithVariables();
    const Fmi2CallbackContext context("sensor", description, collecting.reporter);
    const fmi2CallbackFunctions* callbacks = context.Callbacks();

    callbacks->logger(callbacks->componentEnvironment, "sensor", fmi2OK, "logAll", "#r3# is %g m/s", 12.5);
    callbacks->logger(callbacks->componentEnvironment, "sensor", fmi2Warning, "logStatusWarning", "careful");
    callbacks->logger(callbacks->componentEnvironment, "sensor", fmi2Fatal, nullptr, "broken %d", 7);

    const auto reports = collecting.sink->Reports();
    ASSERT_EQ(reports.size(), 3U);
    EXPECT_EQ(reports[0].severity, report::Severity::kInfo);
    EXPECT_EQ(reports[0].source, "sensor");
    EXPECT_EQ(reports[0].message, "[logAll] speed is 12.5 m/s");
    EXPECT_TRUE(reports[0].hint.empty());
    EXPECT_EQ(reports[1].severity, report::Severity::kWarning);
    EXPECT_EQ(reports[1].message, "[logStatusWarning] careful");
    EXPECT_EQ(reports[2].severity, report::Severity::kError);
    EXPECT_EQ(reports[2].message, "[] broken 7");
    EXPECT_FALSE(reports[2].hint.empty());
}

TEST(Fmi2CallbackContextTest, LoggerIgnoresNullEnvironmentAndDetachedContexts) {
    CollectingReporter collecting;
    const ModelDescription description;
    Fmi2CallbackContext context("node", description, collecting.reporter);
    const fmi2CallbackFunctions* callbacks = context.Callbacks();

    callbacks->logger(nullptr, "node", fmi2Error, "logAll", "lost");
    context.Detach();
    callbacks->logger(callbacks->componentEnvironment, "node", fmi2Error, "logAll", "dropped");

    EXPECT_TRUE(collecting.sink->Reports().empty());
}

TEST(Fmi2CallbackContextTest, RepeatedMessagesAreCountedByTheReporter) {
    CollectingReporter collecting;
    const ModelDescription description;
    const Fmi2CallbackContext context("node", description, collecting.reporter);
    for (int i = 0; i < 5; ++i) {
        context.Callbacks()->logger(context.Callbacks()->componentEnvironment, "node", fmi2Warning, "logAll", "same");
    }
    EXPECT_EQ(collecting.sink->Reports().size(), 1U);
}

TEST(Fmi2CallbackContextTest, EsminisBuildConfigurationWarningsAreReportedAsInfosAndCounted) {
    CollectingReporter collecting;
    ModelDescription esmini;
    esmini.model_name = "esmini";
    esmini.variables = {Variable {"xosc_path", 0, VariableType::kString}, Variable {"esmini_args", 1, VariableType::kString}};
    const Fmi2CallbackContext context("scenario", esmini, collecting.reporter);
    const fmi2CallbackFunctions* callbacks = context.Callbacks();

    for (int i = 0; i < 3; ++i) {
        callbacks->logger(callbacks->componentEnvironment, "scenario", fmi2Warning, "esmini", "3D model %s not located, using specified file path", "car.osgb");
    }
    callbacks->logger(callbacks->componentEnvironment, "scenario", fmi2Warning, "esmini", "Info: \"overwrite\" priority deprecated");

    const auto reports = collecting.sink->Reports();
    ASSERT_EQ(reports.size(), 2U);  // the repeated Info once
    EXPECT_EQ(reports[0].severity, report::Severity::kInfo);
    EXPECT_EQ(reports[0].message, "[esmini] 3D model car.osgb not located, using specified file path");
    EXPECT_EQ(reports[1].severity, report::Severity::kWarning);
}

TEST(Fmi2CallbackContextTest, TheSameWarningOfAnotherFmuStaysAWarning) {
    CollectingReporter collecting;
    const ModelDescription description = DescriptionWithVariables();
    const Fmi2CallbackContext context("sensor", description, collecting.reporter);

    context.Callbacks()->logger(context.Callbacks()->componentEnvironment, "sensor", fmi2Warning, "esmini",
                                "CartesianToGeoPosition is unavailable because esmini was built without USE_PROJ");

    const auto reports = collecting.sink->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kWarning);
}

}  // namespace
}  // namespace vecosim::fmi
