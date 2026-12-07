// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmi2_fmu.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "fmi/model_description.h"
#include "support/collecting_reporter.h"

namespace vecosim::fmi {
namespace {

using vecosim::test::CollectingReporter;

// State of the fake FMI functions: records every call and returns configured statuses.
struct Fake {
    std::vector<std::string> calls;
    fmi2Status status = fmi2OK;            // returned by every call except fmi2DoStep and fmi2GetBooleanStatus
    fmi2Status step_status = fmi2OK;       // returned by fmi2DoStep
    fmi2Status terminated_query = fmi2OK;  // returned by fmi2GetBooleanStatus
    fmi2Boolean terminated = fmi2False;
    bool refuse_instantiation = false;
    // Arguments of the last calls.
    std::string guid;
    std::string resource_location;
    fmi2Boolean visible = fmi2True;
    fmi2Boolean logging_on = fmi2False;
    fmi2Boolean stop_time_defined = fmi2False;
    double start_time = -1.0;
    double stop_time = -1.0;
    double step_time = -1.0;
    double step_size = -1.0;
    std::vector<std::string> categories;
    std::vector<double> reals;
    std::vector<fmi2Integer> integers;
    std::vector<fmi2Boolean> booleans;
    std::vector<std::string> strings;
    const fmi2CallbackFunctions* callbacks = nullptr;
};

Fake& State() {
    static Fake fake;
    return fake;
}

int g_component = 0;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the fake's instance address.

fmi2Status Record(const char* name) {
    State().calls.emplace_back(name);
    return State().status;
}

Fmi2Functions FakeFunctions() {
    Fmi2Functions functions;
    functions.get_version = []() -> const char* { return "2.0"; };
    functions.set_debug_logging = [](fmi2Component, fmi2Boolean on, std::size_t count, const fmi2String categories[]) {
        State().logging_on = on;
        State().categories.assign(categories, categories + count);
        return Record("fmi2SetDebugLogging");
    };
    functions.instantiate = [](fmi2String, fmi2Type, fmi2String guid, fmi2String resources, const fmi2CallbackFunctions* callbacks, fmi2Boolean visible,
                               fmi2Boolean logging_on) -> fmi2Component {
        Record("fmi2Instantiate");
        State().guid = guid;
        State().resource_location = resources;
        State().callbacks = callbacks;
        State().visible = visible;
        State().logging_on = logging_on;
        return State().refuse_instantiation ? nullptr : &g_component;
    };
    functions.free_instance = [](fmi2Component) { Record("fmi2FreeInstance"); };
    functions.setup_experiment = [](fmi2Component, fmi2Boolean, fmi2Real, fmi2Real start, fmi2Boolean stop_defined, fmi2Real stop) {
        State().start_time = start;
        State().stop_time_defined = stop_defined;
        State().stop_time = stop;
        return Record("fmi2SetupExperiment");
    };
    functions.enter_initialization_mode = [](fmi2Component) { return Record("fmi2EnterInitializationMode"); };
    functions.exit_initialization_mode = [](fmi2Component) { return Record("fmi2ExitInitializationMode"); };
    functions.terminate = [](fmi2Component) { return Record("fmi2Terminate"); };
    functions.get_real = [](fmi2Component, const fmi2ValueReference[], std::size_t count, fmi2Real values[]) {
        for (std::size_t i = 0; i < count; ++i) {
            values[i] = 1.5 * static_cast<double>(i + 1);
        }
        return Record("fmi2GetReal");
    };
    functions.get_integer = [](fmi2Component, const fmi2ValueReference[], std::size_t count, fmi2Integer values[]) {
        for (std::size_t i = 0; i < count; ++i) {
            values[i] = -static_cast<fmi2Integer>(i + 1);
        }
        return Record("fmi2GetInteger");
    };
    functions.get_boolean = [](fmi2Component, const fmi2ValueReference[], std::size_t count, fmi2Boolean values[]) {
        for (std::size_t i = 0; i < count; ++i) {
            values[i] = (i % 2 == 0) ? 7 : fmi2False;  // any non-zero value is true
        }
        return Record("fmi2GetBoolean");
    };
    functions.get_string = [](fmi2Component, const fmi2ValueReference[], std::size_t count, fmi2String values[]) {
        for (std::size_t i = 0; i < count; ++i) {
            values[i] = (i == 0) ? "first" : nullptr;
        }
        return Record("fmi2GetString");
    };
    functions.set_real = [](fmi2Component, const fmi2ValueReference[], std::size_t count, const fmi2Real values[]) {
        State().reals.assign(values, values + count);
        return Record("fmi2SetReal");
    };
    functions.set_integer = [](fmi2Component, const fmi2ValueReference[], std::size_t count, const fmi2Integer values[]) {
        State().integers.assign(values, values + count);
        return Record("fmi2SetInteger");
    };
    functions.set_boolean = [](fmi2Component, const fmi2ValueReference[], std::size_t count, const fmi2Boolean values[]) {
        State().booleans.assign(values, values + count);
        return Record("fmi2SetBoolean");
    };
    functions.set_string = [](fmi2Component, const fmi2ValueReference[], std::size_t count, const fmi2String values[]) {
        State().strings.assign(values, values + count);
        return Record("fmi2SetString");
    };
    functions.do_step = [](fmi2Component, fmi2Real time, fmi2Real step_size, fmi2Boolean) {
        Record("fmi2DoStep");
        State().step_time = time;
        State().step_size = step_size;
        return State().step_status;
    };
    functions.get_boolean_status = [](fmi2Component, fmi2StatusKind kind, fmi2Boolean* value) {
        Record(kind == fmi2Terminated ? "fmi2GetBooleanStatus(fmi2Terminated)" : "fmi2GetBooleanStatus");
        *value = State().terminated;
        return State().terminated_query;
    };
    functions.cancel_step = [](fmi2Component) { return Record("fmi2CancelStep"); };
    return functions;
}

class Fmi2FmuTest : public ::testing::Test {
   protected:
    void SetUp() override { State() = Fake(); }

