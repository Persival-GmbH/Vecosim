// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_COSIM_RATIONAL_H_
#define VECOSIM_COSIM_RATIONAL_H_

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vecosim::cosim {

/**
 * @brief A rational number does not fit into 64-bit numerator and denominator.
 *
 * Thrown by the arithmetic of Rational instead of silently wrapping around.
 */
class RationalOverflow : public std::overflow_error {
   public:
    using std::overflow_error::overflow_error;
};

/**
 * @brief An exact rational number for simulation times, step sizes and rates.
 *
 * Numerator and denominator are 64-bit integers, always reduced, with a positive denominator, so equal values have
 * equal representations. The value -2^63 is never used, so negation cannot overflow. All arithmetic is checked and
 * throws RationalOverflow instead of wrapping around; comparisons never overflow.
 */
class Rational {
   public:
    /// Zero.
    constexpr Rational() = default;

    /**
     * @brief An integer.
     * @param integer The value; must not be -2^63.
     * @throws RationalOverflow for -2^63.
     */
    explicit Rational(std::int64_t integer);

    /**
     * @brief The fraction numerator / denominator, reduced.
     * @param numerator The numerator; must not be -2^63.
     * @param denominator The denominator; must not be 0 or -2^63.
     * @throws std::invalid_argument for a zero denominator.
     * @throws RationalOverflow for -2^63.
     */
    Rational(std::int64_t numerator, std::int64_t denominator);

    /**
     * @brief Parses a number exactly, as written in an SSD or a modelDescription.xml.
     *
     * Accepted forms, with optional surrounding white space:
     * - a fraction of two integers, "1/30" or "-3/4" (the denominator must not be 0);
     * - an integer or decimal number with an optional exponent, "5", "0.02", "-1.5", "1e-3", "2.5E+2".
     *
     * Decimal numbers are converted exactly: "0.02" is 1/50, "0.1" is 1/10.
     *
     * @param text The text.
     * @return The number, or no value if the text has another form or does not fit into 64-bit integers.
     */
    static std::optional<Rational> Parse(std::string_view text);

    /// @return The numerator; its sign is the sign of the number.
    [[nodiscard]] constexpr std::int64_t Numerator() const { return numerator_; }

    /// @return The denominator, always positive.
    [[nodiscard]] constexpr std::int64_t Denominator() const { return denominator_; }

    /// @return Whether the number is an integer (denominator 1).
    [[nodiscard]] constexpr bool IsInteger() const { return denominator_ == 1; }

    /// @return The nearest double, e.g. for FMI calls, which take times as double.
    [[nodiscard]] double ToDouble() const;

    /**
     * @brief Converts a time in seconds into integer nanoseconds, e.g. for OSI timestamps or wall-clock durations.
     * @return The time in nanoseconds, rounded to the nearest nanosecond (halves are rounded up).
     * @throws RationalOverflow if the result does not fit into 64 bits (about 292 years).
     */
    [[nodiscard]] std::int64_t ToNanoseconds() const;

    /// @return "n/d", or "n" for an integer; Parse() reads it back.
    [[nodiscard]] std::string ToString() const;

    /// @return The negated number.
    Rational operator-() const;

    /// @throws RationalOverflow if the exact result does not fit.
    friend Rational operator+(const Rational& lhs, const Rational& rhs);

    /// @throws RationalOverflow if the exact result does not fit.
    friend Rational operator-(const Rational& lhs, const Rational& rhs);

    /// @throws RationalOverflow if the exact result does not fit.
    friend Rational operator*(const Rational& lhs, const Rational& rhs);

    /**
     * @throws std::domain_error for a division by zero.
     * @throws RationalOverflow if the exact result does not fit.
     */
    friend Rational operator/(const Rational& lhs, const Rational& rhs);

    /// Exact equality.
    friend constexpr bool operator==(const Rational& lhs, const Rational& rhs) { return lhs.numerator_ == rhs.numerator_ && lhs.denominator_ == rhs.denominator_; }

    /// Exact inequality.
    friend constexpr bool operator!=(const Rational& lhs, const Rational& rhs) { return !(lhs == rhs); }

    /// Exact ordering; never overflows.
    friend bool operator<(const Rational& lhs, const Rational& rhs);

    /// Exact ordering; never overflows.
    friend bool operator>(const Rational& lhs, const Rational& rhs) { return rhs < lhs; }

    /// Exact ordering; never overflows.
    friend bool operator<=(const Rational& lhs, const Rational& rhs) { return !(rhs < lhs); }

    /// Exact ordering; never overflows.
    friend bool operator>=(const Rational& lhs, const Rational& rhs) { return !(lhs < rhs); }

   private:
    std::int64_t numerator_ = 0;
    std::int64_t denominator_ = 1;
};

/**
 * @brief Greatest common divisor of two positive rationals: the largest rational of which both are integer multiples.
 *
 * Used for the base clock: gcd(1/30, 1/10) = 1/30, gcd(1/30, 1/50) = 1/150, gcd(1/3, 1/2) = 1/6.
 *
 * @param lhs A positive number.
 * @param rhs A positive number.
 * @return gcd(lhs.Numerator(), rhs.Numerator()) / lcm(lhs.Denominator(), rhs.Denominator()).
 * @throws std::invalid_argument if a number is not positive.
 * @throws RationalOverflow if the least common multiple of the denominators does not fit.
 */
Rational Gcd(const Rational& lhs, const Rational& rhs);

/**
 * @brief Writes the number as Rational::ToString() does (for test output).
 * @param stream The stream.
 * @param value The number.
 * @return The stream.
 */
std::ostream& operator<<(std::ostream& stream, const Rational& value);

/**
 * @brief Formats a time in seconds for messages, e.g. "0.0333333 s".
 * @param seconds The time.
 * @return The decimal value with six significant digits and the unit, always with a decimal point.
 */
std::string FormatSeconds(const Rational& seconds);

}  // namespace vecosim::cosim

#endif  // VECOSIM_COSIM_RATIONAL_H_
