// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// FMI 2.0 compliance tests with the Modelica Reference FMUs and robustness tests with Vecosim's test FMU:
// real binaries are unpacked, loaded, instantiated, stepped, terminated and freed.

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "fmi/fmu.h"
#include "fmi/fmu_archive.h"
#include "fmi/load_error.h"
#include "fmi/model_description.h"
#include "fmi_test_support.h"
#include "support/temp_directory.h"

namespace vecosim::fmi {
namespace {

using test::ReferenceFmu;
using test::TestFmu;

class FmuRuntimeTest : public ::testing::Test {
   protected:
    // Unpacks an FMU into a folder named after the instance and loads it; modify may change the model description first.
    std::unique_ptr<Fmu> Load(const std::filesystem::path& fmu, const std::string& name, const std::function<void(ModelDescription&)>& modify = {}) {
        FmuArchive archive = FmuArchive::Extract(fmu, temp_.Path() / std::filesystem::u8path(name));
        ModelDescription description = ReadModelDescription(archive.ModelDescriptionPath(), archive.Source());
        if (modify) {
            modify(description);
        }
        return LoadFmu(std::move(archive), std::move(description), name, collecting_.reporter);
    }

    // Instantiates, sets up and initializes an FMU; parameters are set by the callback before initialization.
    static void Start(Fmu& fmu, double stop_time, const std::function<void(Fmu&)>& set_parameters = {}) {
        fmu.Instantiate(false);
        if (set_parameters) {
            set_parameters(fmu);
        }
        fmu.SetupExperiment(0.0, stop_time);
        fmu.EnterInitializationMode();
        fmu.ExitInitializationMode();
    }

    static ValueReference Reference(const Fmu& fmu, const std::string& name) {
        const Variable* variable = FindVariable(fmu.Description(), name);
        if (variable == nullptr) {
            throw std::runtime_error("no variable " + name);
        }
        return variable->value_reference;
    }

    static double Real(Fmu& fmu, const std::string& name) { return fmu.GetReal({Reference(fmu, name)}).at(0); }

    // Expects loading to fail with an Error report whose message contains the text.
    void ExpectLoadError(const std::filesystem::path& fmu, const std::string& message_part, const std::function<void(ModelDescription&)>& modify = {}) {
        try {
            static_cast<void>(Load(fmu, "rejected", modify));
            FAIL() << "expected a LoadError containing \"" << message_part << "\"";
        } catch (const LoadError& error) {
            EXPECT_EQ(error.Report().severity, report::Severity::kError);
            EXPECT_NE(error.Report().message.find(message_part), std::string::npos) << error.Report().message;
            EXPECT_FALSE(error.Report().hint.empty());
        }
    }

    // Reports whose message contains the text.
    std::vector<report::Report> ReportsWith(const std::string& text) const {
        std::vector<report::Report> found;
        for (const report::Report& report : collecting_.sink->Reports()) {
            if (report.message.find(text) != std::string::npos) {
                found.push_back(report);
            }
        }
        return found;
    }

