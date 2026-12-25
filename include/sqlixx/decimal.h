// Exact DECIMAL / NUMERIC / MONEY values.
#ifndef SQLIXX_DECIMAL_H_
#define SQLIXX_DECIMAL_H_

#include <compare>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sqlixx/result.h"

namespace sqlixx {

// Precision and scale of a decimal parameter as sent to the server.
struct DecimalTarget {
    static constexpr std::uint8_t kMaxPrecision = 32;

    std::uint8_t precision = kMaxPrecision;  // 1..32
    std::uint8_t scale = 0;                  // 0..precision, ignored with floating_scale
    bool floating_scale = true;

    [[nodiscard]] static DecimalTarget Fixed(std::uint8_t precision, std::uint8_t scale) {
        return {precision, scale, false};
    }
    [[nodiscard]] static DecimalTarget Floating(std::uint8_t precision = kMaxPrecision) {
        return {precision, 0, true};
    }
};

// An exact decimal number: (negative ? -1 : 1) * coefficient * 10^-scale. The coefficient is
// held in base-10^9 limbs, least significant first. A plain, copyable value; SQL NULL is
// represented as std::optional<Decimal> at the API boundary.
//
// Equality compares the representation (1.0 and 1.00 differ); Compare() compares numerically.
class Decimal {
 public:
    static constexpr std::uint32_t kLimbBase = 1000000000u;

    // Zero with scale 0.
    Decimal() = default;

    // "123.4500", "-1e-3", ...
    [[nodiscard]] static Result<Decimal> Parse(std::string_view text);
    // coefficient * 10^-scale, e.g. FromInt(12345, 2) is 123.45.
    [[nodiscard]] static Result<Decimal> FromInt(std::int64_t coefficient, std::int32_t scale = 0);
    // Validates that every limb is below kLimbBase.
    [[nodiscard]] static Result<Decimal> FromLimbs(std::vector<std::uint32_t> limbs,
                                                   std::int32_t scale,
                                                   bool negative);

    [[nodiscard]] const std::vector<std::uint32_t>& limbs() const noexcept { return limbs_; }
    [[nodiscard]] std::int32_t scale() const noexcept { return scale_; }
    [[nodiscard]] bool negative() const noexcept { return negative_; }

    [[nodiscard]] Result<std::string> ToString() const;
    // Exact integral value; kInexact for fractions, kOutOfRange on overflow.
    [[nodiscard]] Result<std::int64_t> ToInt() const;
    // The same number with another scale; kInexact if digits would be lost.
    [[nodiscard]] Result<Decimal> Rescaled(std::int32_t scale) const;
    // Numeric comparison: 1.0 is equivalent to 1.00.
    [[nodiscard]] Result<std::weak_ordering> Compare(const Decimal& other) const;

    friend bool operator==(const Decimal&, const Decimal&) = default;

 private:
    Decimal(std::vector<std::uint32_t> limbs, std::int32_t scale, bool negative)
        : limbs_(std::move(limbs)), scale_(scale), negative_(negative) {}

    std::vector<std::uint32_t> limbs_;
    std::int32_t scale_ = 0;
    bool negative_ = false;

    friend class DecimalAccess;
};

}  // namespace sqlixx

#endif  // SQLIXX_DECIMAL_H_
