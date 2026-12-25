#include "native_values.h"

#include <chrono>
#include <utility>
#include <vector>

#include "internal.h"

namespace sqlixx::detail {

namespace {

Error NullValue(std::string_view operation) {
    return MakeLocalError(StatusCode::kNullValue, operation, "value is NULL");
}

}  // namespace

// --- Creation -----------------------------------------------------------------------------

Result<NativeDecimal> CreateNativeDecimal() {
    sqli_decimal_t* raw = nullptr;
    Status status = Check(sqli_decimal_create(&raw), nullptr, "decimal create");
    if (!status.ok()) return status.error();
    return NativeDecimal(raw);
}

Result<NativeDateTime> CreateNativeDateTime() {
    sqli_datetime_t* raw = nullptr;
    Status status = Check(sqli_datetime_create(&raw), nullptr, "datetime create");
    if (!status.ok()) return status.error();
    return NativeDateTime(raw);
}

Result<NativeInterval> CreateNativeInterval() {
    sqli_interval_t* raw = nullptr;
    Status status = Check(sqli_interval_create(&raw), nullptr, "interval create");
    if (!status.ok()) return status.error();
    return NativeInterval(raw);
}

// --- Ranges -------------------------------------------------------------------------------

sqli_temporal_range_t ToNative(const TemporalRange& range) noexcept {
    sqli_temporal_range_t raw{};
    raw.first = static_cast<sqli_temporal_field_t>(range.first);
    raw.last = static_cast<sqli_temporal_field_t>(range.last);
    raw.fractional_digits = range.fractional_digits;
    return raw;
}

TemporalRange FromNative(const sqli_temporal_range_t& range) noexcept {
    return {static_cast<TemporalField>(range.first),
            static_cast<TemporalField>(range.last),
            range.fractional_digits};
}

// --- Decimal ------------------------------------------------------------------------------

Result<NativeDecimal> ToNative(const Decimal& value) {
    Result<NativeDecimal> native = CreateNativeDecimal();
    if (!native.ok()) return native.error();
    sqli_decimal_parts_t parts{};
    parts.limbs = value.limbs().data();
    parts.limb_count = value.limbs().size();
    parts.scale = value.scale();
    parts.negative = value.negative();
    parts.is_null = false;
    Status status = Check(sqli_decimal_set_parts(native->get(), &parts), nullptr, "decimal set");
    if (!status.ok()) return status.error();
    return native;
}

Result<Decimal> FromNative(const sqli_decimal_t& value) {
    sqli_decimal_parts_t parts{};
    Status status = Check(sqli_decimal_get_parts(&value, &parts), nullptr, "decimal parts");
    if (!status.ok()) return status.error();
    if (parts.is_null) return NullValue("decimal");
    std::vector<std::uint32_t> limbs;
    if (parts.limbs != nullptr) limbs.assign(parts.limbs, parts.limbs + parts.limb_count);
    return DecimalAccess::Make(std::move(limbs), parts.scale, parts.negative);
}

// --- DateTime -----------------------------------------------------------------------------

Result<NativeDateTime> ToNative(const DateTime& value) {
    Result<NativeDateTime> native = CreateNativeDateTime();
    if (!native.ok()) return native.error();
    const DateTimeFields& fields = value.fields();
    sqli_datetime_parts_t parts{};
    parts.range = ToNative(value.range());
    parts.year = fields.year;
    parts.month = fields.month;
    parts.day = fields.day;
    parts.hour = fields.hour;
    parts.minute = fields.minute;
    parts.second = fields.second;
    parts.nanosecond = fields.nanosecond;
    parts.is_null = false;
    Status status = Check(sqli_datetime_set_parts(native->get(), &parts), nullptr, "datetime set");
    if (!status.ok()) return status.error();
    return native;
}

Result<DateTime> FromNative(const sqli_datetime_t& value) {
    sqli_datetime_parts_t parts{};
    Status status = Check(sqli_datetime_get_parts(&value, &parts), nullptr, "datetime parts");
    if (!status.ok()) return status.error();
    if (parts.is_null) return NullValue("datetime");
    DateTimeFields fields;
    fields.year = parts.year;
    fields.month = parts.month;
    fields.day = parts.day;
    fields.hour = parts.hour;
    fields.minute = parts.minute;
    fields.second = parts.second;
    fields.nanosecond = parts.nanosecond;
    return TemporalAccess::MakeDateTime(FromNative(parts.range), fields);
}

// --- Interval -----------------------------------------------------------------------------

Result<NativeInterval> ToNative(const Interval& value) {
    Result<NativeInterval> native = CreateNativeInterval();
    if (!native.ok()) return native.error();
    const IntervalFields& fields = value.fields();
    sqli_interval_parts_t parts{};
    parts.range = ToNative(value.range());
    parts.years = fields.years;
    parts.months = fields.months;
    parts.days = fields.days;
    parts.hours = fields.hours;
    parts.minutes = fields.minutes;
    parts.seconds = fields.seconds;
    parts.nanosecond = fields.nanosecond;
    parts.negative = fields.negative;
    parts.is_null = false;
    Status status = Check(sqli_interval_set_parts(native->get(), &parts), nullptr, "interval set");
    if (!status.ok()) return status.error();
    return native;
}

Result<Interval> FromNative(const sqli_interval_t& value) {
    sqli_interval_parts_t parts{};
    Status status = Check(sqli_interval_get_parts(&value, &parts), nullptr, "interval parts");
    if (!status.ok()) return status.error();
    if (parts.is_null) return NullValue("interval");
    IntervalFields fields;
    fields.years = parts.years;
    fields.months = parts.months;
    fields.days = parts.days;
    fields.hours = parts.hours;
    fields.minutes = parts.minutes;
    fields.seconds = parts.seconds;
    fields.nanosecond = parts.nanosecond;
    fields.negative = parts.negative;
    return TemporalAccess::MakeInterval(FromNative(parts.range), fields);
}

// --- Date ---------------------------------------------------------------------------------

sqli_date_t ToNative(const Date& value) noexcept {
    const std::chrono::year_month_day ymd = value.ymd();
    sqli_date_t raw{};
    raw.year = static_cast<int32_t>(ymd.year());
    raw.month = static_cast<uint8_t>(static_cast<unsigned>(ymd.month()));
    raw.day = static_cast<uint8_t>(static_cast<unsigned>(ymd.day()));
    raw.is_null = false;
    return raw;
}

Result<Date> FromNative(const sqli_date_t& value) {
    if (value.is_null) return NullValue("date");
    return Date::FromYmd(value.year, value.month, value.day);
}

// --- Timestamp ----------------------------------------------------------------------------

sqli_timestamp_t ToNative(Timestamp value) noexcept {
    using std::chrono::days;
    using std::chrono::floor;
    const std::chrono::sys_days day = floor<days>(value);
    const std::chrono::year_month_day ymd{day};
    const std::chrono::hh_mm_ss time_of_day{value - day};
    sqli_timestamp_t raw{};
    raw.is_null = false;
    raw.year = static_cast<int>(ymd.year());
    raw.month = static_cast<int>(static_cast<unsigned>(ymd.month()));
    raw.day = static_cast<int>(static_cast<unsigned>(ymd.day()));
    raw.hour = static_cast<int>(time_of_day.hours().count());
    raw.minute = static_cast<int>(time_of_day.minutes().count());
    raw.second = static_cast<int>(time_of_day.seconds().count());
    raw.microsecond = static_cast<int>(time_of_day.subseconds().count());
    return raw;
}

Result<Timestamp> FromNative(const sqli_timestamp_t& value) {
    if (value.is_null) return NullValue("timestamp");
    const std::chrono::year_month_day ymd{std::chrono::year{value.year},
                                          std::chrono::month{static_cast<unsigned>(value.month)},
                                          std::chrono::day{static_cast<unsigned>(value.day)}};
    if (!ymd.ok()) {
        return MakeLocalError(StatusCode::kOutOfRange, "timestamp", "invalid calendar date");
    }
    return std::chrono::sys_days{ymd} + std::chrono::hours{value.hour} +
           std::chrono::minutes{value.minute} + std::chrono::seconds{value.second} +
           std::chrono::microseconds{value.microsecond};
}

}  // namespace sqlixx::detail