    test::CollectingReporter collecting_;
    vecosim::test::TempDirectory temp_;
};

// --- Reference FMUs ---

TEST_F(FmuRuntimeTest, DahlquistDecaysAsTheExplicitEulerMethodPredicts) {
    const auto fmu = Load(ReferenceFmu("Dahlquist"), "dahlquist");
    Start(*fmu, 10.0);
    constexpr int kSteps = 100;
    constexpr double kStepSize = 0.1;
    for (int i = 0; i < kSteps; ++i) {
        ASSERT_EQ(fmu->DoStep(i * kStepSize, kStepSize), StepResult::kOk) << "step " << i;
    }
    // x' = -k x with x(0) = 1, k = 1 and a fixed solver step of 0.1: x(10) = 0.9^100 (reference result 2.656e-5).
    EXPECT_NEAR(Real(*fmu, "x"), std::pow(0.9, kSteps), 1e-12);
    fmu->Terminate();
    fmu->Shutdown();
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 0U);
}

TEST_F(FmuRuntimeTest, BouncingBallStaysAboveTheGroundAndBounces) {
    const auto fmu = Load(ReferenceFmu("BouncingBall"), "ball");
    Start(*fmu, 3.0);
    const ValueReference height = Reference(*fmu, "h");
    const ValueReference velocity = Reference(*fmu, "v");
    constexpr int kSteps = 300;
    constexpr double kStepSize = 0.01;
    bool bounced = false;
    for (int i = 0; i < kSteps; ++i) {
        ASSERT_EQ(fmu->DoStep(i * kStepSize, kStepSize), StepResult::kOk) << "step " << i;
        const std::vector<double> values = fmu->GetReal({height, velocity});
        ASSERT_GE(values[0], 0.0) << "at step " << i;
        bounced = bounced || values[1] > 0.0;
    }
    EXPECT_TRUE(bounced);
}

TEST_F(FmuRuntimeTest, StairCountsAndFinishesThroughDiscardAndTerminated) {
    const auto fmu = Load(ReferenceFmu("Stair"), "stair");
    Start(*fmu, 10.0);
    constexpr double kStepSize = 0.2;
    constexpr int kMaxSteps = 50;
    std::optional<int> finished_at;
    for (int i = 0; i < kMaxSteps && !finished_at; ++i) {
        const StepResult result = fmu->DoStep(i * kStepSize, kStepSize);
        ASSERT_TRUE(result == StepResult::kOk || result == StepResult::kFinished) << "step " << i;
        if (result == StepResult::kFinished) {
            finished_at = i;
        }
    }
    // The counter rises by one per second and the FMU terminates itself at 10, before the stop time.
    ASSERT_TRUE(finished_at.has_value());
    EXPECT_LT(*finished_at, kMaxSteps - 1);
    EXPECT_EQ(fmu->GetInteger({Reference(*fmu, "counter")}).at(0), 10);
    fmu->Terminate();
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kWarning) + collecting_.sink->Count(report::Severity::kError), 0U);
}

TEST_F(FmuRuntimeTest, FeedthroughPassesValuesOfAllTypes) {
    const auto fmu = Load(ReferenceFmu("Feedthrough"), "feedthrough");
    Start(*fmu, 2.0, [](Fmu& started) { started.SetReal({Reference(started, "Float64_fixed_parameter")}, {4.25}); });
    fmu->SetReal({Reference(*fmu, "Float64_continuous_input"), Reference(*fmu, "Float64_discrete_input")}, {3.5, -1.25});
    fmu->SetInteger({Reference(*fmu, "Int32_input"), Reference(*fmu, "Enumeration_input")}, {-7, 2});
    fmu->SetBoolean({Reference(*fmu, "Boolean_input")}, {true});
    fmu->SetString({Reference(*fmu, "String_input")}, {"Grüße"});
    ASSERT_EQ(fmu->DoStep(0.0, 0.1), StepResult::kOk);

    EXPECT_EQ(fmu->GetReal({Reference(*fmu, "Float64_continuous_output"), Reference(*fmu, "Float64_discrete_output"), Reference(*fmu, "Float64_fixed_parameter")}),
              (std::vector<double> {3.5, -1.25, 4.25}));
    EXPECT_EQ(fmu->GetInteger({Reference(*fmu, "Int32_output"), Reference(*fmu, "Enumeration_output")}), (std::vector<std::int32_t> {-7, 2}));
    EXPECT_EQ(fmu->GetBoolean({Reference(*fmu, "Boolean_output")}), std::vector<bool> {true});
    EXPECT_EQ(fmu->GetString({Reference(*fmu, "String_output")}), std::vector<std::string> {"Grüße"});
}

