// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/rational.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <locale>
#include <numeric>
#include <ostream>
#include <sstream>
#include <system_error>

namespace vecosim::cosim {

namespace {

constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;
// 10^18 is the largest power of ten in int64.
constexpr int kMaxDecimalExponent = 18;
// Exponents with more digits are rejected before they overflow an int.
constexpr std::size_t kMaxExponentDigits = 4;

[[noreturn]] void ThrowOverflow() { throw RationalOverflow("The number does not fit into a 64-bit fraction; choose step sizes and times with a common base."); }

// The arithmetic never produces -2^63, so absolute values and negation are always defined.
std::int64_t CheckedAdd(const std::int64_t lhs, const std::int64_t rhs) {
    if ((rhs > 0 && lhs > kMax - rhs) || (rhs < 0 && lhs < -kMax - rhs)) {
        ThrowOverflow();
    }
    return lhs + rhs;
}

std::int64_t CheckedMultiply(const std::int64_t lhs, const std::int64_t rhs) {
    if (lhs == 0 || rhs == 0) {
        return 0;
    }
    const std::int64_t abs_lhs = lhs < 0 ? -lhs : lhs;
    const std::int64_t abs_rhs = rhs < 0 ? -rhs : rhs;
    if (abs_lhs > kMax / abs_rhs) {
        ThrowOverflow();
    }
    return lhs * rhs;
}

std::int64_t PowerOfTen(const int exponent) {
    std::int64_t power = 1;
    for (int i = 0; i < exponent; ++i) {
        power *= 10;
    }
    return power;
}

// Floor division for a positive divisor: quotient and remainder in [0, divisor).
struct FloorDivision {
    std::int64_t quotient = 0;
    std::int64_t remainder = 0;
};

FloorDivision DivideFloor(const std::int64_t dividend, const std::int64_t divisor) {
    FloorDivision result {dividend / divisor, dividend % divisor};
    if (result.remainder < 0) {
        result.remainder += divisor;
        result.quotient -= 1;
    }
    return result;
}

// Three-way comparison of a/b and c/d (b, d > 0) without multiplication, like the Euclidean algorithm: compare the
// integer parts, then the reciprocals of the fractional parts.
int Compare(std::int64_t a, std::int64_t b, std::int64_t c, std::int64_t d) {
    while (true) {
        const FloorDivision lhs = DivideFloor(a, b);
        const FloorDivision rhs = DivideFloor(c, d);
        if (lhs.quotient != rhs.quotient) {
            return lhs.quotient < rhs.quotient ? -1 : 1;
        }
        if (lhs.remainder == 0 || rhs.remainder == 0) {
            if (lhs.remainder == rhs.remainder) {
                return 0;
            }
            return lhs.remainder == 0 ? -1 : 1;
        }
        // r1/b < r2/d  <=>  d/r2 < b/r1
        const std::int64_t next_a = d;
        const std::int64_t next_b = rhs.remainder;
        const std::int64_t next_c = b;
        const std::int64_t next_d = lhs.remainder;
        a = next_a;
        b = next_b;
        c = next_c;
        d = next_d;
    }
}

std::string_view Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::optional<std::int64_t> ParseInteger(std::string_view text) {
    text = Trim(text);
    if (!text.empty() && text.front() == '+') {
        text.remove_prefix(1);
        if (!text.empty() && (text.front() == '+' || text.front() == '-')) {
            return std::nullopt;
        }
    }
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc() || end != text.data() + text.size() || value == kMin) {
        return std::nullopt;
    }
    return value;
}

bool IsDigit(const char character) { return character >= '0' && character <= '9'; }

std::optional<Rational> ParseFraction(const std::string_view text, const std::size_t slash) {
    const auto numerator = ParseInteger(text.substr(0, slash));
    const auto denominator = ParseInteger(text.substr(slash + 1));
    if (!numerator || !denominator || *denominator == 0) {
        return std::nullopt;
    }
    return Rational(*numerator, *denominator);
}

// Decimal number with optional sign, fraction and exponent, converted exactly.
std::optional<Rational> ParseDecimal(std::string_view text) {
    bool negative = false;
    if (!text.empty() && (text.front() == '+' || text.front() == '-')) {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    std::string digits;  // mantissa digits without the point
    int fraction_digits = 0;
    bool point = false;
    std::size_t pos = 0;
    for (; pos < text.size(); ++pos) {
        const char character = text[pos];
        if (IsDigit(character)) {
            digits += character;
            fraction_digits += point ? 1 : 0;
        } else if (character == '.' && !point) {
            point = true;
        } else {
            break;
        }
    }
    if (digits.empty()) {
        return std::nullopt;
    }
    int exponent = 0;
    if (pos < text.size()) {
        if (text[pos] != 'e' && text[pos] != 'E') {
            return std::nullopt;
        }
        std::string_view exponent_text = text.substr(pos + 1);
        bool negative_exponent = false;
        if (!exponent_text.empty() && (exponent_text.front() == '+' || exponent_text.front() == '-')) {
            negative_exponent = exponent_text.front() == '-';
            exponent_text.remove_prefix(1);
        }
        if (exponent_text.empty() || exponent_text.size() > kMaxExponentDigits) {
            return std::nullopt;
        }
        for (const char character : exponent_text) {
            if (!IsDigit(character)) {
                return std::nullopt;
            }
            exponent = exponent * 10 + (character - '0');
        }
        exponent = negative_exponent ? -exponent : exponent;
    }
    // Trailing zeros of the mantissa only shift the exponent ("0.0500" has the same value as "0.05").
    while (digits.size() > 1 && digits.back() == '0') {
        digits.pop_back();
        exponent += 1;
    }
    std::int64_t mantissa = 0;
    try {
        for (const char character : digits) {
            mantissa = CheckedAdd(CheckedMultiply(mantissa, 10), character - '0');
        }
        if (mantissa == 0) {
            return Rational();
        }
        const int scale = exponent - fraction_digits;
        if (scale > kMaxDecimalExponent || scale < -kMaxDecimalExponent) {
            return std::nullopt;
        }
        const std::int64_t signed_mantissa = negative ? -mantissa : mantissa;
        if (scale >= 0) {
            return Rational(CheckedMultiply(signed_mantissa, PowerOfTen(scale)));
        }
        return Rational(signed_mantissa, PowerOfTen(-scale));
    } catch (const RationalOverflow&) {
        return std::nullopt;
    }
}

}  // namespace

Rational::Rational(const std::int64_t integer) : numerator_(integer) {
    if (integer == kMin) {
        ThrowOverflow();
    }
}

Rational::Rational(std::int64_t numerator, std::int64_t denominator) {
    if (denominator == 0) {
        throw std::invalid_argument("The denominator of a rational number must not be zero.");
    }
    if (numerator == kMin || denominator == kMin) {
        ThrowOverflow();
    }
    if (denominator < 0) {
        numerator = -numerator;
        denominator = -denominator;
    }
    const std::int64_t divisor = std::gcd(numerator, denominator);  // > 0, because the denominator is not zero
    numerator_ = numerator / divisor;
    denominator_ = denominator / divisor;
}

std::optional<Rational> Rational::Parse(std::string_view text) {
    text = Trim(text);
    const std::size_t slash = text.find('/');
    if (slash != std::string_view::npos) {
        return ParseFraction(text, slash);
    }
    return ParseDecimal(text);
}

double Rational::ToDouble() const { return static_cast<double>(numerator_) / static_cast<double>(denominator_); }

std::int64_t Rational::ToNanoseconds() const {
    const FloorDivision seconds = DivideFloor(numerator_, denominator_);
    // Fractional part in nanoseconds: remainder * 10^9 / denominator, rounded to the nearest integer, halves up.
    std::int64_t fraction = 0;
    try {
        const Rational exact = Rational(seconds.remainder, denominator_) * Rational(kNanosecondsPerSecond);
        const FloorDivision rounded = DivideFloor(exact.numerator_, exact.denominator_);
        fraction = rounded.quotient + (rounded.remainder >= exact.denominator_ - rounded.remainder ? 1 : 0);
    } catch (const RationalOverflow&) {
        // Only for denominators above about 9.2e9; the double result is then still exact to far below a nanosecond.
        fraction = std::llround(static_cast<double>(seconds.remainder) / static_cast<double>(denominator_) * static_cast<double>(kNanosecondsPerSecond));
    }
    return CheckedAdd(CheckedMultiply(seconds.quotient, kNanosecondsPerSecond), fraction);
}

std::string Rational::ToString() const { return denominator_ == 1 ? std::to_string(numerator_) : std::to_string(numerator_) + "/" + std::to_string(denominator_); }

Rational Rational::operator-() const {
    Rational negated;
    negated.numerator_ = -numerator_;
    negated.denominator_ = denominator_;
    return negated;
}

Rational operator+(const Rational& lhs, const Rational& rhs) {
    // a/b + c/d over the least common denominator lcm(b, d) = b / g * d with g = gcd(b, d)
    const std::int64_t divisor = std::gcd(lhs.denominator_, rhs.denominator_);
    const std::int64_t lhs_factor = rhs.denominator_ / divisor;
    const std::int64_t rhs_factor = lhs.denominator_ / divisor;
    const std::int64_t numerator = CheckedAdd(CheckedMultiply(lhs.numerator_, lhs_factor), CheckedMultiply(rhs.numerator_, rhs_factor));
    return {numerator, CheckedMultiply(lhs.denominator_, lhs_factor)};
}

Rational operator-(const Rational& lhs, const Rational& rhs) { return lhs + (-rhs); }

Rational operator*(const Rational& lhs, const Rational& rhs) {
    if (lhs.numerator_ == 0 || rhs.numerator_ == 0) {
        return {};
    }
    // Cancel crosswise first, so that intermediate products stay as small as possible.
    const std::int64_t divisor_a = std::gcd(lhs.numerator_, rhs.denominator_);
    const std::int64_t divisor_b = std::gcd(rhs.numerator_, lhs.denominator_);
    return {CheckedMultiply(lhs.numerator_ / divisor_a, rhs.numerator_ / divisor_b), CheckedMultiply(lhs.denominator_ / divisor_b, rhs.denominator_ / divisor_a)};
}

Rational operator/(const Rational& lhs, const Rational& rhs) {
    if (rhs.numerator_ == 0) {
        throw std::domain_error("Division of a rational number by zero.");
    }
    return lhs * Rational(rhs.denominator_, rhs.numerator_);
}

bool operator<(const Rational& lhs, const Rational& rhs) { return Compare(lhs.numerator_, lhs.denominator_, rhs.numerator_, rhs.denominator_) < 0; }

Rational Gcd(const Rational& lhs, const Rational& rhs) {
    if (lhs.Numerator() <= 0 || rhs.Numerator() <= 0) {
        throw std::invalid_argument("The greatest common divisor is only defined here for positive numbers.");
    }
    const std::int64_t denominator_divisor = std::gcd(lhs.Denominator(), rhs.Denominator());
    const std::int64_t least_common_multiple = CheckedMultiply(lhs.Denominator() / denominator_divisor, rhs.Denominator());
    return {std::gcd(lhs.Numerator(), rhs.Numerator()), least_common_multiple};
}

std::ostream& operator<<(std::ostream& stream, const Rational& value) { return stream << value.ToString(); }

std::string FormatSeconds(const Rational& seconds) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());  // always a decimal point
    stream << seconds.ToDouble() << " s";
    return stream.str();
}

}  // namespace vecosim::cosim
