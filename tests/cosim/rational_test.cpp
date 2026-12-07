// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/rational.h"

#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::cosim {
namespace {

constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

Rational Parsed(const std::string& text) {
    const auto value = Rational::Parse(text);
    if (!value) {
        throw std::invalid_argument("cannot parse " + text);
    }
    return *value;
}

TEST(RationalTest, IsNormalizedWithAPositiveDenominator) {
    EXPECT_EQ(Rational(2, 4), Rational(1, 2));
    EXPECT_EQ(Rational(1, -2).Numerator(), -1);
    EXPECT_EQ(Rational(1, -2).Denominator(), 2);
    EXPECT_EQ(Rational(0, -5), Rational());
    EXPECT_EQ(Rational().Denominator(), 1);
    EXPECT_TRUE(Rational(6, 3).IsInteger());
    EXPECT_FALSE(Rational(1, 3).IsInteger());
}

TEST(RationalTest, RejectsAZeroDenominatorAndTheMostNegativeInteger) {
    EXPECT_THROW(Rational(1, 0), std::invalid_argument);
    EXPECT_THROW(Rational {kMin}, RationalOverflow);
    EXPECT_THROW(Rational(1, kMin), RationalOverflow);
}

TEST(RationalTest, ParsesFractions) {
    EXPECT_EQ(Parsed("1/30"), Rational(1, 30));
    EXPECT_EQ(Parsed("2/60"), Rational(1, 30));
    EXPECT_EQ(Parsed(" -3 / 4 "), Rational(-3, 4));
    EXPECT_EQ(Parsed("3/-4"), Rational(-3, 4));
    EXPECT_EQ(Parsed("+1/+2"), Rational(1, 2));
}

// Decimal step sizes are exact, e.g. "0.02" is 1/50 and not the double nearest to it.
TEST(RationalTest, ParsesDecimalsExactly) {
    EXPECT_EQ(Parsed("0.02"), Rational(1, 50));
    EXPECT_EQ(Parsed("0.1"), Rational(1, 10));
    EXPECT_EQ(Parsed("5"), Rational(5));
    EXPECT_EQ(Parsed("-1.5"), Rational(-3, 2));
    EXPECT_EQ(Parsed("+0.25"), Rational(1, 4));
    EXPECT_EQ(Parsed(".5"), Rational(1, 2));
    EXPECT_EQ(Parsed("1."), Rational(1));
    EXPECT_EQ(Parsed("0.0500"), Rational(1, 20));
    EXPECT_EQ(Parsed("500"), Rational(500));
    EXPECT_EQ(Parsed("0.000"), Rational());
    EXPECT_EQ(Parsed("  0.05\n"), Rational(1, 20));
}

TEST(RationalTest, ParsesExponents) {
    EXPECT_EQ(Parsed("1e-3"), Rational(1, 1000));
    EXPECT_EQ(Parsed("2.5E+2"), Rational(250));
    EXPECT_EQ(Parsed("1E3"), Rational(1000));
    EXPECT_EQ(Parsed("0.1e19"), Rational(1'000'000'000'000'000'000));
    EXPECT_EQ(Parsed("0e9999"), Rational());
}

TEST(RationalTest, RejectsInvalidText) {
    for (const char* text :
         {"", " ", "abc", "1/0", "1/", "/2", "1.2.3", "1e", "1e+", "0x10", "1/2/3", "1.5/2", "--1", ".", "-", "1 2", "1e2.5", "inf", "nan", "+-5", "1/+-2", "++1"}) {
        EXPECT_FALSE(Rational::Parse(text)) << text;
    }
}

TEST(RationalTest, RejectsNumbersThatDoNotFit) {
    for (const char* text :
         {"99999999999999999999", "1e19", "1e-19", "0.0000000000000000001", "9223372036854775808/1", "-9223372036854775808", "1/-9223372036854775808", "1e99999"}) {
        EXPECT_FALSE(Rational::Parse(text)) << text;
    }
    EXPECT_EQ(Parsed("9223372036854775807"), Rational(kMax));
}

TEST(RationalTest, AddsSubtractsMultipliesAndDividesExactly) {
    EXPECT_EQ(Rational(1, 30) + Rational(1, 10), Rational(2, 15));
    EXPECT_EQ(Rational(1, 2) - Rational(1, 3), Rational(1, 6));
    EXPECT_EQ(Rational(2, 3) * Rational(3, 4), Rational(1, 2));
    EXPECT_EQ(Rational(1, 3) / Rational(1, 6), Rational(2));
    EXPECT_EQ(Rational(1, 3) / Rational(-1, 6), Rational(-2));
    EXPECT_EQ(-Rational(1, 3), Rational(-1, 3));
    EXPECT_EQ(Rational() * Rational(kMax), Rational());
}

TEST(RationalTest, ThirtyStepsOfOneThirtiethAreExactlyOneSecond) {
    Rational time;
    for (int i = 0; i < 30; ++i) {
        time = time + Rational(1, 30);
    }
    EXPECT_EQ(time, Rational(1));
}

// Overflow is detected instead of wrapping around.
TEST(RationalTest, DetectsOverflow) {
    EXPECT_THROW(Rational(kMax) + Rational(1), RationalOverflow);
    EXPECT_THROW(Rational(-kMax) - Rational(1), RationalOverflow);
    EXPECT_THROW(Rational(kMax) * Rational(2), RationalOverflow);
    EXPECT_THROW(Rational(1, kMax) + Rational(1, kMax - 1), RationalOverflow);
    EXPECT_THROW(Rational(1) / Rational(), std::domain_error);
}

TEST(RationalTest, ComparesWithoutOverflow) {
    EXPECT_LT(Rational(1, 3), Rational(1, 2));
    EXPECT_LT(Rational(-1, 2), Rational(1, 3));
    EXPECT_LT(Rational(-1, 2), Rational(-1, 3));
    EXPECT_GT(Rational(2), Rational(3, 2));
    EXPECT_LE(Rational(1, 2), Rational(2, 4));
    EXPECT_GE(Rational(1, 2), Rational(2, 4));
    EXPECT_NE(Rational(1, 2), Rational(1, 3));
    // The cross products of these numbers do not fit into 64 bits.
    EXPECT_LT(Rational(kMax - 2, kMax - 1), Rational(kMax - 1, kMax));
    EXPECT_LT(Rational(kMax - 1, kMax), Rational(kMax, kMax - 1));
    EXPECT_LT(Rational(-kMax, kMax - 1), Rational(-(kMax - 1), kMax));
    EXPECT_FALSE(Rational(kMax - 1, kMax) < Rational(kMax - 1, kMax));
}

// The base clock is the greatest common divisor of all periods.
TEST(RationalTest, GreatestCommonDivisorOfPeriods) {
    EXPECT_EQ(Gcd(Rational(1, 30), Rational(1, 10)), Rational(1, 30));
    EXPECT_EQ(Gcd(Rational(1, 30), Rational(1, 50)), Rational(1, 150));
    EXPECT_EQ(Gcd(Rational(1, 3), Rational(1, 2)), Rational(1, 6));
    EXPECT_EQ(Gcd(Rational(1, 10), Rational(3, 10)), Rational(1, 10));
    EXPECT_EQ(Gcd(Parsed("0.02"), Rational(1, 30)), Rational(1, 150));
    EXPECT_EQ(Gcd(Rational(2), Rational(3)), Rational(1));
}

TEST(RationalTest, GreatestCommonDivisorNeedsPositiveNumbersAndCanOverflow) {
    EXPECT_THROW(Gcd(Rational(), Rational(1)), std::invalid_argument);
    EXPECT_THROW(Gcd(Rational(1), Rational(-1, 2)), std::invalid_argument);
    // Two large coprime denominators: their least common multiple does not fit.
    EXPECT_THROW(Gcd(Rational(1, kMax), Rational(1, kMax - 1)), RationalOverflow);
}

TEST(RationalTest, ConvertsToDouble) {
    EXPECT_DOUBLE_EQ(Rational(1, 4).ToDouble(), 0.25);
    EXPECT_DOUBLE_EQ(Rational(-3, 2).ToDouble(), -1.5);
}

TEST(RationalTest, ConvertsToNanosecondsRoundingToTheNearest) {
    EXPECT_EQ(Rational(1, 30).ToNanoseconds(), 33'333'333);
    EXPECT_EQ(Rational(2, 3).ToNanoseconds(), 666'666'667);
    EXPECT_EQ(Rational(1, 2'000'000'000).ToNanoseconds(), 1);  // half a nanosecond rounds up
    EXPECT_EQ(Rational(-1, 3).ToNanoseconds(), -333'333'333);
    EXPECT_EQ(Rational(5, 2).ToNanoseconds(), 2'500'000'000);
    EXPECT_EQ(Rational(10).ToNanoseconds(), 10'000'000'000);
    // A denominator so large that the exact intermediate product does not fit.
    EXPECT_EQ(Rational(500'000'000'000, 999'999'999'989).ToNanoseconds(), 500'000'000);
    EXPECT_THROW(static_cast<void>(Rational(10'000'000'000).ToNanoseconds()), RationalOverflow);
}

TEST(RationalTest, FormatsAsTextThatParsesBack) {
    EXPECT_EQ(Rational(1, 30).ToString(), "1/30");
    EXPECT_EQ(Rational(5).ToString(), "5");
    EXPECT_EQ(Rational(-3, 4).ToString(), "-3/4");
    for (const Rational& value : {Rational(1, 30), Rational(-7, 3), Rational(kMax), Rational()}) {
        EXPECT_EQ(Parsed(value.ToString()), value);
    }
    std::ostringstream stream;
    stream << Rational(1, 50);
    EXPECT_EQ(stream.str(), "1/50");
    EXPECT_EQ(FormatSeconds(Rational(1, 4)), "0.25 s");
}

}  // namespace
}  // namespace vecosim::cosim
