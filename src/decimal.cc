#include "sqlixx/decimal.h"

#include <utility>

#include <libsqli/sqli_decimal.h>

#include "internal.h"

namespace sqlixx {

namespace {

sqli_decimal_t* Create() {
    sqli_decimal_t* value = nullptr;
    detail::Check(sqli_decimal_create(&value), nullptr, "decimal create");
    return value;
}

sqli_decimal_t* Valid(sqli_decimal_t* value) {
    if (value == nullptr) throw Error(Status::kInvalidState, "decimal: moved-from value");
    return value;
}

}  // namespace

Decimal::Decimal() : value_(Create()) {}

Decimal::Decimal(const Decimal& other) : value_(Create()) {
    sqli_status status = sqli_decimal_copy(value_, Valid(other.value_));
    if (status != SQLI_OK) {
        sqli_decimal_destroy(value_);
        detail::Throw(status, nullptr, "decimal copy");
    }
}

Decimal::Decimal(Decimal&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}

Decimal& Decimal::operator=(const Decimal& other) {
    if (this != &other) {
        Decimal copy(other);
        std::swap(value_, copy.value_);
    }
    return *this;
}

Decimal& Decimal::operator=(Decimal&& other) noexcept {
    std::swap(value_, other.value_);
    return *this;
}

Decimal::~Decimal() {
    sqli_decimal_destroy(value_);
}

Decimal Decimal::Parse(std::string_view text) {
    Decimal value;
    detail::Check(sqli_decimal_parse(value.value_, text.data(), text.size(), false),
                  nullptr,
                  "decimal parse");
    return value;
}

Decimal Decimal::FromInt(std::int64_t coefficient, std::int32_t scale) {
    Decimal value;
    detail::Check(sqli_decimal_set_i64(value.value_, coefficient, scale), nullptr, "decimal set");
    return value;
}

Decimal Decimal::FromParts(const DecimalParts& parts) {
    Decimal value;
    sqli_decimal_parts_t raw{};
    raw.limbs = parts.limbs.data();
    raw.limb_count = parts.limbs.size();
    raw.scale = parts.scale;
    raw.negative = parts.negative;
    raw.is_null = parts.is_null;
    detail::Check(sqli_decimal_set_parts(value.value_, &raw), nullptr, "decimal set parts");
    return value;
}

bool Decimal::is_null() const {
    bool null = true;
    detail::Check(sqli_decimal_is_null(Valid(value_), &null), nullptr, "decimal is_null");
    return null;
}

void Decimal::SetNull() {
    detail::Check(sqli_decimal_set_null(Valid(value_)), nullptr, "decimal set null");
}

std::string Decimal::ToString() const {
    std::string text;
    const sqli_decimal_t* value = Valid(value_);
    bool present = detail::FormatText(
        [value](char* buffer, size_t capacity, size_t* required, bool* null) {
            return sqli_decimal_format(value, buffer, capacity, required, null);
        },
        text,
        nullptr,
        "decimal format");
    if (!present) throw Error(Status::kNullValue, "decimal format: value is NULL");
    return text;
}

std::int64_t Decimal::ToInt() const {
    std::int64_t out = 0;
    detail::Check(sqli_decimal_to_i64(Valid(value_), &out), nullptr, "decimal to int");
    return out;
}

DecimalParts Decimal::Parts() const {
    sqli_decimal_parts_t raw{};
    detail::Check(sqli_decimal_get_parts(Valid(value_), &raw), nullptr, "decimal parts");
    DecimalParts parts;
    if (raw.limbs != nullptr) parts.limbs.assign(raw.limbs, raw.limbs + raw.limb_count);
    parts.scale = raw.scale;
    parts.negative = raw.negative;
    parts.is_null = raw.is_null;
    return parts;
}

void Decimal::Rescale(std::int32_t scale) {
    detail::Check(sqli_decimal_rescale_exact(Valid(value_), scale), nullptr, "decimal rescale");
}

std::weak_ordering Decimal::Compare(const Decimal& other) const {
    int result = 0;
    detail::Check(sqli_decimal_compare(Valid(value_), Valid(other.value_), &result),
                  nullptr,
                  "decimal compare");
    if (result < 0) return std::weak_ordering::less;
    if (result > 0) return std::weak_ordering::greater;
    return std::weak_ordering::equivalent;
}

}  // namespace sqlixx
