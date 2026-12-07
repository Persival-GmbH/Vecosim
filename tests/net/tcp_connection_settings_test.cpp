// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "net/tcp_connection_settings.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::net {
namespace {

TEST(TcpConnectionSettingsTest, DefaultsToLocalSensorDataPushPull) {
    const TcpConnectionSettings settings;

    EXPECT_EQ(settings.host, "127.0.0.1");
    EXPECT_EQ(settings.port, 3456);
    EXPECT_EQ(settings.type, osi::OsiMessageType::kSensorData);
    EXPECT_EQ(settings.pattern, MessagePattern::kPushPull);
    EXPECT_EQ(Endpoint(settings), "tcp://127.0.0.1:3456");
}

TEST(TcpConnectionSettingsTest, ComparesAllFields) {
    TcpConnectionSettings other;
    EXPECT_EQ(other, TcpConnectionSettings {});

    other.pattern = MessagePattern::kClientServer;
    EXPECT_NE(other, TcpConnectionSettings {});
}

TEST(TcpConnectionSettingsTest, NamesPatterns) {
    EXPECT_EQ(ToString(MessagePattern::kPushPull), "Push/Pull");
    EXPECT_EQ(ToString(MessagePattern::kClientServer), "Client/Server");
}

TEST(TcpConnectionSettingsTest, AcceptsIpv4Addresses) {
    EXPECT_TRUE(IsValidHost("0.0.0.0"));
    EXPECT_TRUE(IsValidHost("127.0.0.1"));
    EXPECT_TRUE(IsValidHost("255.255.255.255"));
}

TEST(TcpConnectionSettingsTest, RejectsInvalidIpv4Addresses) {
    for (const std::string host : {"", "-127.0.0.1", "127.-0.0.1", "127.0.0.-1", "..0.0.1", "127.125.0.0.1", "127.0.0.0.", ".127.0.0.1", "1+7.0.0.1", "1*7.0.0.1", "127.+.0.1",
                                   "127.0._.1", "127.0.0.1_", "256.0.0.1", "1000.0.0.1", "127.0.0", "127", "127.00.0.1", "127.0.0.1:3456"}) {
        EXPECT_FALSE(IsValidHost(host)) << host;
    }
}

TEST(TcpConnectionSettingsTest, AcceptsHostNames) {
    EXPECT_TRUE(IsValidHost("localhost"));
    EXPECT_TRUE(IsValidHost("sim-pc-01"));
    EXPECT_TRUE(IsValidHost("sim.example.com"));
    EXPECT_TRUE(IsValidHost("1st-host"));
}

TEST(TcpConnectionSettingsTest, RejectsInvalidHostNames) {
    for (const std::string& host :
         std::vector<std::string> {"-host", "host-", "my host", "host..name", "host.", "tcp://localhost", "host_name", "h\xc3\xb6st", std::string(64, 'a')}) {
        EXPECT_FALSE(IsValidHost(host)) << host;
    }
    EXPECT_TRUE(IsValidHost(std::string(63, 'a')));
}

TEST(TcpConnectionSettingsTest, ParsesPorts) {
    EXPECT_EQ(ParsePort("1234"), 1234);
    EXPECT_EQ(ParsePort("1"), 1);
    EXPECT_EQ(ParsePort("65535"), 65535);
    for (const std::string port : {"", "0", "000", "001414", "012", "-156", "1+6", "65536", "1000000", "80.8", " 80"}) {
        EXPECT_FALSE(ParsePort(port)) << port;
    }
}

TEST(TcpConnectionSettingsTest, ParsesShortNames) {
    EXPECT_EQ(ParseMessageTypeShortName("sd"), osi::OsiMessageType::kSensorData);
    EXPECT_EQ(ParseMessageTypeShortName("sv"), osi::OsiMessageType::kSensorView);
    EXPECT_EQ(ParseMessageTypeShortName("gt"), osi::OsiMessageType::kGroundTruth);
    EXPECT_FALSE(ParseMessageTypeShortName("tt"));
    EXPECT_EQ(ParsePatternShortName("pp"), MessagePattern::kPushPull);
    EXPECT_EQ(ParsePatternShortName("cs"), MessagePattern::kClientServer);
    EXPECT_FALSE(ParsePatternShortName("PP"));
}

TEST(TcpConnectionSettingsTest, ParsesValidCommandLineArguments) {
    const auto sensor_data = ParseTcpConnectionArguments("127.0.0.1", "8080", "sd", "pp");
    ASSERT_TRUE(sensor_data.settings);
    EXPECT_EQ(*sensor_data.settings, (TcpConnectionSettings {"127.0.0.1", 8080, osi::OsiMessageType::kSensorData, MessagePattern::kPushPull}));

    const auto sensor_view = ParseTcpConnectionArguments("localhost", "8080", "sv", "cs");
    ASSERT_TRUE(sensor_view.settings);
    EXPECT_EQ(*sensor_view.settings, (TcpConnectionSettings {"localhost", 8080, osi::OsiMessageType::kSensorView, MessagePattern::kClientServer}));

    const auto ground_truth = ParseTcpConnectionArguments("127.0.0.1", "8080", "gt", "pp");
    ASSERT_TRUE(ground_truth.settings);
    EXPECT_EQ(ground_truth.settings->type, osi::OsiMessageType::kGroundTruth);
}

TEST(TcpConnectionSettingsTest, NamesTheInvalidCommandLineArgument) {
    const auto invalid_host = ParseTcpConnectionArguments("1000.0.0.1", "8080", "sd", "pp");
    EXPECT_FALSE(invalid_host.settings);
    EXPECT_NE(invalid_host.error.find("1000.0.0.1"), std::string::npos);

    const auto invalid_port = ParseTcpConnectionArguments("127.0.0.1", "80.8", "sd", "pp");
    EXPECT_FALSE(invalid_port.settings);
    EXPECT_NE(invalid_port.error.find("port"), std::string::npos);

    const auto invalid_type = ParseTcpConnectionArguments("127.0.0.1", "8080", "tt", "pp");
    EXPECT_FALSE(invalid_type.settings);
    EXPECT_NE(invalid_type.error.find("message type"), std::string::npos);

    const auto invalid_pattern = ParseTcpConnectionArguments("127.0.0.1", "8080", "sv", "tt");
    EXPECT_FALSE(invalid_pattern.settings);
    EXPECT_NE(invalid_pattern.error.find("message pattern"), std::string::npos);
}

}  // namespace
}  // namespace vecosim::net