    std::optional<Fmi2Fmu>& Make() {
        ModelDescription description;
        description.guid = "{guid}";
        fmu_.emplace(FakeFunctions(), description, "node", "file:///fmu/resources/", collecting_.reporter);
        return fmu_;
    }

    // Brings the FMU into the stepping state.
    Fmi2Fmu& Initialized() {
        Fmi2Fmu& fmu = *Make();
        fmu.Instantiate(false);
        fmu.SetupExperiment(0.0, 10.0);
        fmu.EnterInitializationMode();
        fmu.ExitInitializationMode();
        State().calls.clear();
        return fmu;
    }

    static std::vector<std::string> Calls() { return State().calls; }

    // Expects an FmuError with an Error report from the node whose message contains the text.
    template <typename Call>
    static void ExpectFmuError(Call call, const std::string& message_part) {
        try {
            call();
            FAIL() << "expected an FmuError containing \"" << message_part << "\"";
        } catch (const FmuError& error) {
            EXPECT_EQ(error.Report().severity, report::Severity::kError);
            EXPECT_EQ(error.Report().source, "node");
            EXPECT_NE(error.Report().message.find(message_part), std::string::npos) << error.Report().message;
            EXPECT_FALSE(error.Report().hint.empty());
        }
    }

    CollectingReporter collecting_;
    std::optional<Fmi2Fmu> fmu_;
};

TEST_F(Fmi2FmuTest, RunsTheLifecycleInOrder) {
    Fmi2Fmu& fmu = *Make();
    fmu.Instantiate(true);
    fmu.SetupExperiment(1.0, 5.0);
    fmu.EnterInitializationMode();
    fmu.ExitInitializationMode();
    EXPECT_EQ(fmu.DoStep(1.0, 0.5), StepResult::kOk);
    fmu.Terminate();
    fmu.Shutdown();
    fmu.Shutdown();  // idempotent

    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2Instantiate", "fmi2SetupExperiment", "fmi2EnterInitializationMode", "fmi2ExitInitializationMode", "fmi2DoStep",
                                                  "fmi2Terminate", "fmi2FreeInstance"}));
    EXPECT_EQ(State().guid, "{guid}");
    EXPECT_EQ(State().resource_location, "file:///fmu/resources/");
    EXPECT_EQ(State().visible, fmi2False);
    EXPECT_EQ(State().logging_on, fmi2True);
    EXPECT_EQ(State().start_time, 1.0);
    EXPECT_EQ(State().stop_time_defined, fmi2True);
    EXPECT_EQ(State().stop_time, 5.0);
    EXPECT_EQ(State().step_time, 1.0);
    EXPECT_EQ(State().step_size, 0.5);
    EXPECT_NE(State().callbacks, nullptr);
    EXPECT_TRUE(collecting_.sink->Reports().empty());
}

