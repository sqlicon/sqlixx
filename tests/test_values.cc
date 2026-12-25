// Value types: no server required.
#include <chrono>
#include <compare>

#include <gtest/gtest.h>

#include "sqlixx/sqlixx.h"
#include "test_util.h"

namespace sqlixx {
namespace {

using std::chrono::December;
using std::chrono::sys_days;
using namespace std::chrono_literals;

TEST(Decimal, DefaultIsZero) {
    const Decimal zero;
    ASSERT_OK_AND_ASSIGN(const std::string text, zero.ToString());
    EXPECT_EQ(text, "0");
    EXPECT_EQ(zero.scale(), 0);
}

TEST(Decimal, ParsesAndFormatsExactly) {
    ASSERT_OK_AND_ASSIGN(const Decimal value, Decimal::Parse("-12345678901234567890.0012"));
    EXPECT_TRUE(value.negative());
    EXPECT_EQ(value.scale(), 4);
    ASSERT_OK_AND_ASSIGN(const std::string text, value.ToString());
    EXPECT_EQ(text, "-12345678901234567890.0012");

    ASSERT_OK_AND_ASSIGN(const Decimal price, Decimal::FromInt(12345, 2));
    ASSERT_OK_AND_ASSIGN(const std::string price_text, price.ToString());
    EXPECT_EQ(price_text, "123.45");
}

TEST(Decimal, RejectsMalformedText) {
    const Result<Decimal> value = Decimal::Parse("12,5");
    EXPECT_ERROR_CODE(value, StatusCode::kInvalidArgument);
    EXPECT_EQ(value.error().sqlcode(), 0);
}

TEST(Decimal, ComparesNumerically) {
    ASSERT_OK_AND_ASSIGN(const Decimal one, Decimal::Parse("1.0"));
    ASSERT_OK_AND_ASSIGN(const Decimal one_00, Decimal::Parse("1.00"));
    ASSERT_OK_AND_ASSIGN(const Decimal minus_two, Decimal::Parse("-2"));
    EXPECT_NE(one, one_00);  // representation differs
    ASSERT_OK_AND_ASSIGN(const std::weak_ordering same, one.Compare(one_00));
    EXPECT_EQ(same, std::weak_ordering::equivalent);
    ASSERT_OK_AND_ASSIGN(const std::weak_ordering less, minus_two.Compare(one));
    EXPECT_EQ(less, std::weak_ordering::less);
}

TEST(Decimal, ConvertsToIntegerOnlyWhenExact) {
    ASSERT_OK_AND_ASSIGN(const Decimal whole, Decimal::Parse("42.000"));
    ASSERT_OK_AND_ASSIGN(const std::int64_t value, whole.ToInt());
    EXPECT_EQ(value, 42);
    ASSERT_OK_AND_ASSIGN(const Decimal fraction, Decimal::Parse("42.5"));
    EXPECT_ERROR_CODE(fraction.ToInt(), StatusCode::kInexact);
}

TEST(Decimal, RoundTripsLimbs) {
    ASSERT_OK_AND_ASSIGN(const Decimal value, Decimal::Parse("-1234567890.5"));
    ASSERT_OK_AND_ASSIGN(const Decimal copy,
                         Decimal::FromLimbs(value.limbs(), value.scale(), value.negative()));
    EXPECT_EQ(copy, value);
}

TEST(Decimal, RejectsInvalidLimbs) {
    EXPECT_ERROR_CODE(Decimal::FromLimbs({Decimal::kLimbBase}, 0, false),
                      StatusCode::kInvalidArgument);
}

TEST(Decimal, RescalesWithoutLosingDigits) {
    ASSERT_OK_AND_ASSIGN(const Decimal value, Decimal::Parse("1.5"));
    ASSERT_OK_AND_ASSIGN(const Decimal wider, value.Rescaled(3));
    ASSERT_OK_AND_ASSIGN(const std::string text, wider.ToString());
    EXPECT_EQ(text, "1.500");
    EXPECT_ERROR_CODE(value.Rescaled(0), StatusCode::kInexact);
}

TEST(Date, ValidatesTheCalendar) {
    EXPECT_OK(Date::FromYmd(2024, 2, 29));
    EXPECT_ERROR_CODE(Date::FromYmd(2023, 2, 29), StatusCode::kOutOfRange);
    EXPECT_ERROR_CODE(Date::FromYmd(2023, 13, 1), StatusCode::kOutOfRange);
}

TEST(Date, ConvertsToChronoAndText) {
    ASSERT_OK_AND_ASSIGN(const Date date, Date::FromYmd(2026y / December / 25d));
    EXPECT_EQ(date.ToString(), "2026-12-25");
    EXPECT_EQ(date.days(), sys_days{2026y / December / 25d});
    ASSERT_OK_AND_ASSIGN(const Date parsed, Date::Parse("2026-12-25"));
    EXPECT_EQ(parsed, date);
    ASSERT_OK_AND_ASSIGN(const Date new_year, Date::FromYmd(2026, 1, 1));
    EXPECT_LT(new_year, date);
}

TEST(Date, RejectsMalformedText) {
    EXPECT_FALSE(Date::Parse("25.12.2026").ok());
}

TEST(DateTime, ParsesIsoAndKeepsTheQualifier) {
    ASSERT_OK_AND_ASSIGN(const DateTime value, DateTime::ParseIso("2026-12-25T10:30:15.250"));
    const DateTimeFields& fields = value.fields();
    EXPECT_EQ(fields.year, 2026);
    EXPECT_EQ(fields.month, 12);
    EXPECT_EQ(fields.day, 25);
    EXPECT_EQ(fields.hour, 10);
    EXPECT_EQ(fields.minute, 30);
    EXPECT_EQ(fields.second, 15);
    EXPECT_EQ(fields.nanosecond, 250000000u);
    EXPECT_EQ(value.range().first, TemporalField::kYear);
    EXPECT_EQ(value.range().last, TemporalField::kFraction);

    ASSERT_OK_AND_ASSIGN(const std::string iso, value.ToIsoString());
    ASSERT_OK_AND_ASSIGN(const DateTime again, DateTime::ParseIso(iso));
    EXPECT_EQ(again, value);
}

TEST(DateTime, ParsesInformixText) {
    ASSERT_OK_AND_ASSIGN(const DateTime value,
                         DateTime::Parse(TemporalRange::YearToSecond(), "2026-12-25 10:30:15"));
    // Complete calendar/time values are formatted with 'T', partial ones as qualified text.
    ASSERT_OK_AND_ASSIGN(const std::string text, value.ToString());
    EXPECT_EQ(text, "2026-12-25T10:30:15");

    const TemporalRange hour_to_minute{TemporalField::kHour, TemporalField::kMinute, 0};
    ASSERT_OK_AND_ASSIGN(const DateTime time, DateTime::Parse(hour_to_minute, "10:30"));
    ASSERT_OK_AND_ASSIGN(const std::string time_text, time.ToString());
    EXPECT_EQ(time_text, "10:30");
    EXPECT_FALSE(time.ToIsoString().ok());  // not a complete calendar/time value
}

TEST(DateTime, ValidatesFields) {
    DateTimeFields fields;
    fields.year = 2026;
    fields.month = 2;
    fields.day = 30;
    EXPECT_FALSE(DateTime::FromFields(TemporalRange::YearToDay(), fields).ok());
    fields.day = 28;
    EXPECT_OK(DateTime::FromFields(TemporalRange::YearToDay(), fields));
}

TEST(Interval, ParsesAndFormats) {
    ASSERT_OK_AND_ASSIGN(const Interval value,
                         Interval::Parse(TemporalRange::DayToSecond(), "5 10:30:00"));
    EXPECT_EQ(value.fields().days, 5u);
    EXPECT_EQ(value.fields().hours, 10u);
    EXPECT_EQ(value.fields().minutes, 30u);
    EXPECT_FALSE(value.fields().negative);
    ASSERT_OK_AND_ASSIGN(const std::string text, value.ToString());
    ASSERT_OK_AND_ASSIGN(const Interval again, Interval::Parse(TemporalRange::DayToSecond(), text));
    EXPECT_EQ(again, value);
}

TEST(Interval, RejectsMixedYearAndDayFields) {
    const TemporalRange year_to_day{TemporalField::kYear, TemporalField::kDay, 0};
    EXPECT_FALSE(Interval::FromFields(year_to_day, IntervalFields{}).ok());
}

}  // namespace
}  // namespace sqlixx
