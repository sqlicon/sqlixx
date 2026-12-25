// DATE, DATETIME and INTERVAL values. All are plain, copyable values that are validated when
// they are created; SQL NULL is represented as std::optional<T> at the API boundary.
#ifndef SQLIXX_TEMPORAL_H_
#define SQLIXX_TEMPORAL_H_

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#include "sqlixx/result.h"

namespace sqlixx {

// A calendar DATE.
class Date {
 public:
    // Validates the calendar date, e.g. rejects 2023-02-29.
    [[nodiscard]] static Result<Date> FromYmd(std::chrono::year_month_day ymd);
    [[nodiscard]] static Result<Date> FromYmd(int year, unsigned month, unsigned day);
    // ISO "YYYY-MM-DD".
    [[nodiscard]] static Result<Date> Parse(std::string_view text);

    [[nodiscard]] std::chrono::year_month_day ymd() const noexcept { return ymd_; }
    [[nodiscard]] std::chrono::sys_days days() const noexcept {
        return std::chrono::sys_days{ymd_};
    }
    [[nodiscard]] std::string ToString() const;  // ISO "YYYY-MM-DD"

    friend bool operator==(const Date&, const Date&) = default;
    friend auto operator<=>(const Date& a, const Date& b) { return a.days() <=> b.days(); }

 private:
    explicit Date(std::chrono::year_month_day ymd) : ymd_(ymd) {}

    std::chrono::year_month_day ymd_;
};

enum class TemporalField {
    kYear = 1,
    kMonth,
    kDay,
    kHour,
    kMinute,
    kSecond,
    kFraction,
};

// An Informix qualifier, e.g. YEAR TO SECOND or HOUR TO FRACTION(3).
struct TemporalRange {
    static constexpr std::uint8_t kMaxFractionDigits = 5;

    TemporalField first = TemporalField::kYear;
    TemporalField last = TemporalField::kSecond;
    std::uint8_t fractional_digits = 0;  // 1..5 with kFraction, otherwise 0

    [[nodiscard]] static TemporalRange YearToDay() {
        return {TemporalField::kYear, TemporalField::kDay, 0};
    }
    [[nodiscard]] static TemporalRange YearToSecond() {
        return {TemporalField::kYear, TemporalField::kSecond, 0};
    }
    [[nodiscard]] static TemporalRange YearToFraction(std::uint8_t digits) {
        return {TemporalField::kYear, TemporalField::kFraction, digits};
    }
    [[nodiscard]] static TemporalRange DayToSecond() {
        return {TemporalField::kDay, TemporalField::kSecond, 0};
    }

    friend bool operator==(const TemporalRange&, const TemporalRange&) = default;
};

// Field values of a DATETIME; fields outside the range are zero.
struct DateTimeFields {
    std::int32_t year = 0;
    std::uint8_t month = 0;
    std::uint8_t day = 0;
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::uint8_t second = 0;
    std::uint32_t nanosecond = 0;

    friend bool operator==(const DateTimeFields&, const DateTimeFields&) = default;
};

// A DATETIME with its qualifier.
class DateTime {
 public:
    [[nodiscard]] static Result<DateTime> FromFields(const TemporalRange& range,
                                                     const DateTimeFields& fields);
    // Informix text for the given qualifier, e.g. "2026-12-25 10:30:15".
    [[nodiscard]] static Result<DateTime> Parse(const TemporalRange& range, std::string_view text);
    // ISO 8601, e.g. "2026-12-25T10:30:15.250".
    [[nodiscard]] static Result<DateTime> ParseIso(std::string_view text);

    [[nodiscard]] const TemporalRange& range() const noexcept { return range_; }
    [[nodiscard]] const DateTimeFields& fields() const noexcept { return fields_; }

    // Qualified text; complete YEAR TO SECOND/FRACTION values use 'T' ("2026-12-25T10:30:15").
    [[nodiscard]] Result<std::string> ToString() const;
    // ISO 8601; requires a range from YEAR to SECOND or FRACTION.
    [[nodiscard]] Result<std::string> ToIsoString() const;

    friend bool operator==(const DateTime&, const DateTime&) = default;

 private:
    DateTime(const TemporalRange& range, const DateTimeFields& fields)
        : range_(range), fields_(fields) {}

    TemporalRange range_;
    DateTimeFields fields_;

    friend class TemporalAccess;
};

// Field magnitudes of an INTERVAL; fields outside the range are zero.
struct IntervalFields {
    std::uint64_t years = 0;
    std::uint64_t months = 0;
    std::uint64_t days = 0;
    std::uint64_t hours = 0;
    std::uint64_t minutes = 0;
    std::uint64_t seconds = 0;
    std::uint32_t nanosecond = 0;
    bool negative = false;

    friend bool operator==(const IntervalFields&, const IntervalFields&) = default;
};

// An INTERVAL with its qualifier.
class Interval {
 public:
    [[nodiscard]] static Result<Interval> FromFields(const TemporalRange& range,
                                                     const IntervalFields& fields);
    // Informix text for the given qualifier, e.g. "5 10:30:00" for DAY TO SECOND.
    [[nodiscard]] static Result<Interval> Parse(const TemporalRange& range, std::string_view text);

    [[nodiscard]] const TemporalRange& range() const noexcept { return range_; }
    [[nodiscard]] const IntervalFields& fields() const noexcept { return fields_; }
    [[nodiscard]] Result<std::string> ToString() const;

    friend bool operator==(const Interval&, const Interval&) = default;

 private:
    Interval(const TemporalRange& range, const IntervalFields& fields)
        : range_(range), fields_(fields) {}

    TemporalRange range_;
    IntervalFields fields_;

    friend class TemporalAccess;
};

// A time-zone-free YEAR TO FRACTION value with microsecond resolution, read and bound as a
// point in time interpreted as UTC.
using Timestamp = std::chrono::sys_time<std::chrono::microseconds>;

}  // namespace sqlixx

#endif  // SQLIXX_TEMPORAL_H_