TEST_F(Fmi2FmuTest, SetupWithoutStopTimeLeavesItUndefined) {
    Fmi2Fmu& fmu = *Make();
    fmu.Instantiate(false);
    fmu.SetupExperiment(0.0, std::nullopt);
    EXPECT_EQ(State().stop_time_defined, fmi2False);
    EXPECT_EQ(State().logging_on, fmi2False);
}

TEST_F(Fmi2FmuTest, RejectsCallsOutOfOrder) {
    Fmi2Fmu& fmu = *Make();
    ExpectFmuError([&] { static_cast<void>(fmu.DoStep(0.0, 1.0)); }, "fmi2DoStep called while the FMU is not instantiated");
    ExpectFmuError([&] { fmu.SetupExperiment(0.0, std::nullopt); }, "fmi2SetupExperiment called while the FMU is not instantiated");
    fmu.Instantiate(false);
    ExpectFmuError([&] { fmu.Instantiate(false); }, "fmi2Instantiate called while the FMU is instantiated");
    ExpectFmuError([&] { fmu.EnterInitializationMode(); }, "before fmi2SetupExperiment");
    ExpectFmuError([&] { static_cast<void>(fmu.GetReal({1})); }, "fmi2GetReal called while the FMU is instantiated");
    fmu.SetupExperiment(0.0, std::nullopt);
    ExpectFmuError([&] { fmu.SetupExperiment(0.0, std::nullopt); }, "called twice");
    ExpectFmuError([&] { fmu.Terminate(); }, "fmi2Terminate called while the FMU is instantiated");
    fmu.EnterInitializationMode();
    ExpectFmuError([&] { static_cast<void>(fmu.DoStep(0.0, 1.0)); }, "in initialization mode");
    fmu.ExitInitializationMode();
    fmu.Terminate();
    ExpectFmuError([&] { static_cast<void>(fmu.DoStep(0.0, 1.0)); }, "while the FMU is terminated");
    ExpectFmuError([&] { fmu.SetReal({1}, {1.0}); }, "fmi2SetReal called while the FMU is terminated");
    EXPECT_EQ(fmu.GetReal({1}), std::vector<double> {1.5});  // getters stay allowed after terminate
}

TEST_F(Fmi2FmuTest, RejectsCallsFromAnotherThread) {
    Fmi2Fmu& fmu = Initialized();
    std::thread other([&] { ExpectFmuError([&] { static_cast<void>(fmu.DoStep(0.0, 1.0)); }, "from another thread than fmi2Instantiate"); });
    other.join();
    EXPECT_TRUE(Calls().empty());
}

TEST_F(Fmi2FmuTest, ShutdownFromAnotherThreadWarnsButFrees) {
    Fmi2Fmu& fmu = Initialized();
    std::thread other([&] { fmu.Shutdown(); });
    other.join();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2Terminate", "fmi2FreeInstance"}));
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kWarning), 1U);
}

TEST_F(Fmi2FmuTest, FailedInstantiationThrowsAndFreesNothing) {
    State().refuse_instantiation = true;
    Fmi2Fmu& fmu = *Make();
    ExpectFmuError([&] { fmu.Instantiate(false); }, "fmi2Instantiate failed");
    fmu_.reset();
    EXPECT_EQ(Calls(), std::vector<std::string> {"fmi2Instantiate"});
}

TEST_F(Fmi2FmuTest, MapsStepStatuses) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Warning;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kWarning);
    EXPECT_EQ(fmu.DoStep(1.0, 1.0), StepResult::kWarning);
    State().step_status = fmi2OK;
    EXPECT_EQ(fmu.DoStep(2.0, 1.0), StepResult::kOk);
    // One Warning, the repeat is counted.
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kWarning), 1U);
}

