#include "sqlixx/decimal.h"

#include <utility>

#include <libsqli/sqli_decimal.h>

#include "internal.h"
#include "native_values.h"

namespace sqlixx {

Result<Decimal> Decimal::Parse(std::string_view text) {
    Result<detail::NativeDecimal> native = detail::CreateNativeDecimal();
    if (!native.ok()) return native.error();
    Status parsed =
        detail::Check(sqli_decimal_parse(native->get(), text.data(), text.size(), false),
                      nullptr,
                      "decimal parse");
    if (!parsed.ok()) return parsed.error();
    return detail::FromNative(**native);
}

Result<Decimal> Decimal::FromInt(std::int64_t coefficient, std::int32_t scale) {
    Result<detail::NativeDecimal> native = detail::CreateNativeDecimal();
    if (!native.ok()) return native.error();
    Status set = detail::Check(
        sqli_decimal_set_i64(native->get(), coefficient, scale), nullptr, "decimal from int");
    if (!set.ok()) return set.error();
    return detail::FromNative(**native);
}

Result<Decimal> Decimal::FromLimbs(std::vector<std::uint32_t> limbs,
                                   std::int32_t scale,
                                   bool negative) {
    for (std::uint32_t limb : limbs) {
        if (limb >= kLimbBase) {
            return detail::MakeLocalError(
                StatusCode::kInvalidArgument, "decimal from limbs", "limb exceeds the base 10^9");
        }
    }
    Decimal candidate(std::move(limbs), scale, negative);
    // Round trip through libsqli to apply its validation and normalization.
    Result<detail::NativeDecimal> native = detail::ToNative(candidate);
    if (!native.ok()) return native.error();
    return detail::FromNative(**native);
}

Result<std::string> Decimal::ToString() const {
    Result<detail::NativeDecimal> native = detail::ToNative(*this);
    if (!native.ok()) return native.error();
    const sqli_decimal_t* value = native->get();
    return detail::FormatValue(
        [value](char* buffer, size_t capacity, size_t* required, bool* is_null) {
            return sqli_decimal_format(value, buffer, capacity, required, is_null);
        },
        "decimal format");
}

Result<std::int64_t> Decimal::ToInt() const {
    Result<detail::NativeDecimal> native = detail::ToNative(*this);
    if (!native.ok()) return native.error();
    std::int64_t out = 0;
    Status converted =
        detail::Check(sqli_decimal_to_i64(native->get(), &out), nullptr, "decimal to int");
    if (!converted.ok()) return converted.error();
    return out;
}

Result<Decimal> Decimal::Rescaled(std::int32_t scale) const {
    Result<detail::NativeDecimal> native = detail::ToNative(*this);
    if (!native.ok()) return native.error();
    Status rescaled =
        detail::Check(sqli_decimal_rescale_exact(native->get(), scale), nullptr, "decimal rescale");
    if (!rescaled.ok()) return rescaled.error();
    return detail::FromNative(**native);
}

Result<std::weak_ordering> Decimal::Compare(const Decimal& other) const {
    Result<detail::NativeDecimal> left = detail::ToNative(*this);
    if (!left.ok()) return left.error();
    Result<detail::NativeDecimal> right = detail::ToNative(other);
    if (!right.ok()) return right.error();
    int order = 0;
    Status compared = detail::Check(
        sqli_decimal_compare(left->get(), right->get(), &order), nullptr, "decimal compare");
    if (!compared.ok()) return compared.error();
    if (order < 0) return std::weak_ordering::less;
    if (order > 0) return std::weak_ordering::greater;
    return std::weak_ordering::equivalent;
}

}  // namespace sqlixx
