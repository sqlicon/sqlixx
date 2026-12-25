#include "sqlixx/result.h"

#include <exception>
#include <limits>
#include <utility>

#include <libsqli/sqli.h>
#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_sblob.h>
#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "temporal_internal.h"

namespace sqlixx {

namespace {

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

sqli_result_t* Valid(sqli_result_t* result) {
    if (result == nullptr) throw Error(Status::kInvalidState, "result: no result");
    return result;
}

std::string ColumnContext(const char* what, std::size_t column) {
    return std::string(what) + " column " + std::to_string(column);
}

}  // namespace

// --- Cursor -------------------------------------------------------------------------------

bool ResultRef::Next() {
    sqli_status status = sqli_result_fetch(Valid(result_));
    if (status == SQLI_EOF) return false;
    detail::Check(status, conn_, "fetch");
    return true;
}

ResultRef::Iterator ResultRef::begin() {
    return Next() ? Iterator(this) : Iterator();
}

ResultRef::Iterator ResultRef::end() {
    return Iterator();
}

bool ResultRef::IsNull(std::size_t column) const {
    return sqli_result_is_null(Valid(result_), column);
}

std::size_t ResultRef::ReadLob(std::size_t column, std::span<std::uint8_t> buffer) const {
    size_t read = 0;
    detail::Check(
        sqli_result_read_sblob(Valid(result_), column, buffer.data(), buffer.size(), &read),
        conn_,
        ColumnContext("read LOB", column));
    return read;
}

void ResultRef::StreamBytes(
    std::size_t column,
    std::size_t chunk_size,
    const std::function<bool(std::span<const std::uint8_t>)>& on_chunk) const {
    struct Context {
        const std::function<bool(std::span<const std::uint8_t>)>* callback;
        std::exception_ptr error;
    } context{&on_chunk, nullptr};
    auto trampoline = [](const uint8_t* chunk, size_t length, void* ctx) -> int {
        auto* state = static_cast<Context*>(ctx);
        try {
            return (*state->callback)({chunk, length}) ? 0 : 1;
        } catch (...) {
            state->error = std::current_exception();
            return 1;
        }
    };
    sqli_status status =
        sqli_result_stream_bytes(Valid(result_), column, chunk_size, trampoline, &context);
    if (context.error) std::rethrow_exception(context.error);
    detail::Check(status, conn_, ColumnContext("stream", column));
}

// --- Columns ------------------------------------------------------------------------------

std::size_t ResultRef::column_count() const {
    int count = sqli_result_columns(Valid(result_));
    return count > 0 ? static_cast<std::size_t>(count) : 0;
}

std::string ResultRef::column_name(std::size_t column) const {
    const char* name = sqli_result_column_name(Valid(result_), column);
    if (name == nullptr) {
        throw Error(Status::kOutOfRange, ColumnContext("result: no", column));
    }
    return name;
}

ColumnType ResultRef::column_type(std::size_t column) const {
    int type = sqli_result_column_type(Valid(result_), column);
    if (type < 0) throw Error(Status::kOutOfRange, ColumnContext("result: no", column));
    return static_cast<ColumnType>(type & 0xff);
}

std::optional<std::size_t> ResultRef::FindColumn(std::string_view name) const {
    const std::size_t count = column_count();
    for (std::size_t i = 0; i < count; ++i) {
        const char* column = sqli_result_column_name(result_, i);
        if (column != nullptr && EqualsIgnoreCase(column, name)) return i;
    }
    return std::nullopt;
}

std::size_t ResultRef::ColumnIndex(std::string_view name) const {
    if (auto index = FindColumn(name)) return *index;
    throw Error(Status::kInvalidArgument, "result: no column named '" + std::string(name) + "'");
}

Descriptor ResultRef::descriptor() const {
    sqli_descriptor_t* descriptor = nullptr;
    detail::Check(sqli_result_get_descriptor(Valid(result_), &descriptor), conn_, "describe");
    return Descriptor(descriptor);
}

// --- Outcome ------------------------------------------------------------------------------

std::int64_t ResultRef::rows_affected() const {
    return sqli_result_rows_affected(Valid(result_));
}

std::optional<std::int64_t> ResultRef::generated_serial() const {
    if (!sqli_result_has_generated_serial(Valid(result_))) return std::nullopt;
    return sqli_result_generated_serial(result_);
}

std::optional<std::int64_t> ResultRef::generated_serial8() const {
    if (!sqli_result_has_generated_serial8(Valid(result_))) return std::nullopt;
    return sqli_result_generated_serial8(result_);
}

// --- Scrolling ----------------------------------------------------------------------------

bool ResultRef::Previous() {
    return sqli_result_previous(Valid(result_));
}
bool ResultRef::First() {
    return sqli_result_first(Valid(result_));
}
bool ResultRef::Last() {
    return sqli_result_last(Valid(result_));
}
bool ResultRef::Absolute(int row_1based) {
    return sqli_result_absolute(Valid(result_), row_1based);
}
bool ResultRef::Relative(int offset) {
    return sqli_result_relative(Valid(result_), offset);
}
int ResultRef::row_number() const {
    return sqli_result_row_number(Valid(result_));
}

// --- Owned result -------------------------------------------------------------------------

Result::Result(Result&& other) noexcept
    : ResultRef(std::exchange(other.result_, nullptr), other.conn_) {}

Result& Result::operator=(Result&& other) noexcept {
    std::swap(result_, other.result_);
    std::swap(conn_, other.conn_);
    return *this;
}

Result::~Result() {
    sqli_result_destroy(result_);
}

// --- Getters ------------------------------------------------------------------------------

namespace detail {

void ThrowNull(std::size_t column) {
    throw Error(Status::kNullValue, ColumnContext("value of", column) + " is NULL");
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<bool>& out) {
    bool value = false;
    bool null = false;
    Check(sqli_result_get_bool(Valid(result), column, &value, &null),
          conn,
          ColumnContext("get", column));
    if (null) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<std::int32_t>& out) {
    int32_t value = 0;
    bool null = false;
    Check(sqli_result_get_int(Valid(result), column, &value, &null),
          conn,
          ColumnContext("get", column));
    if (null) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<std::int16_t>& out) {
    std::optional<std::int32_t> value;
    GetValue(result, conn, column, value);
    if (!value) return;
    if (*value < std::numeric_limits<std::int16_t>::min() ||
        *value > std::numeric_limits<std::int16_t>::max()) {
        throw Error(Status::kOutOfRange, ColumnContext("get", column) + ": exceeds SMALLINT");
    }
    out = static_cast<std::int16_t>(*value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<std::int64_t>& out) {
    int64_t value = 0;
    bool null = false;
    Check(sqli_result_get_int64(Valid(result), column, &value, &null),
          conn,
          ColumnContext("get", column));
    if (null) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<double>& out) {
    double value = 0;
    bool null = false;
    Check(sqli_result_get_double(Valid(result), column, &value, &null),
          conn,
          ColumnContext("get", column));
    if (null) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<std::string>& out) {
    std::string text;
    sqli_result_t* valid = Valid(result);
    if (!FormatText(
            [valid, column](char* buffer, size_t capacity, size_t* required, bool* null) {
                return sqli_result_get_string_len(valid, column, buffer, capacity, required, null);
            },
            text,
            conn,
            ColumnContext("get", column))) {
        return;
    }
    out = std::move(text);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<Bytes>& out) {
    const std::string what = ColumnContext("get", column);
    size_t required = 0;
    bool null = false;
    sqli_status status = sqli_result_get_bytes(Valid(result), column, nullptr, 0, &required, &null);
    if (status != SQLI_OK && status != SQLI_BUFFER_TOO_SMALL) Throw(status, conn, what);
    if (null) return;
    Bytes bytes(required);
    if (required > 0) {
        Check(sqli_result_get_bytes(result, column, bytes.data(), bytes.size(), &required, &null),
              conn,
              what);
        bytes.resize(required);
    }
    out = std::move(bytes);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<Decimal>& out) {
    Decimal value;
    Check(sqli_result_get_decimal(Valid(result), column, value.native()),
          conn,
          ColumnContext("get", column));
    if (value.is_null()) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<Date>& out) {
    sqli_date_t raw{};
    Check(sqli_result_get_date(Valid(result), column, &raw), conn, ColumnContext("get", column));
    if (raw.is_null) return;
    out = Date(raw.year, raw.month, raw.day);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<DateTime>& out) {
    DateTime value;
    Check(sqli_result_get_datetime(Valid(result), column, value.native()),
          conn,
          ColumnContext("get", column));
    if (value.is_null()) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<Interval>& out) {
    Interval value;
    Check(sqli_result_get_interval(Valid(result), column, value.native()),
          conn,
          ColumnContext("get", column));
    if (value.is_null()) return;
    out = std::move(value);
}

void GetValue(sqli_result_t* result,
              sqli_conn_t* conn,
              std::size_t column,
              std::optional<Timestamp>& out) {
    sqli_timestamp_t raw{};
    Check(
        sqli_result_get_timestamp(Valid(result), column, &raw), conn, ColumnContext("get", column));
    if (raw.is_null) return;
    out = FromNative(raw);
}

}  // namespace detail
}  // namespace sqlixx
