// Value types: no server required.
#include <chrono>

#include <gtest/gtest.h>

#include "sqlixx/sqlixx.h"

namespace sqlixx {
namespace {

TEST(Decimal, DefaultIsNull) {
    Decimal value;
    EXPECT_TRUE(value.is_null());
    EXPECT_THROW(value.ToString(), Error);
}

TEST(Decimal, ParsesAndFormatsExactly) {
    Decimal value = Decimal::Parse("-12345678901234567890.0012");
    EXPECT_FALSE(value.is_null());
    EXPECT_EQ(value.ToString(), "-12345678901234567890.0012");
    EXPECT_EQ(Decimal::FromInt(12345, 2).ToString(), "123.45");
}

TEST(Decimal, RejectsMalformedText) {
    try {
        Decimal::Parse("12,5");
        FAIL() << "expected an error";
    } catch (const Error& error) {
        EXPECT_EQ(error.status(), Status::kInvalidArgument);
        EXPECT_EQ(error.sqlcode(), 0);
    }
}

TEST(Decimal, ComparesNumerically) {
    EXPECT_EQ(Decimal::Parse("1.0"), Decimal::Parse("1.00"));
    EXPECT_LT(Decimal::Parse("-2"), Decimal::Parse("1.5"));
    EXPECT_GT(Decimal::Parse("10"), Decimal::Parse("9.999"));
}

TEST(Decimal, ConvertsToIntegerOnlyWhenExact) {
    EXPECT_EQ(Decimal::Parse("42.000").ToInt(), 42);
    try {
        (void)Decimal::Parse("42.5").ToInt();
        FAIL() << "expected an error";
    } catch (const Error& error) {
        EXPECT_EQ(error.status(), Status::kInexact);
    }
}

TEST(Decimal, CopiesAndMovesIndependently) {
    Decimal original = Decimal::Parse("3.14");
    Decimal copy = original;
    copy.SetNull();
    EXPECT_EQ(original.ToString(), "3.14");
    Decimal moved = std::move(original);
    EXPECT_EQ(moved.ToString(), "3.14");
    original = copy;  // a moved-from value can be assigned again
    EXPECT_TRUE(original.is_null());
}

TEST(Decimal, RoundTripsParts) {
    Decimal value = Decimal::Parse("-1234567890.5");
    DecimalParts parts = value.Parts();
    EXPECT_TRUE(parts.negative);
    EXPECT_EQ(parts.scale, 1);
    EXPECT_EQ(Decimal::FromParts(parts), value);
}

TEST(Decimal, RescalesWithoutLosingDigits) {
    Decimal value = Decimal::Parse("1.5");
    value.Rescale(3);
    EXPECT_EQ(value.ToString(), "1.500");
    EXPECT_THROW(value.Rescale(0), Error);
}

TEST(Date, ValidatesTheCalendar) {
    EXPECT_NO_THROW(Date(2024, 2, 29));
    EXPECT_THROW(Date(2023, 2, 29), Error);
    EXPECT_THROW(Date(2023, 13, 1), Error);
}

TEST(Date, ConvertsToChronoAndText) {
    const Date date(2026, 12, 25);
    EXPECT_EQ(date.ToString(), "2026-12-25");
    EXPECT_EQ(Date::Parse("2026-12-25"), date);
    using namespace std::chrono;
    EXPECT_EQ(date.ToYmd(), 2026y / December / 25d);
    EXPECT_EQ(Date(sys_days{2026y / December / 25d}), date);
    EXPECT_LT(Date(2026, 1, 1), date);
}

TEST(DateTime, ParsesIsoAndKeepsTheQualifier) {
    DateTime value = DateTime::ParseIso("2026-12-25T10:30:15.250");
    DateTimeParts parts = value.Parts();
    EXPECT_EQ(parts.year, 2026);
    EXPECT_EQ(parts.month, 12);
    EXPECT_EQ(parts.day, 25);
    EXPECT_EQ(parts.hour, 10);
    EXPECT_EQ(parts.minute, 30);
    EXPECT_EQ(parts.second, 15);
    EXPECT_EQ(parts.nanosecond, 250000000u);
    EXPECT_EQ(parts.range.first, TemporalField::kYear);
    EXPECT_EQ(parts.range.last, TemporalField::kFraction);
    EXPECT_EQ(DateTime::ParseIso(value.ToIsoString()).Parts().nanosecond, parts.nanosecond);
}

TEST(DateTime, ParsesInformixText) {
    DateTime value = DateTime::Parse(TemporalRange::YearToSecond(), "2026-12-25 10:30:15");
    // Complete calendar/time values are formatted with 'T', partial ones as qualified text.
    EXPECT_EQ(value.ToString(), "2026-12-25T10:30:15");
    EXPECT_EQ(
        DateTime::Parse({TemporalField::kHour, TemporalField::kMinute, 0}, "10:30").ToString(),
        "10:30");
    DateTime copy = value;
    value.SetNull();
    EXPECT_TRUE(value.is_null());
    EXPECT_FALSE(copy.is_null());
}

TEST(Interval, ParsesAndFormats) {
    Interval value = Interval::Parse(TemporalRange::DayToSecond(), "5 10:30:00");
    IntervalParts parts = value.Parts();
    EXPECT_EQ(parts.days, 5u);
    EXPECT_EQ(parts.hours, 10u);
    EXPECT_EQ(parts.minutes, 30u);
    EXPECT_FALSE(parts.negative);
    EXPECT_EQ(Interval::Parse(TemporalRange::DayToSecond(), value.ToString()).Parts().days, 5u);
}

TEST(Timestamp, RoundTripsThroughSysTime) {
    const Timestamp ts{2026, 12, 25, 23, 59, 58, 123456};
    EXPECT_EQ(Timestamp::FromSysTime(ts.ToSysTime()), ts);
    EXPECT_EQ(Timestamp{}.ToSysTime().time_since_epoch().count(), 0);
}

}  // namespace
}  // namespace sqlixx
