// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "link/session_token.h"

#include <string>

#include <gtest/gtest.h>

namespace vecosim::link {
namespace {

TEST(SessionTokenTest, RandomTokensDiffer) {
    const SessionToken first = SessionToken::Random();
    const SessionToken second = SessionToken::Random();

    EXPECT_NE(first, second);
    EXPECT_EQ(first.Hex().size(), 32U);
    EXPECT_EQ(first.Bytes().size(), SessionToken::kSize);
}

TEST(SessionTokenTest, RoundTripsThroughHexAndBytes) {
    const SessionToken token = SessionToken::Random();

    EXPECT_EQ(SessionToken::FromHex(token.Hex()), token);
    EXPECT_EQ(SessionToken::FromBytes(token.Bytes()), token);
}

TEST(SessionTokenTest, ReadsHexDigitsOfBothCases) {
    const auto token = SessionToken::FromHex("00112233445566778899AABBCCDDEEFF");

    ASSERT_TRUE(token);
    EXPECT_EQ(token->Hex(), "00112233445566778899aabbccddeeff");
    EXPECT_EQ(token->Bytes(), std::string("\x00\x11\x22\x33\x44\x55\x66\x77\x88\x99\xaa\xbb\xcc\xdd\xee\xff", 16));
}

TEST(SessionTokenTest, RejectsWhatIsNoToken) {
    EXPECT_FALSE(SessionToken::FromHex(""));
    EXPECT_FALSE(SessionToken::FromHex("00112233445566778899aabbccddeef"));
    EXPECT_FALSE(SessionToken::FromHex("00112233445566778899aabbccddeeff0"));
    EXPECT_FALSE(SessionToken::FromHex("00112233445566778899aabbccddeefg"));
    EXPECT_FALSE(SessionToken::FromBytes(std::string(15, 'x')));
}

TEST(SessionTokenTest, MatchesOnlyItsOwnBytes) {
    const SessionToken token = SessionToken::Random();
    std::string other = token.Bytes();
    other.back() = static_cast<char>(other.back() ^ 1);

    EXPECT_TRUE(token.Matches(token.Bytes()));
    EXPECT_FALSE(token.Matches(other));
    EXPECT_FALSE(token.Matches(token.Bytes().substr(1)));
    EXPECT_FALSE(token.Matches(""));
}

}  // namespace
}  // namespace vecosim::link
