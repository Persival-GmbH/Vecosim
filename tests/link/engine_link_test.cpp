// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/engine_link.h"

#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::link {
namespace {

// One message of every kind, with every field set.
std::vector<proto::ControlMessage> EveryControlMessage() {
    std::vector<proto::ControlMessage> messages;
    const auto add = [&messages]() -> proto::ControlMessage& { return messages.emplace_back(); };

    proto::Hello& hello = *add().mutable_hello();
    hello.set_token(SessionToken::Random().Bytes());
    hello.set_protocol_version(kProtocolVersion);
    hello.set_vecosim_version("1.2.3");
    hello.set_pid(4242);
    hello.set_log_file("/tmp/vecosim_engine1.log");

    proto::Loaded& loaded = *add().mutable_loaded();
    loaded.set_system_name("dummy_sensor");
    *loaded.mutable_start_time() = ToProto(cosim::Rational(1, 2));
    *loaded.mutable_stop_time() = ToProto(cosim::Rational(10));
    loaded.set_end_type(proto::END_TYPE_END_TIME);
    *loaded.mutable_base_period() = ToProto(cosim::Rational(1, 30));
    proto::StreamInfo& stream = *loaded.add_streams();
    stream.set_input(1);
    stream.set_producer_node("sensor");
    stream.set_producer_port("OSMPSensorDataOut");
    stream.set_message_type("SensorData");
    stream.set_osi_version("3.7.0");

    proto::StateChanged& state = *add().mutable_state_changed();
    state.set_state(proto::ENGINE_STATE_PAUSED);
    *state.mutable_time() = ToProto(cosim::Rational(3, 10));

    proto::Progress& progress = *add().mutable_progress();
    *progress.mutable_time() = ToProto(cosim::Rational(7, 3));
    progress.set_real_time_factor(0.97);
    progress.set_ticks(70);

    *add().mutable_report() = ToProto(report::Report {report::Severity::kWarning, "camera", "Slow step.", "Use a smaller scene."}, 3);

    proto::Finished& finished = *add().mutable_finished();
    finished.set_result(proto::RUN_RESULT_FAILED);
    finished.set_exit_code(1);
    finished.add_trace_files("output/a.osi");

    add().mutable_load();
    add().mutable_run();
    add().mutable_pause();
    add().mutable_step()->set_input(2);
    add().mutable_stop();
    add().mutable_set_pacing()->set_pacing(proto::PACING_UNLIMITED);
    add().mutable_frame_set_done()->set_tick(12);
    return messages;
}

// Every control message survives encoding and decoding.
TEST(EngineLinkTest, RoundTripsEveryControlMessage) {
    const std::vector<proto::ControlMessage> messages = EveryControlMessage();
    std::set<int> cases;

    for (const proto::ControlMessage& message : messages) {
        const auto decoded = DecodeControlMessage(Encode(message));
        ASSERT_TRUE(decoded) << message.DebugString();
        EXPECT_EQ(decoded->DebugString(), message.DebugString());
        cases.insert(static_cast<int>(decoded->body_case()));
    }

    // Every kind of the protocol is covered.
    EXPECT_EQ(cases.size(), static_cast<std::size_t>(proto::ControlMessage::descriptor()->oneof_decl(0)->field_count()));
}

TEST(EngineLinkTest, AStepWithoutInputHasNoTarget) {
    proto::ControlMessage message;
    message.mutable_step();

    const auto decoded = DecodeControlMessage(Encode(message));

    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->step().target_case(), proto::Step::TARGET_NOT_SET);
}

TEST(EngineLinkTest, RoundTripsDataHeaders) {
    const SessionToken token = SessionToken::Random();
    proto::DataHeader frame;
    frame.set_token(token.Bytes());
    frame.mutable_frame()->set_input(1);
    *frame.mutable_frame()->mutable_time() = ToProto(cosim::Rational(1, 10));
    frame.mutable_frame()->set_tick(3);
    proto::DataHeader tick_end;
    tick_end.set_token(token.Bytes());
    tick_end.mutable_tick_end()->set_tick(3);
    *tick_end.mutable_tick_end()->mutable_time() = ToProto(cosim::Rational(1, 10));

    for (const proto::DataHeader& header : {frame, tick_end}) {
        const auto decoded = DecodeDataHeader(Encode(header));
        ASSERT_TRUE(decoded);
        EXPECT_EQ(decoded->DebugString(), header.DebugString());
        EXPECT_TRUE(token.Matches(decoded->token()));
    }
}

// A newer peer may add fields; they are ignored.
TEST(EngineLinkTest, IgnoresUnknownFields) {
    // Field 99 (varint 1) at the top level, and field 20 (string "x") inside the body.
    const std::string unknown_top("\x98\x06\x01", 3);
    proto::SetPacing pacing;
    pacing.set_pacing(proto::PACING_UNLIMITED);
    proto::ControlMessage message;
    ASSERT_TRUE(message.mutable_set_pacing()->ParseFromString(pacing.SerializeAsString() + std::string("\xa2\x01\x01x", 4)));

    const auto decoded = DecodeControlMessage(Encode(message) + unknown_top);

    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->set_pacing().pacing(), proto::PACING_UNLIMITED);
    proto::DataHeader header;
    header.mutable_tick_end()->set_tick(5);
    const auto decoded_header = DecodeDataHeader(Encode(header) + unknown_top);
    ASSERT_TRUE(decoded_header);
    EXPECT_EQ(decoded_header->tick_end().tick(), 5U);
}

