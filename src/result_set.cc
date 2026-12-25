#include "sqlixx/result_set.h"

#include <exception>
#include <limits>
#include <string>
#include <utility>

#include <libsqli/sqli.h>
#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_sblob.h>
#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "native_values.h"

namespace sqlixx {

namespace {

// libsqli encodes column flags above the low byte of a column type.
constexpr int kColumnTypeMask = 0xff;

constexpr int kStreamContinue = 0;
constexpr int kStreamStop = 1;

char AsciiLower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (AsciiLower(a[i]) != AsciiLower(b[i])) return false;
    }
    return true;
}

std::string ColumnContext(std::string_view operation, std::size_t column) {
    return std::string(operation) + " column " + std::to_string(column);
}

Error NoColumn(std::size_t column) {
    return detail::MakeLocalError(StatusCode::kOutOfRange, "result", ColumnContext("no", column));
}

}  // namespace

// --- Cursor -------------------------------------------------------------------------------

Result<bool> ResultSetRef::Next() {
    const sqli_status status = sqli_result_fetch(result_);
    if (status == SQLI_EOF) return false;
    if (status != SQLI_OK) return detail::MakeError(status, conn_, "fetch");
    return true;
}

Status ResultSetRef::ForEach(const std::function<Status(const ResultSetRef& row)>& on_row) {
    while (true) {
        Result<bool> has_row = Next();
        if (!has_row.ok()) return has_row.error();
        if (!*has_row) return OkStatus();
        Status status = on_row(*this);
        if (!status.ok()) return status;
    }
}

bool ResultSetRef::IsNull(std::size_t column) const {
    return sqli_result_is_null(result_, column);
}

Result<std::size_t> ResultSetRef::ReadLob(std::size_t column,
                                          std::span<std::uint8_t> buffer) const {
    size_t read = 0;
    Status status =
        detail::Check(sqli_result_read_sblob(result_, column, buffer.data(), buffer.size(), &read),
                      conn_,
                      ColumnContext("read LOB", column));
    if (!status.ok()) return status.error();
    return read;
}

Status ResultSetRef::StreamBytes(
    std::size_t column,
    std::size_t chunk_bytes,
    const std::function<bool(std::span<const std::uint8_t>)>& on_chunk) const {
    struct Context {
        const std::function<bool(std::span<const std::uint8_t>)>* callback;
        std::optional<Error> failure;
    } context{&on_chunk, std::nullopt};
    // System boundary: the C library must not see a C++ exception.
    auto trampoline = [](const uint8_t* chunk, size_t length, void* opaque) -> int {
        auto* state = static_cast<Context*>(opaque);
        try {
            return (*state->callback)({chunk, length}) ? kStreamContinue : kStreamStop;
        } catch (const std::exception& e) {
            state->failure = Error(StatusCode::kError, std::string("stream callback: ") + e.what());
        } catch (...) {
            state->failure = Error(StatusCode::kError, "stream callback: unknown exception");
        }
        return kStreamStop;
    };
    const sqli_status status =
        sqli_result_stream_bytes(result_, column, chunk_bytes, trampoline, &context);
    if (context.failure) return *context.failure;
    return detail::Check(status, conn_, ColumnContext("stream", column));
}

// --- Columns ------------------------------------------------------------------------------

std::size_t ResultSetRef::column_count() const {
    const int count = sqli_result_columns(result_);
    return count > 0 ? static_cast<std::size_t>(count) : 0;
}

Result<std::string> ResultSetRef::ColumnName(std::size_t column) const {
    const char* name = sqli_result_column_name(result_, column);
    if (name == nullptr) return NoColumn(column);
    return std::string(name);
}

Result<ColumnType> ResultSetRef::GetColumnType(std::size_t column) const {
    const int type = sqli_result_column_type(result_, column);
    if (type < 0) return NoColumn(column);
    return static_cast<ColumnType>(type & kColumnTypeMask);
}

std::optional<std::size_t> ResultSetRef::FindColumn(std::string_view name) const {
    const std::size_t count = column_count();
    for (std::size_t i = 0; i < count; ++i) {
        const char* column = sqli_result_column_name(result_, i);
        if (column != nullptr && EqualsIgnoreCase(column, name)) return i;
    }
    return std::nullopt;
}

Result<std::size_t> ResultSetRef::RequireColumn(std::string_view name) const {
    if (std::optional<std::size_t> index = FindColumn(name)) return *index;
    return detail::MakeLocalError(
        StatusCode::kInvalidArgument, "result", "no column named '" + std::string(name) + "'");
}

Result<Descriptor> ResultSetRef::Describe() const {
    sqli_descriptor_t* raw = nullptr;
    Status status = detail::Check(sqli_result_get_descriptor(result_, &raw), conn_, "describe");
    if (!status.ok()) return status.error();
    return Descriptor(detail::DescriptorHandle(raw));
}

// --- Outcome ------------------------------------------------------------------------------

std::int64_t ResultSetRef::rows_affected() const {
    return sqli_result_rows_affected(result_);
}

std::optional<std::int64_t> ResultSetRef::generated_serial() const {
    if (!sqli_result_has_generated_serial(result_)) return std::nullopt;
    return sqli_result_generated_serial(result_);
}

std::optional<std::int64_t> ResultSetRef::generated_serial8() const {
    if (!sqli_result_has_generated_serial8(result_)) return std::nullopt;
    return sqli_result_generated_serial8(result_);
}

// --- Scrolling ----------------------------------------------------------------------------

