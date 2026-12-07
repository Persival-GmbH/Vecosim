// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/session_token.h"

#include <random>

namespace vecosim::link {

namespace {

constexpr std::string_view kDigits = "0123456789abcdef";
constexpr unsigned kBitsPerDigit = 4;
constexpr unsigned kDigitMask = 0x0F;

std::optional<std::uint8_t> DigitValue(const char digit) {
    if (digit >= '0' && digit <= '9') {
        return static_cast<std::uint8_t>(digit - '0');
    }
    if (digit >= 'a' && digit <= 'f') {
        return static_cast<std::uint8_t>(digit - 'a' + 10);
    }
    if (digit >= 'A' && digit <= 'F') {
        return static_cast<std::uint8_t>(digit - 'A' + 10);
    }
    return std::nullopt;
}

}  // namespace

SessionToken SessionToken::Random() {
    std::random_device device;
    std::uniform_int_distribution<unsigned> byte(0, UINT8_MAX);
    SessionToken token;
    for (std::uint8_t& value : token.bytes_) {
        value = static_cast<std::uint8_t>(byte(device));
    }
    return token;
}

std::optional<SessionToken> SessionToken::FromHex(const std::string_view hex) {
    if (hex.size() != 2 * kSize) {
        return std::nullopt;
    }
    SessionToken token;
    for (std::size_t index = 0; index < kSize; ++index) {
        const auto high = DigitValue(hex[2 * index]);
        const auto low = DigitValue(hex[(2 * index) + 1]);
        if (!high || !low) {
            return std::nullopt;
        }
        token.bytes_.at(index) = static_cast<std::uint8_t>((*high << kBitsPerDigit) | *low);
    }
    return token;
}

std::optional<SessionToken> SessionToken::FromBytes(const std::string_view bytes) {
    if (bytes.size() != kSize) {
        return std::nullopt;
    }
    SessionToken token;
    for (std::size_t index = 0; index < kSize; ++index) {
        token.bytes_.at(index) = static_cast<std::uint8_t>(bytes[index]);
    }
    return token;
}

std::string SessionToken::Hex() const {
    std::string hex;
    hex.reserve(2 * kSize);
    for (const std::uint8_t value : bytes_) {
        hex.push_back(kDigits[value >> kBitsPerDigit]);
        hex.push_back(kDigits[value & kDigitMask]);
    }
    return hex;
}

std::string SessionToken::Bytes() const {
    std::string bytes;
    bytes.reserve(kSize);
    for (const std::uint8_t value : bytes_) {
        bytes.push_back(static_cast<char>(value));
    }
    return bytes;
}

bool SessionToken::Matches(const std::string_view bytes) const {
    if (bytes.size() != kSize) {
        return false;
    }
    unsigned difference = 0;
    for (std::size_t index = 0; index < kSize; ++index) {
        difference |= static_cast<unsigned>(bytes_.at(index) ^ static_cast<std::uint8_t>(bytes[index]));
    }
    return difference == 0;
}

}  // namespace vecosim::link
