// Result sets: a borrowed cursor view (ResultRef) and an owned result (Result).
#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sqlixx/decimal.h"
#include "sqlixx/descriptor.h"
#include "sqlixx/temporal.h"
#include "sqlixx/types.h"

struct sqli_result;
struct sqli_conn;

namespace sqlixx {

using Bytes = std::vector<std::uint8_t>;

// Column value types Get<T>() can produce.
template <class T>
concept ColumnValue =
    std::same_as<T, bool> || std::same_as<T, std::int16_t> || std::same_as<T, std::int32_t> ||
    std::same_as<T, std::int64_t> || std::same_as<T, double> || std::same_as<T, std::string> ||
    std::same_as<T, Bytes> || std::same_as<T, Decimal> || std::same_as<T, Date> ||
    std::same_as<T, DateTime> || std::same_as<T, Interval> || std::same_as<T, Timestamp>;

// A non-owning view of a result positioned on its current row. Valid as long as the owning
// Result (or the Statement that produced it) and the connection are alive.
//
// Getters return std::nullopt for SQL NULL and throw Error for failures, such as an
// unsupported conversion (kTypeMismatch) or a lossy one (kInexact, kOutOfRange).
class ResultRef {
 public:
    class Iterator;

    ResultRef(sqli_result* result, sqli_conn* conn) noexcept : result_(result), conn_(conn) {}

    // Advances to the next row; false at the end. Throws on failure.
    bool Next();

    // Range-for over the remaining rows: for (const ResultRef& row : result) { ... }
    Iterator begin();
    Iterator end();

    // --- Current row --------------------------------------------------------------------
    template <ColumnValue T>
    std::optional<T> Get(std::size_t column) const;
    template <ColumnValue T>
    std::optional<T> Get(std::string_view column) const {
        return Get<T>(ColumnIndex(column));
    }
    // Like Get, but SQL NULL throws Error(kNullValue).
    template <ColumnValue T>
    T Value(std::size_t column) const;
    template <ColumnValue T>
    T Value(std::string_view column) const {
        return Value<T>(ColumnIndex(column));
    }
    bool IsNull(std::size_t column) const;

    // Reads a BYTE/TEXT/Smart-LOB column into buffer; returns bytes read.
    std::size_t ReadLob(std::size_t column, std::span<std::uint8_t> buffer) const;
    // Streams a binary column in chunks. The callback returns false to stop.
    void StreamBytes(std::size_t column,
                     std::size_t chunk_size,
                     const std::function<bool(std::span<const std::uint8_t>)>& on_chunk) const;

    // --- Columns ------------------------------------------------------------------------
    std::size_t column_count() const;
    std::string column_name(std::size_t column) const;
    ColumnType column_type(std::size_t column) const;
    // Case-insensitive lookup; throws Error(kInvalidArgument) for an unknown name.
    std::size_t ColumnIndex(std::string_view name) const;
    std::optional<std::size_t> FindColumn(std::string_view name) const;
    Descriptor descriptor() const;

    // --- Statement outcome --------------------------------------------------------------
    // Rows affected or returned; for queries valid only after Next() returned false.
    std::int64_t rows_affected() const;
    std::optional<std::int64_t> generated_serial() const;
    std::optional<std::int64_t> generated_serial8() const;

    // --- Scrolling (QueryOptions::cursor_type = kScrollInsensitive) ----------------------
    bool Previous();
    bool First();
    bool Last();
    bool Absolute(int row_1based);
    bool Relative(int offset);
    int row_number() const;

    sqli_result* native() const noexcept { return result_; }
    sqli_conn* connection() const noexcept { return conn_; }

 protected:
    sqli_result* result_;  // OWNERSHIP: borrowed here, owned by Result
    sqli_conn* conn_;      // OWNERSHIP: borrowed, used for diagnostics
};

class ResultRef::Iterator {
 public:
    using iterator_category = std::input_iterator_tag;
    using value_type = ResultRef;
    using difference_type = std::ptrdiff_t;
    using pointer = const ResultRef*;
    using reference = const ResultRef&;

    Iterator() noexcept = default;
    explicit Iterator(ResultRef* result) noexcept : result_(result) {}

    reference operator*() const noexcept { return *result_; }
    pointer operator->() const noexcept { return result_; }
    Iterator& operator++() {
        if (!result_->Next()) result_ = nullptr;
        return *this;
    }
    void operator++(int) { ++*this; }
    friend bool operator==(const Iterator& a, const Iterator& b) noexcept {
        return a.result_ == b.result_;
    }

 private:
    ResultRef* result_ = nullptr;
};

// An owned result of Session::Query. Move-only; must not outlive its connection.
class Result : public ResultRef {
 public:
    Result(sqli_result* adopted, sqli_conn* conn) noexcept : ResultRef(adopted, conn) {}
    Result(Result&& other) noexcept;
    Result& operator=(Result&& other) noexcept;
    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;
    ~Result();
};

// --- Template definitions -----------------------------------------------------------------

namespace detail {
// One overload per ColumnValue type; `out` stays empty for SQL NULL.
void GetValue(sqli_result* result, sqli_conn* conn, std::size_t column, std::optional<bool>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<std::int16_t>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<std::int32_t>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<std::int64_t>& out);
void GetValue(sqli_result* result, sqli_conn* conn, std::size_t column, std::optional<double>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<std::string>& out);
void GetValue(sqli_result* result, sqli_conn* conn, std::size_t column, std::optional<Bytes>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<Decimal>& out);
void GetValue(sqli_result* result, sqli_conn* conn, std::size_t column, std::optional<Date>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<DateTime>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<Interval>& out);
void GetValue(sqli_result* result,
              sqli_conn* conn,
              std::size_t column,
              std::optional<Timestamp>& out);
[[noreturn]] void ThrowNull(std::size_t column);
}  // namespace detail

template <ColumnValue T>
std::optional<T> ResultRef::Get(std::size_t column) const {
    std::optional<T> value;
    detail::GetValue(result_, conn_, column, value);
    return value;
}

template <ColumnValue T>
T ResultRef::Value(std::size_t column) const {
    std::optional<T> value = Get<T>(column);
    if (!value) detail::ThrowNull(column);
    return std::move(*value);
}

}  // namespace sqlixx
