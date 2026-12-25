// Exact DECIMAL / NUMERIC / MONEY values.
#pragma once

#include <compare>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct sqli_decimal;

namespace sqlixx {

// Semantic decomposition: value = (negative ? -1 : 1) * coefficient * 10^-scale, where the
// coefficient is stored in base-10^9 limbs, least significant first.
struct DecimalParts {
    std::vector<std::uint32_t> limbs;
    std::int32_t scale = 0;
    bool negative = false;
    bool is_null = false;
};

// Precision and scale of a decimal parameter as sent to the server.
struct DecimalTarget {
    std::uint8_t precision = 32;  // 1..32
    std::uint8_t scale = 0;       // 0..precision, ignored with floating_scale
    bool floating_scale = false;

    static DecimalTarget Fixed(std::uint8_t precision, std::uint8_t scale) {
        return {precision, scale, false};
    }
    static DecimalTarget Floating(std::uint8_t precision = 32) { return {precision, 0, true}; }
};

// An owned, copyable decimal. A default constructed Decimal is SQL NULL.
class Decimal {
 public:
    static constexpr std::uint32_t kLimbBase = 1000000000u;

    Decimal();
    Decimal(const Decimal& other);
    Decimal(Decimal&& other) noexcept;
    Decimal& operator=(const Decimal& other);
    Decimal& operator=(Decimal&& other) noexcept;
    ~Decimal();

    // "123.4500", "-1e-3" ... Throws Error(kInvalidArgument) on malformed text.
    static Decimal Parse(std::string_view text);
    // coefficient * 10^-scale, e.g. FromInt(12345, 2) == 123.45.
    static Decimal FromInt(std::int64_t coefficient, std::int32_t scale = 0);
    static Decimal FromParts(const DecimalParts& parts);
    static Decimal Null() { return {}; }

    bool is_null() const;
    void SetNull();

    std::string ToString() const;  // "NULL" text is never produced; throws for NULL.
    // Exact integral value; Error(kInexact) for fractions, kOutOfRange on overflow.
    std::int64_t ToInt() const;
    DecimalParts Parts() const;
    // Changes the scale without losing digits; Error(kInexact) otherwise.
    void Rescale(std::int32_t scale);

    // Numeric comparison (1.0 == 1.00). Comparing a NULL value throws.
    std::weak_ordering Compare(const Decimal& other) const;
    friend bool operator==(const Decimal& a, const Decimal& b) { return a.Compare(b) == 0; }
    friend std::weak_ordering operator<=>(const Decimal& a, const Decimal& b) {
        return a.Compare(b);
    }

    sqli_decimal* native() noexcept { return value_; }
    const sqli_decimal* native() const noexcept { return value_; }

 private:
    sqli_decimal* value_;  // OWNERSHIP: owned, never null except after move.
};

}  // namespace sqlixx