TEST_F(FmuRuntimeTest, ResourceReadsItsFileThroughTheResourceLocation) {
    // A space, an umlaut and a character outside Latin-1 in the folder test the percent-encoding of the URI. On Windows,
    // the Reference FMU decodes the URI with PathCreateFromUrlA, which turns every percent-encoded byte into a character
    // of its own instead of reading the bytes as UTF-8 (only the wide function can, with URL_UNESCAPE_AS_UTF8), so it
    // cannot find a non-ASCII folder whatever the code page; there the folder only has spaces.
#ifdef _WIN32
    const auto fmu = Load(ReferenceFmu("Resource"), "resource with spaces");
#else
    const auto fmu = Load(ReferenceFmu("Resource"), "resource with spaces ä €");
#endif
    Start(*fmu, 1.0);
    ASSERT_EQ(fmu->DoStep(0.0, 1.0), StepResult::kOk);
    EXPECT_EQ(fmu->GetInteger({Reference(*fmu, "y")}).at(0), 'a');  // the first character of resources/y.txt
}

TEST_F(FmuRuntimeTest, VanDerPolMatchesTheReferenceResult) {
    const auto fmu = Load(ReferenceFmu("VanDerPol"), "van der pol");
    Start(*fmu, 20.0);
    constexpr int kSteps = 2000;
    constexpr double kStepSize = 0.01;
    for (int i = 0; i < kSteps; ++i) {
        ASSERT_EQ(fmu->DoStep(i * kStepSize, kStepSize), StepResult::kOk) << "step " << i;
    }
    // Last row of VanDerPol/VanDerPol_out.csv of the Reference FMUs.
    EXPECT_NEAR(Real(*fmu, "x0"), 2.0148418861546133, 1e-6);
    EXPECT_NEAR(Real(*fmu, "x1"), 0.24419470751904407, 1e-6);
}

TEST_F(FmuRuntimeTest, TwoInstancesOfOneFmuRunIndependently) {
    const auto slow = Load(ReferenceFmu("Dahlquist"), "slow");
    const auto fast = Load(ReferenceFmu("Dahlquist"), "fast");
    Start(*slow, 1.0);
    Start(*fast, 1.0, [](Fmu& started) { started.SetReal({Reference(started, "k")}, {2.0}); });
    constexpr int kSteps = 10;
    constexpr double kStepSize = 0.1;
    for (int i = 0; i < kSteps; ++i) {
        ASSERT_EQ(slow->DoStep(i * kStepSize, kStepSize), StepResult::kOk);
        ASSERT_EQ(fast->DoStep(i * kStepSize, kStepSize), StepResult::kOk);
    }
    EXPECT_NEAR(Real(*slow, "x"), std::pow(0.9, kSteps), 1e-12);
    EXPECT_NEAR(Real(*fast, "x"), std::pow(0.8, kSteps), 1e-12);
}

TEST_F(FmuRuntimeTest, RemovesTheUnpackedFolderOnDestruction) {
    auto fmu = Load(ReferenceFmu("Dahlquist"), "removed");
    Start(*fmu, 1.0);
    ASSERT_TRUE(std::filesystem::exists(temp_.Path() / "removed"));
    fmu.reset();
    EXPECT_FALSE(std::filesystem::exists(temp_.Path() / "removed"));
}

TEST_F(FmuRuntimeTest, WrongGuidIsRejectedWithTheFmuMessage) {
    const auto fmu = Load(ReferenceFmu("Dahlquist"), "dahlquist", [](ModelDescription& description) { description.guid = "{00000000-0000-0000-0000-000000000000}"; });
    try {
        fmu->Instantiate(false);
        FAIL() << "expected an FmuError";
    } catch (const FmuError& error) {
        EXPECT_EQ(error.Report().source, "dahlquist");
        EXPECT_NE(error.Report().message.find("fmi2Instantiate failed"), std::string::npos);
    }
    // The FMU's own message arrives through the logger.
    const auto messages = ReportsWith("Wrong GUID");
    ASSERT_EQ(messages.size(), 1U);
    EXPECT_EQ(messages[0].severity, report::Severity::kError);
    EXPECT_EQ(messages[0].source, "dahlquist");
    EXPECT_EQ(messages[0].message, "[error] Wrong GUID.");
}