TEST_F(Fmi2FmuTest, DiscardWithTerminatedFinishesTheFmu) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Discard;
    State().terminated = fmi2True;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kFinished);
    ExpectFmuError([&] { static_cast<void>(fmu.DoStep(1.0, 1.0)); }, "stopped after fmi2Discard");
    EXPECT_EQ(fmu.GetInteger({1, 2}), (std::vector<std::int32_t> {-1, -2}));
    fmu.Terminate();
    fmu.Shutdown();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2DoStep", "fmi2GetBooleanStatus(fmi2Terminated)", "fmi2GetInteger", "fmi2Terminate", "fmi2FreeInstance"}));
    EXPECT_TRUE(collecting_.sink->Reports().empty());
}

TEST_F(Fmi2FmuTest, DiscardWithFailingStatusQueryFinishesWithAWarning) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Discard;
    State().terminated_query = fmi2Error;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kFinished);
    const auto reports = collecting_.sink->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kWarning);
    EXPECT_NE(reports[0].message.find("treated as finished"), std::string::npos);
    // After fmi2Error from the query, only fmi2FreeInstance is allowed.
    ExpectFmuError([&] { fmu.Terminate(); }, "while the FMU is failed");
    fmu.Shutdown();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2DoStep", "fmi2GetBooleanStatus(fmi2Terminated)", "fmi2FreeInstance"}));
}

TEST_F(Fmi2FmuTest, DiscardOfTheStatusQueryStillAllowsTerminate) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Discard;
    State().terminated_query = fmi2Discard;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kFinished);
    fmu.Terminate();
    EXPECT_EQ(Calls().back(), "fmi2Terminate");
}

TEST_F(Fmi2FmuTest, DiscardWithoutTerminatedIsAnError) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Discard;
    EXPECT_EQ(fmu.DoStep(0.5, 0.25), StepResult::kError);
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 1U);
    EXPECT_NE(collecting_.sink->Reports().front().message.find("t = 0.5 s"), std::string::npos);
    // stepFailed: terminate is still allowed.
    fmu.Shutdown();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2DoStep", "fmi2GetBooleanStatus(fmi2Terminated)", "fmi2Terminate", "fmi2FreeInstance"}));
}

TEST_F(Fmi2FmuTest, StepErrorAllowsOnlyFree) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Error;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kError);
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 1U);
    ExpectFmuError([&] { fmu.Terminate(); }, "while the FMU is failed");
    fmu.Shutdown();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2DoStep", "fmi2FreeInstance"}));
}

TEST_F(Fmi2FmuTest, StepFatalStopsAllCalls) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Fatal;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kFatal);
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kError), 1U);
    ExpectFmuError([&] { static_cast<void>(fmu.GetReal({1})); }, "failed fatally");
    // Log messages after the fatal error are dropped: the FMU is abandoned.
    State().callbacks->logger(State().callbacks->componentEnvironment, "node", fmi2Error, "logAll", "late");
    fmu_.reset();
    EXPECT_EQ(Calls(), std::vector<std::string> {"fmi2DoStep"});  // neither terminate nor free (FMI 2.0 section 2.1.3)
    EXPECT_EQ(collecting_.sink->Reports().size(), 1U);
}

TEST_F(Fmi2FmuTest, PendingIsCanceledAndAnError) {
    Fmi2Fmu& fmu = Initialized();
    State().step_status = fmi2Pending;
    EXPECT_EQ(fmu.DoStep(0.0, 1.0), StepResult::kError);
    fmu.Shutdown();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2DoStep", "fmi2CancelStep", "fmi2FreeInstance"}));
}

TEST_F(Fmi2FmuTest, FailingCallsThrowAndLeaveTheFmuFailed) {
    Fmi2Fmu& fmu = *Make();
    fmu.Instantiate(false);
    fmu.SetupExperiment(0.0, std::nullopt);
    State().status = fmi2Error;
    ExpectFmuError([&] { fmu.EnterInitializationMode(); }, "fmi2EnterInitializationMode returned fmi2Error");
    ExpectFmuError([&] { fmu.ExitInitializationMode(); }, "while the FMU is failed");
    fmu.Shutdown();
    EXPECT_EQ(Calls().back(), "fmi2FreeInstance");
}

TEST_F(Fmi2FmuTest, DiscardOfOtherCallsIsAnError) {
    Fmi2Fmu& fmu = Initialized();
    State().status = fmi2Discard;
    ExpectFmuError([&] { fmu.SetReal({1}, {2.0}); }, "fmi2SetReal returned fmi2Discard");
}