TEST(EngineLinkTest, RejectsWhatIsNoMessage) {
    EXPECT_FALSE(DecodeControlMessage(""));
    EXPECT_FALSE(DecodeControlMessage(std::string("\xff\xff\xff\xff", 4)));
    EXPECT_FALSE(DecodeControlMessage(std::string("\x98\x06\x01", 3)));  // only an unknown field: no body
    EXPECT_FALSE(DecodeDataHeader(""));
    proto::DataHeader token_only;
    token_only.set_token("token");
    EXPECT_FALSE(DecodeDataHeader(Encode(token_only)));
}

TEST(EngineLinkTest, AcceptsAHelloWithTheTokenAndProtocolVersion) {
    const SessionToken token = SessionToken::Random();
    proto::Hello hello;
    hello.set_token(token.Bytes());
    hello.set_protocol_version(kProtocolVersion);

    EXPECT_FALSE(CheckHello(hello, token, "/opt/vecosim/bin/vecosim-cli"));
}

TEST(EngineLinkTest, DetectsAWrongProtocolVersion) {
    const SessionToken token = SessionToken::Random();
    proto::Hello hello;
    hello.set_token(token.Bytes());
    hello.set_protocol_version(kProtocolVersion + 1);
    hello.set_vecosim_version("9.9.9");

    const auto report = CheckHello(hello, token, "/usr/bin/vecosim-cli");

    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kError);
    EXPECT_EQ(report->source, "engine");
    EXPECT_NE(report->message.find("/usr/bin/vecosim-cli"), std::string::npos);
    EXPECT_NE(report->message.find("9.9.9"), std::string::npos);
    EXPECT_NE(report->hint.find("Reinstall Vecosim"), std::string::npos);
}

TEST(EngineLinkTest, DetectsAWrongToken) {
    proto::Hello hello;
    hello.set_token(SessionToken::Random().Bytes());
    hello.set_protocol_version(kProtocolVersion);

    const auto report = CheckHello(hello, SessionToken::Random(), "vecosim-cli");

    ASSERT_TRUE(report);
    EXPECT_EQ(report->severity, report::Severity::kError);
    EXPECT_FALSE(report->hint.empty());
}

TEST(EngineLinkTest, ConvertsTimes) {
    EXPECT_EQ(FromProto(ToProto(cosim::Rational(-7, 30))), cosim::Rational(-7, 30));
    proto::Time time;
    time.set_numerator(2);
    time.set_denominator(4);
    EXPECT_EQ(FromProto(time), cosim::Rational(1, 2));
    time.set_denominator(0);
    EXPECT_FALSE(FromProto(time));
    time.set_denominator(-2);
    EXPECT_FALSE(FromProto(time));
    time.set_numerator(std::numeric_limits<std::int64_t>::min());
    time.set_denominator(1);
    EXPECT_FALSE(FromProto(time));
}

TEST(EngineLinkTest, ConvertsEnums) {
    for (const auto pacing : {cosim::PacingMode::kRealTimeLimited, cosim::PacingMode::kUnlimited}) {
        EXPECT_EQ(FromProto(ToProto(pacing)), pacing);
    }
    for (const auto end_type : {cosim::EndType::kEndTime, cosim::EndType::kFirstComponent}) {
        EXPECT_EQ(FromProto(ToProto(end_type)), end_type);
    }
    for (const auto result : {cosim::RunResult::kCompleted, cosim::RunResult::kStoppedByComponent, cosim::RunResult::kInterrupted, cosim::RunResult::kFailed}) {
        EXPECT_EQ(FromProto(ToProto(result)), result);
    }
    EXPECT_FALSE(FromProto(proto::RUN_RESULT_UNSPECIFIED));
    // proto3 enums are open: a newer peer may send values this version does not know.
    EXPECT_FALSE(FromProto(static_cast<proto::RunResult>(42)));                                 // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(FromProto(static_cast<proto::Pacing>(42)), cosim::PacingMode::kRealTimeLimited);  // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange)
}

// Reports keep severity, source, message, hint and their count.
TEST(EngineLinkTest, ConvertsReports) {
    for (const auto severity : {report::Severity::kInfo, report::Severity::kWarning, report::Severity::kError}) {
        const report::Report report {severity, "lidar", "Message.", "Hint."};
        const proto::EngineReport message = ToProto(report, 5);
        EXPECT_EQ(message.occurrences(), 5U);
        const report::Report back = FromProto(message);
        EXPECT_EQ(back.severity, severity);
        EXPECT_EQ(back.source, "lidar");
        EXPECT_EQ(back.message, "Message.");
        EXPECT_EQ(back.hint, "Hint.");
    }
    proto::EngineReport unknown;
    unknown.set_severity(static_cast<proto::Severity>(7));  // NOLINT(clang-analyzer-optin.core.EnumCastOutOfRange): open proto3 enum, see above
    EXPECT_EQ(FromProto(unknown).severity, report::Severity::kError);
}

}  // namespace
}  // namespace vecosim::link