TEST_F(FmuRuntimeTest, ReferenceFmuErrorsArriveThroughTheLogger) {
    const auto fmu = Load(ReferenceFmu("Dahlquist"), "dahlquist");
    Start(*fmu, 1.0);
    // A step beyond the stop time is an error of the FMU (Vecosim never does this in a run).
    EXPECT_EQ(fmu->DoStep(0.0, 2.0), StepResult::kError);
    EXPECT_EQ(ReportsWith("stop time").size(), 1U);
    EXPECT_EQ(ReportsWith("fmi2DoStep at t = 0 s returned fmi2Error.").size(), 1U);
}

TEST_F(FmuRuntimeTest, MissingBinaryIsALoadError) {
    ExpectLoadError(ReferenceFmu("Dahlquist"), "has no binary", [](ModelDescription& description) { description.co_simulation->model_identifier = "Other"; });
}

TEST_F(FmuRuntimeTest, MissingFunctionIsALoadError) { ExpectLoadError(TestFmu("VecosimTestFmuWithoutDoStep"), "lacks required FMI 2.0 functions: fmi2DoStep."); }

TEST_F(FmuRuntimeTest, ModelExchangeOnlyIsALoadError) {
    ExpectLoadError(ReferenceFmu("Dahlquist"), "does not support Co-Simulation", [](ModelDescription& description) { description.co_simulation.reset(); });
}

TEST_F(FmuRuntimeTest, Fmi3IsRejected) {
    // The FMI 3.0 Reference FMU is rejected while its model description is read...
    const FmuArchive archive = FmuArchive::Extract(test::ReferenceFmi3Fmu("Dahlquist"), temp_.Path() / "fmi3");
    EXPECT_THROW(static_cast<void>(ReadModelDescription(archive.ModelDescriptionPath(), archive.Source())), LoadError);
    // ...and LoadFmu refuses FMI 3.0 descriptions as well.
    ExpectLoadError(ReferenceFmu("Dahlquist"), "FMI 3.0", [](ModelDescription& description) { description.fmi_version = FmiVersion::kFmi3; });
}

// --- Vecosim's test FMU ---

class TestFmuTest : public FmuRuntimeTest {
   protected:
    // Loads and starts the test FMU with the given Real and Boolean parameters.
    std::unique_ptr<Fmu> StartTestFmu(const std::vector<std::pair<std::string, double>>& reals, const std::vector<std::pair<std::string, bool>>& booleans = {}) {
        auto fmu = Load(TestFmu("VecosimTestFmu"), "test");
        Start(*fmu, 1.0, [&](Fmu& started) {
            for (const auto& [name, value] : reals) {
                started.SetReal({Reference(started, name)}, {value});
            }
            for (const auto& [name, value] : booleans) {
                started.SetBoolean({Reference(started, name)}, {value});
            }
        });
        return fmu;
    }
};

TEST_F(TestFmuTest, ForwardsLogMessagesWithVariableNames) {
    const auto fmu = StartTestFmu({}, {{"log_every_step", true}});
    fmu->SetString({Reference(*fmu, "label")}, {"probe"});
    ASSERT_EQ(fmu->DoStep(0.0, 0.25), StepResult::kOk);
    ASSERT_EQ(fmu->DoStep(0.25, 0.25), StepResult::kOk);
    const auto messages = ReportsWith("[logAll]");
    ASSERT_EQ(messages.size(), 2U);
    EXPECT_EQ(messages[0].severity, report::Severity::kInfo);
    EXPECT_EQ(messages[0].source, "test");
    EXPECT_EQ(messages[0].message, "[logAll] probe: step 1 ends at end_time = 0.25");
    EXPECT_EQ(messages[1].message, "[logAll] probe: step 2 ends at end_time = 0.5");
    EXPECT_EQ(fmu->GetString({Reference(*fmu, "label")}), std::vector<std::string> {"probe"});
}

