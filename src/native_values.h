// Conversions between the sqlixx value types and libsqli value objects (not installed).
#ifndef SQLIXX_SRC_NATIVE_VALUES_H_
#define SQLIXX_SRC_NATIVE_VALUES_H_

#include <memory>

#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_temporal.h>

#include "sqlixx/decimal.h"
#include "sqlixx/result.h"
#include "sqlixx/temporal.h"

namespace sqlixx::detail {

struct NativeDecimalDeleter {
    void operator()(sqli_decimal_t* value) const noexcept { sqli_decimal_destroy(value); }
};
struct NativeDateTimeDeleter {
    void operator()(sqli_datetime_t* value) const noexcept { sqli_datetime_destroy(value); }
};
struct NativeIntervalDeleter {
    void operator()(sqli_interval_t* value) const noexcept { sqli_interval_destroy(value); }
};

using NativeDecimal = std::unique_ptr<sqli_decimal_t, NativeDecimalDeleter>;
using NativeDateTime = std::unique_ptr<sqli_datetime_t, NativeDateTimeDeleter>;
using NativeInterval = std::unique_ptr<sqli_interval_t, NativeIntervalDeleter>;

// New SQL NULL values.
[[nodiscard]] Result<NativeDecimal> CreateNativeDecimal();
[[nodiscard]] Result<NativeDateTime> CreateNativeDateTime();
[[nodiscard]] Result<NativeInterval> CreateNativeInterval();

[[nodiscard]] Result<NativeDecimal> ToNative(const Decimal& value);
[[nodiscard]] Result<NativeDateTime> ToNative(const DateTime& value);
[[nodiscard]] Result<NativeInterval> ToNative(const Interval& value);
[[nodiscard]] sqli_date_t ToNative(const Date& value) noexcept;
[[nodiscard]] sqli_timestamp_t ToNative(Timestamp value) noexcept;
[[nodiscard]] sqli_temporal_range_t ToNative(const TemporalRange& range) noexcept;

// The value of a non-NULL native object; kNullValue for SQL NULL.
[[nodiscard]] Result<Decimal> FromNative(const sqli_decimal_t& value);
[[nodiscard]] Result<DateTime> FromNative(const sqli_datetime_t& value);
[[nodiscard]] Result<Interval> FromNative(const sqli_interval_t& value);
[[nodiscard]] Result<Date> FromNative(const sqli_date_t& value);
[[nodiscard]] Result<Timestamp> FromNative(const sqli_timestamp_t& value);
[[nodiscard]] TemporalRange FromNative(const sqli_temporal_range_t& range) noexcept;

}  // namespace sqlixx::detail

namespace sqlixx {

// Grants the conversions access to the private constructors of the value types.
class DecimalAccess {
 public:
    [[nodiscard]] static Decimal Make(std::vector<std::uint32_t> limbs,
                                      std::int32_t scale,
                                      bool negative) {
        return Decimal(std::move(limbs), scale, negative);
    }
};

class TemporalAccess {
 public:
    [[nodiscard]] static DateTime MakeDateTime(const TemporalRange& range,
                                               const DateTimeFields& fields) {
        return DateTime(range, fields);
    }
    [[nodiscard]] static Interval MakeInterval(const TemporalRange& range,
                                               const IntervalFields& fields) {
        return Interval(range, fields);
    }
};

}  // namespace sqlixx

#endif  // SQLIXX_SRC_NATIVE_VALUES_H_
