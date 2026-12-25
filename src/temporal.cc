#include "sqlixx/temporal.h"

#include <format>
#include <utility>

#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "native_values.h"

namespace sqlixx {

// --- Date ---------------------------------------------------------------------------------

Result<Date> Date::FromYmd(std::chrono::year_month_day ymd) {
    if (!ymd.ok()) {
        return detail::MakeLocalError(StatusCode::kOutOfRange, "date", "invalid calendar date");
    }
    // libsqli applies the Informix DATE range.
    sqli_date_t raw{};
    Status valid =
        detail::Check(sqli_date_set(&raw,
                                    static_cast<int32_t>(ymd.year()),
                                    static_cast<int32_t>(static_cast<unsigned>(ymd.month())),
                                    static_cast<int32_t>(static_cast<unsigned>(ymd.day()))),
                      nullptr,
                      "date");
    if (!valid.ok()) return valid.error();
    return Date(ymd);
}

Result<Date> Date::FromYmd(int year, unsigned month, unsigned day) {
    return FromYmd(std::chrono::year{year} / std::chrono::month{month} / std::chrono::day{day});
}

Result<Date> Date::Parse(std::string_view text) {
    sqli_date_t raw{};
    Status parsed = detail::Check(
        sqli_date_parse(&raw, text.data(), text.size(), false), nullptr, "date parse");
    if (!parsed.ok()) return parsed.error();
    return detail::FromNative(raw);
}

std::string Date::ToString() const {
    return std::format("{:04}-{:02}-{:02}",
                       static_cast<int>(ymd_.year()),
                       static_cast<unsigned>(ymd_.month()),
                       static_cast<unsigned>(ymd_.day()));
}

// --- DateTime -----------------------------------------------------------------------------

Result<DateTime> DateTime::FromFields(const TemporalRange& range, const DateTimeFields& fields) {
    DateTime candidate(range, fields);
    // libsqli validates the range and the field values.
    Result<detail::NativeDateTime> native = detail::ToNative(candidate);
    if (!native.ok()) return native.error();
    return detail::FromNative(**native);
}

Result<DateTime> DateTime::Parse(const TemporalRange& range, std::string_view text) {
    Result<detail::NativeDateTime> native = detail::CreateNativeDateTime();
    if (!native.ok()) return native.error();
    const sqli_temporal_range_t raw_range = detail::ToNative(range);
    Status parsed = detail::Check(
        sqli_datetime_parse(native->get(), &raw_range, text.data(), text.size(), false),
        nullptr,
        "datetime parse");
    if (!parsed.ok()) return parsed.error();
    return detail::FromNative(**native);
}

Result<DateTime> DateTime::ParseIso(std::string_view text) {
    Result<detail::NativeDateTime> native = detail::CreateNativeDateTime();
    if (!native.ok()) return native.error();
    Status parsed =
        detail::Check(sqli_datetime_parse_iso(native->get(), text.data(), text.size(), false),
                      nullptr,
                      "datetime parse");
    if (!parsed.ok()) return parsed.error();
    return detail::FromNative(**native);
}

Result<std::string> DateTime::ToString() const {
    Result<detail::NativeDateTime> native = detail::ToNative(*this);
    if (!native.ok()) return native.error();
    const sqli_datetime_t* value = native->get();
    return detail::FormatValue(
        [value](char* buffer, size_t capacity, size_t* required, bool* is_null) {
            return sqli_datetime_format(value, buffer, capacity, required, is_null);
        },
        "datetime format");
}

Result<std::string> DateTime::ToIsoString() const {
    Result<detail::NativeDateTime> native = detail::ToNative(*this);
    if (!native.ok()) return native.error();
    const sqli_datetime_t* value = native->get();
    return detail::FormatValue(
        [value](char* buffer, size_t capacity, size_t* required, bool* is_null) {
            return sqli_datetime_format_iso(value, buffer, capacity, required, is_null);
        },
        "datetime format");
}

// --- Interval -----------------------------------------------------------------------------

Result<Interval> Interval::FromFields(const TemporalRange& range, const IntervalFields& fields) {
    Interval candidate(range, fields);
    Result<detail::NativeInterval> native = detail::ToNative(candidate);
    if (!native.ok()) return native.error();
    return detail::FromNative(**native);
}

Result<Interval> Interval::Parse(const TemporalRange& range, std::string_view text) {
    Result<detail::NativeInterval> native = detail::CreateNativeInterval();
    if (!native.ok()) return native.error();
    const sqli_temporal_range_t raw_range = detail::ToNative(range);
    Status parsed = detail::Check(
        sqli_interval_parse(native->get(), &raw_range, text.data(), text.size(), false),
        nullptr,
        "interval parse");
    if (!parsed.ok()) return parsed.error();
    return detail::FromNative(**native);
}

Result<std::string> Interval::ToString() const {
    Result<detail::NativeInterval> native = detail::ToNative(*this);
    if (!native.ok()) return native.error();
    const sqli_interval_t* value = native->get();
    return detail::FormatValue(
        [value](char* buffer, size_t capacity, size_t* required, bool* is_null) {
            return sqli_interval_format(value, buffer, capacity, required, is_null);
        },
        "interval format");
}

}  // namespace sqlixx
