// DATE, DATETIME and INTERVAL values.
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

struct sqli_datetime;
struct sqli_interval;

namespace sqlixx {

// Calendar DATE. NULL is expressed as std::optional<Date> at the API boundary.
class Date {
 public:
    // Throws Error(kOutOfRange) for an invalid calendar date.
    Date(int year, unsigned month, unsigned day);
    explicit Date(std::chrono::year_month_day ymd);
    explicit Date(std::chrono::sys_days days) : Date(std::chrono::year_month_day{days}) {}

    // ISO "YYYY-MM-DD".
    static Date Parse(std::string_view text);

    int year() const noexcept { return year_; }
    unsigned month() const noexcept { return month_; }
    unsigned day() const noexcept { return day_; }

    std::chrono::year_month_day ToYmd() const noexcept {
        return std::chrono::year{year_} / std::chrono::month{month_} / std::chrono::day{day_};
    }
    std::chrono::sys_days ToSysDays() const noexcept { return std::chrono::sys_days{ToYmd()}; }
    std::string ToString() const;  // ISO "YYYY-MM-DD"

    friend bool operator==(const Date&, const Date&) = default;
    friend auto operator<=>(const Date&, const Date&) = default;

 private:
    int year_;
    unsigned month_;
    unsigned day_;
};

enum class TemporalField {
    kUnknown = 0,  // only for SQL NULL
    kYear,
    kMonth,
    kDay,
    kHour,
    kMinute,
    kSecond,
    kFraction,
};

// Informix qualifier, e.g. YEAR TO SECOND or HOUR TO FRACTION(3).
struct TemporalRange {
    TemporalField first = TemporalField::kYear;
    TemporalField last = TemporalField::kSecond;
    std::uint8_t fractional_digits = 0;  // 1..9 with kFraction, otherwise 0

    static TemporalRange YearToSecond() {
        return {TemporalField::kYear, TemporalField::kSecond, 0};
    }
    static TemporalRange YearToFraction(std::uint8_t digits = 3) {
        return {TemporalField::kYear, TemporalField::kFraction, digits};
    }
    static TemporalRange YearToDay() { return {TemporalField::kYear, TemporalField::kDay, 0}; }
    static TemporalRange DayToSecond() { return {TemporalField::kDay, TemporalField::kSecond, 0}; }

    friend bool operator==(const TemporalRange&, const TemporalRange&) = default;
};

struct DateTimeParts {
    TemporalRange range;
    std::int32_t year = 0;
    std::uint8_t month = 0;
    std::uint8_t day = 0;
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::uint8_t second = 0;
    std::uint32_t nanosecond = 0;
    bool is_null = false;
};

struct IntervalParts {
    TemporalRange range;
    std::uint64_t years = 0;
    std::uint64_t months = 0;
    std::uint64_t days = 0;
    std::uint64_t hours = 0;
    std::uint64_t minutes = 0;
    std::uint64_t seconds = 0;
    std::uint32_t nanosecond = 0;
    bool negative = false;
    bool is_null = false;
};

// An owned, copyable DATETIME with its qualifier. Default constructed: SQL NULL.
class DateTime {
 public:
    DateTime();
    DateTime(const DateTime& other);
    DateTime(DateTime&& other) noexcept;
    DateTime& operator=(const DateTime& other);
    DateTime& operator=(DateTime&& other) noexcept;
    ~DateTime();

    static DateTime FromParts(const DateTimeParts& parts);
    // Informix text for the given qualifier, e.g. "2026-12-25 10:30:00".
    static DateTime Parse(const TemporalRange& range, std::string_view text);
    // ISO 8601 "2026-12-25T10:30:00.123".
    static DateTime ParseIso(std::string_view text);

    bool is_null() const;
    void SetNull();
    DateTimeParts Parts() const;
    TemporalRange range() const { return Parts().range; }
    // Qualified text; complete YEAR TO SECOND/FRACTION values use 'T' ("2026-12-25T10:30:00").
    std::string ToString() const;
    // ISO 8601; requires a range from YEAR to SECOND or FRACTION.
    std::string ToIsoString() const;

    sqli_datetime* native() noexcept { return value_; }
    const sqli_datetime* native() const noexcept { return value_; }

 private:
    sqli_datetime* value_;  // OWNERSHIP: owned
};

// An owned, copyable INTERVAL with its qualifier. Default constructed: SQL NULL.
class Interval {
 public:
    Interval();
    Interval(const Interval& other);
    Interval(Interval&& other) noexcept;
    Interval& operator=(const Interval& other);
    Interval& operator=(Interval&& other) noexcept;
    ~Interval();

    static Interval FromParts(const IntervalParts& parts);
    // Informix text for the given qualifier, e.g. "5 10:30:00" for DAY TO SECOND.
    static Interval Parse(const TemporalRange& range, std::string_view text);

    bool is_null() const;
    void SetNull();
    IntervalParts Parts() const;
    TemporalRange range() const { return Parts().range; }
    std::string ToString() const;

    sqli_interval* native() noexcept { return value_; }
    const sqli_interval* native() const noexcept { return value_; }

 private:
    sqli_interval* value_;  // OWNERSHIP: owned
};

// Naive (time zone free) YEAR TO FRACTION timestamp with microsecond resolution.
struct Timestamp {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int microsecond = 0;

    // Interprets the fields as UTC.
    std::chrono::sys_time<std::chrono::microseconds> ToSysTime() const;
    static Timestamp FromSysTime(std::chrono::sys_time<std::chrono::microseconds> time);

    friend bool operator==(const Timestamp&, const Timestamp&) = default;
};

}  // namespace sqlixx
