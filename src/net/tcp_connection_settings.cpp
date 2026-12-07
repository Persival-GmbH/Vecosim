// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "net/tcp_connection_settings.h"

#include <algorithm>
#include <cstddef>
#include <tuple>

namespace vecosim::net {

namespace {

constexpr std::size_t kMaximumHostLength = 253;
constexpr std::size_t kMaximumLabelLength = 63;
constexpr std::size_t kMaximumPortDigits = 5;
constexpr unsigned kMaximumPort = 65535;
constexpr int kIpv4Parts = 4;
constexpr int kMaximumIpv4Part = 255;
constexpr int kDecimalBase = 10;

bool IsDigit(const char character) { return character >= '0' && character <= '9'; }

bool IsLetter(const char character) { return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z'); }

// A decimal number without leading zeros and without sign, at most max_digits long.
std::optional<unsigned> ParseDecimal(const std::string_view text, const std::size_t max_digits) {
    if (text.empty() || text.size() > max_digits || !std::all_of(text.cbegin(), text.cend(), IsDigit) || (text.size() > 1 && text.front() == '0')) {
        return std::nullopt;
    }
    unsigned value = 0;
    for (const char digit : text) {
        value = value * kDecimalBase + static_cast<unsigned>(digit - '0');
    }
    return value;
}

bool IsValidIpv4(std::string_view text) {
    for (int part = 0; part < kIpv4Parts; ++part) {
        const std::size_t dot = text.find('.');
        const bool last = part == kIpv4Parts - 1;
        if (last != (dot == std::string_view::npos)) {
            return false;
        }
        const auto value = ParseDecimal(text.substr(0, dot), 3);
        if (!value || *value > kMaximumIpv4Part) {
            return false;
        }
        text = last ? std::string_view() : text.substr(dot + 1);
    }
    return true;
}

bool IsValidLabel(const std::string_view label) {
    if (label.empty() || label.size() > kMaximumLabelLength || label.front() == '-' || label.back() == '-') {
        return false;
    }
    return std::all_of(label.cbegin(), label.cend(), [](const char character) { return IsLetter(character) || IsDigit(character) || character == '-'; });
}

bool IsValidHostName(std::string_view name) {
    if (name.empty() || name.size() > kMaximumHostLength) {
        return false;
    }
    while (true) {
        const std::size_t dot = name.find('.');
        if (!IsValidLabel(name.substr(0, dot))) {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        name = name.substr(dot + 1);
    }
}

}  // namespace

bool TcpConnectionSettings::operator==(const TcpConnectionSettings& other) const {
    return std::tie(host, port, type, pattern) == std::tie(other.host, other.port, other.type, other.pattern);
}

bool TcpConnectionSettings::operator!=(const TcpConnectionSettings& other) const { return !(*this == other); }

std::string_view ToString(const MessagePattern pattern) {
    switch (pattern) {
        case MessagePattern::kPushPull:
            return "Push/Pull";
        case MessagePattern::kClientServer:
            return "Client/Server";
    }
    return "Unknown";
}

std::string Endpoint(const TcpConnectionSettings& settings) { return "tcp://" + settings.host + ":" + std::to_string(settings.port); }

bool IsValidHost(const std::string_view host) {
    const bool numeric = std::all_of(host.cbegin(), host.cend(), [](const char character) { return IsDigit(character) || character == '.'; });
    return numeric ? IsValidIpv4(host) : IsValidHostName(host);
}

std::optional<std::uint16_t> ParsePort(const std::string_view text) {
    const auto value = ParseDecimal(text, kMaximumPortDigits);
    if (!value || *value == 0 || *value > kMaximumPort) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(*value);
}

std::optional<osi::OsiMessageType> ParseMessageTypeShortName(const std::string_view text) {
    if (text == "sd") {
        return osi::OsiMessageType::kSensorData;
    }
    if (text == "sv") {
        return osi::OsiMessageType::kSensorView;
    }
    if (text == "gt") {
        return osi::OsiMessageType::kGroundTruth;
    }
    return std::nullopt;
}

std::optional<MessagePattern> ParsePatternShortName(const std::string_view text) {
    if (text == "pp") {
        return MessagePattern::kPushPull;
    }
    if (text == "cs") {
        return MessagePattern::kClientServer;
    }
    return std::nullopt;
}

TcpArgumentsResult ParseTcpConnectionArguments(const std::string_view host, const std::string_view port, const std::string_view type, const std::string_view pattern) {
    if (!IsValidHost(host)) {
        return {std::nullopt, "Invalid IP address or host name: " + std::string(host)};
    }
    const auto parsed_port = ParsePort(port);
    if (!parsed_port) {
        return {std::nullopt, "Invalid port: " + std::string(port) + " (expected 1 to 65535)"};
    }
    const auto parsed_type = ParseMessageTypeShortName(type);
    if (!parsed_type) {
        return {std::nullopt, "Invalid OSI message type: " + std::string(type) + " (expected sd, sv or gt)"};
    }
    const auto parsed_pattern = ParsePatternShortName(pattern);
    if (!parsed_pattern) {
        return {std::nullopt, "Invalid message pattern: " + std::string(pattern) + " (expected pp or cs)"};
    }
    return {TcpConnectionSettings {std::string(host), *parsed_port, *parsed_type, *parsed_pattern}, {}};
}

}  // namespace vecosim::net
