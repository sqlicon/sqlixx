// Result sets: a borrowed cursor view (ResultSetRef) and an owned result set (ResultSet).
#ifndef SQLIXX_RESULT_SET_H_
#define SQLIXX_RESULT_SET_H_

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sqlixx/decimal.h"
#include "sqlixx/descriptor.h"
#include "sqlixx/handles.h"
#include "sqlixx/result.h"
#include "sqlixx/temporal.h"
#include "sqlixx/types.h"

namespace sqlixx {

using Bytes = std::vector<std::uint8_t>;

// Column value types that Get<T>() can produce.
template <class T>
concept ColumnValue =
    std::same_as<T, bool> || std::same_as<T, std::int16_t> || std::same_as<T, std::int32_t> ||
    std::same_as<T, std::int64_t> || std::same_as<T, double> || std::same_as<T, std::string> ||
    std::same_as<T, Bytes> || std::same_as<T, Decimal> || std::same_as<T, Date> ||
    std::same_as<T, DateTime> || std::same_as<T, Interval> || std::same_as<T, Timestamp>;

// A non-owning view of a result set and its current row. Valid as long as the owner (a
// ResultSet or the Statement that produced it) and the connection are alive.
class ResultSetRef {
 public:
    // `result` and `conn` must not be null.
    ResultSetRef(sqli_result* result, sqli_conn* conn) noexcept : result_(result), conn_(conn) {}

    // Moves to the next row: true on a row, false at the end.
    [[nodiscard]] Result<bool> Next();
    // Calls `on_row` for every remaining row; stops at the first error, its own or the
    // callback's.
    [[nodiscard]] Status ForEach(const std::function<Status(const ResultSetRef& row)>& on_row);

    // --- Current row ----------------------------------------------------------------------
    // SQL NULL yields std::nullopt. A lossy or unsupported conversion is an error
    // (kInexact, kOutOfRange, kTypeMismatch).
    template <ColumnValue T>
    [[nodiscard]] Result<std::optional<T>> Get(std::size_t column) const;
    template <ColumnValue T>
    [[nodiscard]] Result<std::optional<T>> Get(std::string_view column) const;
    // Like Get, but SQL NULL is an error (kNullValue).
    template <ColumnValue T>
    [[nodiscard]] Result<T> Value(std::size_t column) const;
    template <ColumnValue T>
    [[nodiscard]] Result<T> Value(std::string_view column) const;
    [[nodiscard]] bool IsNull(std::size_t column) const;

    // Reads a Smart-LOB column into `buffer`; returns the bytes read.
    [[nodiscard]] Result<std::size_t> ReadLob(std::size_t column,
                                              std::span<std::uint8_t> buffer) const;
    // Streams a binary column in chunks of at most `chunk_bytes`. `on_chunk` returns true to
    // continue and false to stop early.
    [[nodiscard]] Status StreamBytes(
        std::size_t column,
        std::size_t chunk_bytes,
        const std::function<bool(std::span<const std::uint8_t>)>& on_chunk) const;

    // --- Columns --------------------------------------------------------------------------
    [[nodiscard]] std::size_t column_count() const;
    [[nodiscard]] Result<std::string> ColumnName(std::size_t column) const;
    [[nodiscard]] Result<ColumnType> GetColumnType(std::size_t column) const;
    // Case-insensitive (ASCII) lookup by name.
    [[nodiscard]] std::optional<std::size_t> FindColumn(std::string_view name) const;
    [[nodiscard]] Result<Descriptor> Describe() const;

    // --- Statement outcome ----------------------------------------------------------------
    // Rows affected or returned; for queries valid after Next() returned false.
    [[nodiscard]] std::int64_t rows_affected() const;
    [[nodiscard]] std::optional<std::int64_t> generated_serial() const;
    [[nodiscard]] std::optional<std::int64_t> generated_serial8() const;

    // --- Scrolling (cursor type kScrollInsensitive) -----------------------------------------
    // libsqli reports only whether the cursor is positioned on a row afterwards.
    [[nodiscard]] bool Previous();
    [[nodiscard]] bool First();
    [[nodiscard]] bool Last();
    [[nodiscard]] bool Absolute(int row_1based);
    [[nodiscard]] bool Relative(int offset);
    [[nodiscard]] int row_number() const;

    [[nodiscard]] sqli_result* native() const noexcept { return result_; }

 private:
    [[nodiscard]] Result<std::size_t> RequireColumn(std::string_view name) const;

    sqli_result* result_;  // OWNERSHIP: borrowed
    sqli_conn* conn_;      // OWNERSHIP: borrowed, used for diagnostics
};

// An owned result set from Session::Query; it is also its own row view. Move-only; it must
// not outlive its connection, and a moved-from ResultSet must not be used.
class ResultSet : public ResultSetRef {
 public:
    // Takes over `handle`, which must not be null.
    ResultSet(detail::ResultHandle handle, sqli_conn* conn) noexcept
        : ResultSetRef(handle.get(), conn), handle_(std::move(handle)) {}
    ResultSet(ResultSet&&) noexcept = default;
    ResultSet& operator=(ResultSet&&) noexcept = default;

 private:
    detail::ResultHandle handle_;
};

// --- Template definitions -----------------------------------------------------------------

namespace detail {
// One overload per ColumnValue type; `out` stays empty for SQL NULL.
// clang-format off
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<bool>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<std::int16_t>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<std::int32_t>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<std::int64_t>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<double>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<std::string>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Bytes>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Decimal>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Date>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<DateTime>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Interval>& out);
Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Timestamp>& out);
// clang-format on
[[nodiscard]] Error NullValueError(std::size_t column);
}  // namespace detail

template <ColumnValue T>
Result<std::optional<T>> ResultSetRef::Get(std::size_t column) const {
    std::optional<T> value;
    Status status = detail::ReadColumn(result_, conn_, column, value);
    if (!status.ok()) return status.error();
    return value;
}

template <ColumnValue T>
Result<std::optional<T>> ResultSetRef::Get(std::string_view column) const {
    Result<std::size_t> index = RequireColumn(column);
    if (!index.ok()) return index.error();
    return Get<T>(*index);
}

template <ColumnValue T>
Result<T> ResultSetRef::Value(std::size_t column) const {
    Result<std::optional<T>> value = Get<T>(column);
    if (!value.ok()) return value.error();
    if (!value->has_value()) return detail::NullValueError(column);
    return std::move(**value);
}

template <ColumnValue T>
Result<T> ResultSetRef::Value(std::string_view column) const {
    Result<std::size_t> index = RequireColumn(column);
    if (!index.ok()) return index.error();
    return Value<T>(*index);
}

}  // namespace sqlixx

#endif  // SQLIXX_RESULT_SET_H_
