// Conversions between sqlixx temporal types and libsqli structs (not installed).
#pragma once

#include <libsqli/sqli_temporal.h>

#include "sqlixx/temporal.h"

namespace sqlixx::detail {

inline sqli_temporal_range_t ToNative(const TemporalRange& range) {
    sqli_temporal_range_t raw{};
    raw.first = static_cast<sqli_temporal_field_t>(range.first);
    raw.last = static_cast<sqli_temporal_field_t>(range.last);
    raw.fractional_digits = range.fractional_digits;
    return raw;
}

inline TemporalRange FromNative(const sqli_temporal_range_t& raw) {
    return {static_cast<TemporalField>(raw.first),
            static_cast<TemporalField>(raw.last),
            raw.fractional_digits};
}

inline sqli_date_t ToNative(const Date& date) {
    sqli_date_t raw{};
    raw.year = date.year();
    raw.month = static_cast<uint8_t>(date.month());
    raw.day = static_cast<uint8_t>(date.day());
    raw.is_null = false;
    return raw;
}

inline sqli_timestamp_t ToNative(const Timestamp& ts) {
    sqli_timestamp_t raw{};
    raw.is_null = false;
    raw.year = ts.year;
    raw.month = ts.month;
    raw.day = ts.day;
    raw.hour = ts.hour;
    raw.minute = ts.minute;
    raw.second = ts.second;
    raw.microsecond = ts.microsecond;
    return raw;
}

inline Timestamp FromNative(const sqli_timestamp_t& raw) {
    return {raw.year, raw.month, raw.day, raw.hour, raw.minute, raw.second, raw.microsecond};
}

}  // namespace sqlixx::detail