TEST_F(TestFmuTest, FinishesThroughDiscardAndTerminated) {
    const auto fmu = StartTestFmu({{"finish_at", 0.5}});
    EXPECT_EQ(fmu->DoStep(0.0, 0.25), StepResult::kOk);
    EXPECT_EQ(fmu->DoStep(0.25, 0.25), StepResult::kFinished);
    EXPECT_EQ(fmu->GetInteger({Reference(*fmu, "steps")}).at(0), 2);
    fmu->Terminate();
    EXPECT_TRUE(collecting_.sink->Reports().empty());
}

TEST_F(TestFmuTest, FailingStatusQueryFinishesWithAWarning) {
    const auto fmu = StartTestFmu({{"finish_at", 0.25}}, {{"terminated_status_fails", true}});
    EXPECT_EQ(fmu->DoStep(0.0, 0.25), StepResult::kFinished);
    EXPECT_EQ(ReportsWith("treated as finished").size(), 1U);
    EXPECT_EQ(ReportsWith("[logStatusError] fmi2GetBooleanStatus fails on request").size(), 1U);
}

TEST_F(TestFmuTest, DiscardWithoutTerminatedIsAnError) {
    const auto fmu = StartTestFmu({{"discard_at", 0.25}});
    EXPECT_EQ(fmu->DoStep(0.0, 0.25), StepResult::kError);
    EXPECT_EQ(ReportsWith("returned fmi2Discard without finishing").size(), 1U);
}

TEST_F(TestFmuTest, ErrorStopsTheFmu) {
    const auto fmu = StartTestFmu({{"error_at", 0.5}});
    EXPECT_EQ(fmu->DoStep(0.0, 0.25), StepResult::kOk);
    EXPECT_EQ(fmu->DoStep(0.25, 0.25), StepResult::kError);
    EXPECT_THROW(static_cast<void>(fmu->DoStep(0.5, 0.25)), FmuError);
    EXPECT_EQ(ReportsWith("[logStatusError] error at t = 0.5").size(), 1U);
    EXPECT_EQ(ReportsWith("fmi2DoStep at t = 0.25 s returned fmi2Error.").size(), 1U);
}

TEST_F(TestFmuTest, FatalErrorAbandonsTheFmu) {
    auto fmu = StartTestFmu({{"fatal_at", 0.25}});
    EXPECT_EQ(fmu->DoStep(0.0, 0.25), StepResult::kFatal);
    EXPECT_THROW(static_cast<void>(fmu->GetInteger({Reference(*fmu, "steps")})), FmuError);
    EXPECT_EQ(ReportsWith("[logStatusFatal] fatal error at t = 0.25").size(), 1U);
    EXPECT_EQ(ReportsWith("returned fmi2Fatal").size(), 1U);
    fmu.reset();  // neither terminated nor freed; the library stays loaded
}

TEST_F(TestFmuTest, WarningsAreReportedOnceAndCounted) {
    const auto fmu = StartTestFmu({{"warning_at", 0.25}});
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(fmu->DoStep(i * 0.25, 0.25), StepResult::kWarning);
    }
    EXPECT_EQ(ReportsWith("[logStatusWarning] warning").size(), 1U);
    EXPECT_EQ(ReportsWith("fmi2DoStep returned fmi2Warning.").size(), 1U);
}

TEST_F(TestFmuTest, AllCallsComeFromTheInstantiatingThread) {
    // check_thread makes the FMU fail any call from another thread; a whole lifecycle passes.
    const auto fmu = StartTestFmu({}, {{"check_thread", true}});
    EXPECT_EQ(fmu->DoStep(0.0, 0.5), StepResult::kOk);
    fmu->Terminate();
    fmu->Shutdown();
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 0U);
}

}  // namespace
}  // namespace vecosim::fmi