bool ResultSetRef::Previous() {
    return sqli_result_previous(result_);
}
bool ResultSetRef::First() {
    return sqli_result_first(result_);
}
bool ResultSetRef::Last() {
    return sqli_result_last(result_);
}
bool ResultSetRef::Absolute(int row_1based) {
    return sqli_result_absolute(result_, row_1based);
}
bool ResultSetRef::Relative(int offset) {
    return sqli_result_relative(result_, offset);
}
int ResultSetRef::row_number() const {
    return sqli_result_row_number(result_);
}

// --- Column readers -----------------------------------------------------------------------

namespace detail {

Error NullValueError(std::size_t column) {
    return MakeLocalError(StatusCode::kNullValue, "result", ColumnContext("NULL in", column));
}

namespace {

// Reads a scalar through a getter with the (result, column, T* out, bool* is_null) shape.
template <class Native, class Getter>
Status ReadScalar(Getter getter,
                  sqli_result* result,
                  sqli_conn* conn,
                  std::size_t column,
                  std::optional<Native>& out) {
    Native value{};
    bool is_null = false;
    Status status =
        Check(getter(result, column, &value, &is_null), conn, ColumnContext("get", column));
    if (!status.ok()) return status;
    if (!is_null) out = value;
    return OkStatus();
}

// Reads a libsqli value object, then converts it. `get` fills the native object.
template <class T, class Native, class Getter>
Status ReadNative(Result<Native> created,
                  Getter get,
                  sqli_conn* conn,
                  std::size_t column,
                  std::optional<T>& out) {
    if (!created.ok()) return created.error();
    Status status = Check(get(created->get()), conn, ColumnContext("get", column));
    if (!status.ok()) return status;
    Result<T> value = FromNative(**created);
    if (value.ok()) {
        out = std::move(*value);
        return OkStatus();
    }
    if (value.error().code() == StatusCode::kNullValue) return OkStatus();
    return value.error();
}

}  // namespace

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<bool>& out) {
    return ReadScalar(sqli_result_get_bool, r, c, column, out);
}

Status ReadColumn(sqli_result* r,
                  sqli_conn* c,
                  std::size_t column,
                  std::optional<std::int32_t>& out) {
    return ReadScalar(sqli_result_get_int, r, c, column, out);
}

Status ReadColumn(sqli_result* r,
                  sqli_conn* c,
                  std::size_t column,
                  std::optional<std::int16_t>& out) {
    std::optional<std::int32_t> wide;
    Status status = ReadColumn(r, c, column, wide);
    if (!status.ok() || !wide) return status;
    if (*wide < std::numeric_limits<std::int16_t>::min() ||
        *wide > std::numeric_limits<std::int16_t>::max()) {
        return MakeLocalError(
            StatusCode::kOutOfRange, ColumnContext("get", column), "value exceeds SMALLINT");
    }
    out = static_cast<std::int16_t>(*wide);
    return OkStatus();
}

Status ReadColumn(sqli_result* r,
                  sqli_conn* c,
                  std::size_t column,
                  std::optional<std::int64_t>& out) {
    return ReadScalar(sqli_result_get_int64, r, c, column, out);
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<double>& out) {
    return ReadScalar(sqli_result_get_double, r, c, column, out);
}

Status ReadColumn(sqli_result* r,
                  sqli_conn* c,
                  std::size_t column,
                  std::optional<std::string>& out) {
    Result<std::optional<std::string>> text = FormatText(
        [r, column](char* buffer, size_t capacity, size_t* required, bool* is_null) {
            return sqli_result_get_string_len(r, column, buffer, capacity, required, is_null);
        },
        c,
        ColumnContext("get", column));
    if (!text.ok()) return text.error();
    out = std::move(*text);
    return OkStatus();
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Bytes>& out) {
    const std::string operation = ColumnContext("get", column);
    size_t required = 0;
    bool is_null = false;
    sqli_status status = sqli_result_get_bytes(r, column, nullptr, 0, &required, &is_null);
    if (status != SQLI_OK && status != SQLI_BUFFER_TOO_SMALL) {
        return MakeError(status, c, operation);
    }
    if (is_null) return OkStatus();
    Bytes bytes(required);
    if (required > 0) {
        status = sqli_result_get_bytes(r, column, bytes.data(), bytes.size(), &required, &is_null);
        if (status != SQLI_OK) return MakeError(status, c, operation);
        bytes.resize(required);
    }
    out = std::move(bytes);
    return OkStatus();
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Decimal>& out) {
    return ReadNative(
        CreateNativeDecimal(),
        [r, column](sqli_decimal_t* value) { return sqli_result_get_decimal(r, column, value); },
        c,
        column,
        out);
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Date>& out) {
    sqli_date_t raw{};
    Status status = Check(sqli_result_get_date(r, column, &raw), c, ColumnContext("get", column));
    if (!status.ok() || raw.is_null) return status;
    Result<Date> value = FromNative(raw);
    if (!value.ok()) return value.error();
    out = *value;
    return OkStatus();
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<DateTime>& out) {
    return ReadNative(
        CreateNativeDateTime(),
        [r, column](sqli_datetime_t* value) { return sqli_result_get_datetime(r, column, value); },
        c,
        column,
        out);
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Interval>& out) {
    return ReadNative(
        CreateNativeInterval(),
        [r, column](sqli_interval_t* value) { return sqli_result_get_interval(r, column, value); },
        c,
        column,
        out);
}

Status ReadColumn(sqli_result* r, sqli_conn* c, std::size_t column, std::optional<Timestamp>& out) {
    sqli_timestamp_t raw{};
    Status status =
        Check(sqli_result_get_timestamp(r, column, &raw), c, ColumnContext("get", column));
    if (!status.ok() || raw.is_null) return status;
    Result<Timestamp> value = FromNative(raw);
    if (!value.ok()) return value.error();
    out = *value;
    return OkStatus();
}

}  // namespace detail
}  // namespace sqlixx
