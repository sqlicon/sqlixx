#include "sqlixx/temporal.h"

#include <utility>

#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "temporal_internal.h"

namespace sqlixx {

namespace {

template <class T>
T* Valid(T* value, const char* what) {
    if (value == nullptr)
        throw Error(Status::kInvalidState, std::string(what) + ": moved-from value");
    return value;
}

}  // namespace

// --- Date ---------------------------------------------------------------------------------

Date::Date(int year, unsigned month, unsigned day) : year_(year), month_(month), day_(day) {
    sqli_date_t raw{};
    if (month > 12 || day > 31) {
        throw Error(Status::kOutOfRange, "date: invalid calendar date");
    }
    detail::Check(sqli_date_set(&raw, year, static_cast<int32_t>(month), static_cast<int32_t>(day)),
                  nullptr,
                  "date");
}

Date::Date(std::chrono::year_month_day ymd)
    : Date(static_cast<int>(ymd.year()),
           static_cast<unsigned>(ymd.month()),
           static_cast<unsigned>(ymd.day())) {}

Date Date::Parse(std::string_view text) {
    sqli_date_t raw{};
    detail::Check(sqli_date_parse(&raw, text.data(), text.size(), false), nullptr, "date parse");
    return Date(raw.year, raw.month, raw.day);
}

std::string Date::ToString() const {
    sqli_date_t raw = detail::ToNative(*this);
    std::string text;
    detail::FormatText(
        [&raw](char* buffer, size_t capacity, size_t* required, bool* null) {
            return sqli_date_format(&raw, buffer, capacity, required, null);
        },
        text,
        nullptr,
        "date format");
    return text;
}

// --- DateTime -----------------------------------------------------------------------------

namespace {

sqli_datetime_t* CreateDateTime() {
    sqli_datetime_t* value = nullptr;
    detail::Check(sqli_datetime_create(&value), nullptr, "datetime create");
    return value;
}

sqli_interval_t* CreateInterval() {
    sqli_interval_t* value = nullptr;
    detail::Check(sqli_interval_create(&value), nullptr, "interval create");
    return value;
}

}  // namespace

DateTime::DateTime() : value_(CreateDateTime()) {}

DateTime::DateTime(const DateTime& other) : value_(CreateDateTime()) {
    sqli_status status = sqli_datetime_copy(value_, Valid(other.value_, "datetime"));
    if (status != SQLI_OK) {
        sqli_datetime_destroy(value_);
        detail::Throw(status, nullptr, "datetime copy");
    }
}

DateTime::DateTime(DateTime&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}

DateTime& DateTime::operator=(const DateTime& other) {
    if (this != &other) {
        DateTime copy(other);
        std::swap(value_, copy.value_);
    }
    return *this;
}

DateTime& DateTime::operator=(DateTime&& other) noexcept {
    std::swap(value_, other.value_);
    return *this;
}

DateTime::~DateTime() {
    sqli_datetime_destroy(value_);
}

DateTime DateTime::FromParts(const DateTimeParts& parts) {
    DateTime value;
    sqli_datetime_parts_t raw{};
    raw.range = detail::ToNative(parts.range);
    raw.year = parts.year;
    raw.month = parts.month;
    raw.day = parts.day;
    raw.hour = parts.hour;
    raw.minute = parts.minute;
    raw.second = parts.second;
    raw.nanosecond = parts.nanosecond;
    raw.is_null = parts.is_null;
    detail::Check(sqli_datetime_set_parts(value.value_, &raw), nullptr, "datetime set parts");
    return value;
}

DateTime DateTime::Parse(const TemporalRange& range, std::string_view text) {
    DateTime value;
    sqli_temporal_range_t raw = detail::ToNative(range);
    detail::Check(sqli_datetime_parse(value.value_, &raw, text.data(), text.size(), false),
                  nullptr,
                  "datetime parse");
    return value;
}

DateTime DateTime::ParseIso(std::string_view text) {
    DateTime value;
    detail::Check(sqli_datetime_parse_iso(value.value_, text.data(), text.size(), false),
                  nullptr,
                  "datetime parse");
    return value;
}

bool DateTime::is_null() const {
    bool null = true;
    detail::Check(
        sqli_datetime_is_null(Valid(value_, "datetime"), &null), nullptr, "datetime is_null");
    return null;
}

void DateTime::SetNull() {
    detail::Check(sqli_datetime_set_null(Valid(value_, "datetime")), nullptr, "datetime set null");
}

DateTimeParts DateTime::Parts() const {
    sqli_datetime_parts_t raw{};
    detail::Check(
        sqli_datetime_get_parts(Valid(value_, "datetime"), &raw), nullptr, "datetime parts");
    DateTimeParts parts;
    parts.range = detail::FromNative(raw.range);
    parts.year = raw.year;
    parts.month = raw.month;
    parts.day = raw.day;
    parts.hour = raw.hour;
    parts.minute = raw.minute;
    parts.second = raw.second;
    parts.nanosecond = raw.nanosecond;
    parts.is_null = raw.is_null;
    return parts;
}

std::string DateTime::ToString() const {
    const sqli_datetime_t* value = Valid(value_, "datetime");
    std::string text;
    if (!detail::FormatText(
            [value](char* buffer, size_t capacity, size_t* required, bool* null) {
                return sqli_datetime_format(value, buffer, capacity, required, null);
            },
            text,
            nullptr,
            "datetime format")) {
        throw Error(Status::kNullValue, "datetime format: value is NULL");
    }
    return text;
}

std::string DateTime::ToIsoString() const {
    const sqli_datetime_t* value = Valid(value_, "datetime");
    std::string text;
    if (!detail::FormatText(
            [value](char* buffer, size_t capacity, size_t* required, bool* null) {
                return sqli_datetime_format_iso(value, buffer, capacity, required, null);
            },
            text,
            nullptr,
            "datetime format")) {
        throw Error(Status::kNullValue, "datetime format: value is NULL");
    }
    return text;
}

// --- Interval -----------------------------------------------------------------------------

Interval::Interval() : value_(CreateInterval()) {}

Interval::Interval(const Interval& other) : value_(CreateInterval()) {
    sqli_status status = sqli_interval_copy(value_, Valid(other.value_, "interval"));
    if (status != SQLI_OK) {
        sqli_interval_destroy(value_);
        detail::Throw(status, nullptr, "interval copy");
    }
}

Interval::Interval(Interval&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}

Interval& Interval::operator=(const Interval& other) {
    if (this != &other) {
        Interval copy(other);
        std::swap(value_, copy.value_);
    }
    return *this;
}

Interval& Interval::operator=(Interval&& other) noexcept {
    std::swap(value_, other.value_);
    return *this;
}

Interval::~Interval() {
    sqli_interval_destroy(value_);
}

Interval Interval::FromParts(const IntervalParts& parts) {
    Interval value;
    sqli_interval_parts_t raw{};
    raw.range = detail::ToNative(parts.range);
    raw.years = parts.years;
    raw.months = parts.months;
    raw.days = parts.days;
    raw.hours = parts.hours;
    raw.minutes = parts.minutes;
    raw.seconds = parts.seconds;
    raw.nanosecond = parts.nanosecond;
    raw.negative = parts.negative;
    raw.is_null = parts.is_null;
    detail::Check(sqli_interval_set_parts(value.value_, &raw), nullptr, "interval set parts");
    return value;
}

Interval Interval::Parse(const TemporalRange& range, std::string_view text) {
    Interval value;
    sqli_temporal_range_t raw = detail::ToNative(range);
    detail::Check(sqli_interval_parse(value.value_, &raw, text.data(), text.size(), false),
                  nullptr,
                  "interval parse");
    return value;
}

bool Interval::is_null() const {
    bool null = true;
    detail::Check(
        sqli_interval_is_null(Valid(value_, "interval"), &null), nullptr, "interval is_null");
    return null;
}

void Interval::SetNull() {
    detail::Check(sqli_interval_set_null(Valid(value_, "interval")), nullptr, "interval set null");
}

IntervalParts Interval::Parts() const {
    sqli_interval_parts_t raw{};
    detail::Check(
        sqli_interval_get_parts(Valid(value_, "interval"), &raw), nullptr, "interval parts");
    IntervalParts parts;
    parts.range = detail::FromNative(raw.range);
    parts.years = raw.years;
    parts.months = raw.months;
    parts.days = raw.days;
    parts.hours = raw.hours;
    parts.minutes = raw.minutes;
    parts.seconds = raw.seconds;
    parts.nanosecond = raw.nanosecond;
    parts.negative = raw.negative;
    parts.is_null = raw.is_null;
    return parts;
}

std::string Interval::ToString() const {
    const sqli_interval_t* value = Valid(value_, "interval");
    std::string text;
    if (!detail::FormatText(
            [value](char* buffer, size_t capacity, size_t* required, bool* null) {
                return sqli_interval_format(value, buffer, capacity, required, null);
            },
            text,
            nullptr,
            "interval format")) {
        throw Error(Status::kNullValue, "interval format: value is NULL");
    }
    return text;
}

// --- Timestamp ----------------------------------------------------------------------------

std::chrono::sys_time<std::chrono::microseconds> Timestamp::ToSysTime() const {
    using namespace std::chrono;
    const year_month_day ymd{year_month_day{std::chrono::year{year} / month / day}};
    if (!ymd.ok()) throw Error(Status::kOutOfRange, "timestamp: invalid calendar date");
    return sys_days{ymd} + hours{hour} + minutes{minute} + seconds{second} +
           microseconds{microsecond};
}

Timestamp Timestamp::FromSysTime(std::chrono::sys_time<std::chrono::microseconds> time) {
    using namespace std::chrono;
    const sys_days days = floor<std::chrono::days>(time);
    const year_month_day ymd{days};
    const hh_mm_ss<microseconds> tod{time - days};
    return {static_cast<int>(ymd.year()),
            static_cast<int>(static_cast<unsigned>(ymd.month())),
            static_cast<int>(static_cast<unsigned>(ymd.day())),
            static_cast<int>(tod.hours().count()),
            static_cast<int>(tod.minutes().count()),
            static_cast<int>(tod.seconds().count()),
            static_cast<int>(tod.subseconds().count())};
}

}  // namespace sqlixx