TEST_F(Fmi2FmuTest, FatalOfOtherCallsAbandonsTheFmu) {
    Fmi2Fmu& fmu = Initialized();
    State().status = fmi2Fatal;
    ExpectFmuError([&] { fmu.Terminate(); }, "fmi2Terminate returned fmi2Fatal");
    fmu_.reset();
    EXPECT_EQ(Calls(), std::vector<std::string> {"fmi2Terminate"});
}

TEST_F(Fmi2FmuTest, WarningsOfOtherCallsAreReported) {
    Fmi2Fmu& fmu = Initialized();
    State().status = fmi2Warning;
    fmu.SetInteger({1}, {3});
    const auto reports = collecting_.sink->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].severity, report::Severity::kWarning);
    EXPECT_EQ(reports[0].message, "fmi2SetInteger returned fmi2Warning.");
}

TEST_F(Fmi2FmuTest, ShutdownTerminatesOnlyAfterInitialization) {
    Fmi2Fmu& fmu = *Make();
    fmu.Instantiate(false);
    fmu.SetupExperiment(0.0, std::nullopt);
    fmu.EnterInitializationMode();
    fmu_.reset();  // the destructor shuts down
    const std::vector<std::string> calls = Calls();
    EXPECT_EQ(calls.back(), "fmi2FreeInstance");
    EXPECT_EQ(std::count(calls.begin(), calls.end(), "fmi2Terminate"), 0);
}

TEST_F(Fmi2FmuTest, ShutdownReportsAFailingTerminateAsWarning) {
    Fmi2Fmu& fmu = Initialized();
    State().status = fmi2Error;
    fmu.Shutdown();
    EXPECT_EQ(Calls(), (std::vector<std::string> {"fmi2Terminate", "fmi2FreeInstance"}));
    EXPECT_EQ(collecting_.sink->Count(report::Severity::kWarning), 1U);
}

TEST_F(Fmi2FmuTest, ShutdownOfAnUninstantiatedFmuCallsNothing) {
    Make()->Shutdown();
    EXPECT_TRUE(Calls().empty());
}

TEST_F(Fmi2FmuTest, ConvertsValuesOfAllTypes) {
    Fmi2Fmu& fmu = Initialized();
    EXPECT_EQ(fmu.GetReal({4, 5}), (std::vector<double> {1.5, 3.0}));
    EXPECT_EQ(fmu.GetBoolean({1, 2, 3}), (std::vector<bool> {true, false, true}));
    EXPECT_EQ(fmu.GetString({1, 2}), (std::vector<std::string> {"first", ""}));
    EXPECT_TRUE(fmu.GetReal({}).empty());

    fmu.SetReal({1, 2}, {0.5, -2.0});
    fmu.SetInteger({1}, {-9});
    fmu.SetBoolean({1, 2}, {true, false});
    fmu.SetString({1}, {"text"});
    EXPECT_EQ(State().reals, (std::vector<double> {0.5, -2.0}));
    EXPECT_EQ(State().integers, std::vector<fmi2Integer> {-9});
    EXPECT_EQ(State().booleans, (std::vector<fmi2Boolean> {fmi2True, fmi2False}));
    EXPECT_EQ(State().strings, std::vector<std::string> {"text"});

    ExpectFmuError([&] { fmu.SetReal({1, 2}, {0.5}); }, "2 references and 1 values");
}

TEST_F(Fmi2FmuTest, SwitchesDebugLoggingCategories) {
    Fmi2Fmu& fmu = Initialized();
    fmu.SetDebugLogging(true, {"logAll", "logStatusError"});
    EXPECT_EQ(State().logging_on, fmi2True);
    EXPECT_EQ(State().categories, (std::vector<std::string> {"logAll", "logStatusError"}));
}

TEST_F(Fmi2FmuTest, ForwardsLogMessagesOfTheFmu) {
    Fmi2Fmu& fmu = *Make();
    fmu.Instantiate(false);
    State().callbacks->logger(State().callbacks->componentEnvironment, "node", fmi2Warning, "logStatusWarning", "value %d", 3);
    const auto reports = collecting_.sink->Reports();
    ASSERT_EQ(reports.size(), 1U);
    EXPECT_EQ(reports[0].source, "node");
    EXPECT_EQ(reports[0].message, "[logStatusWarning] value 3");
}

}  // namespace
}  // namespace vecosim::fmi
