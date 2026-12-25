#include "sqlixx/statement.h"

#include <cstring>
#include <string>
#include <utility>

#include <libsqli/sqli.h>
#include <libsqli/sqli_cancel.h>
#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_sblob.h>
#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "native_values.h"
#include "sqlixx/cancel.h"
#include "sqlixx/sblob.h"

namespace sqlixx {

namespace {

std::string Param(std::string_view operation, std::size_t index) {
    return std::string(operation) + " parameter " + std::to_string(index);
}

}  // namespace

// --- Binder -------------------------------------------------------------------------------

Status Binder::BindNull(std::size_t index) {
    return detail::Check(sqli_bind_null(stmt_, index), conn_, Param("bind", index));
}

Status Binder::BindNullInt(std::size_t index) {
    return detail::Check(sqli_bind_null_int(stmt_, index), conn_, Param("bind", index));
}

Status Binder::BindNullInt64(std::size_t index) {
    return detail::Check(sqli_bind_null_int64(stmt_, index), conn_, Param("bind", index));
}

Status Binder::BindNullDouble(std::size_t index) {
    return detail::Check(sqli_bind_null_double(stmt_, index), conn_, Param("bind", index));
}

Status Binder::BindInt(std::size_t index, std::int32_t value) {
    return detail::Check(sqli_bind_int(stmt_, index, value), conn_, Param("bind", index));
}

Status Binder::BindInt64(std::size_t index, std::int64_t value) {
    return detail::Check(sqli_bind_int64(stmt_, index, value), conn_, Param("bind", index));
}

Status Binder::BindBool(std::size_t index, bool value) {
    return detail::Check(sqli_bind_bool(stmt_, index, value), conn_, Param("bind", index));
}

Status Binder::BindDouble(std::size_t index, double value) {
    return detail::Check(sqli_bind_double(stmt_, index, value), conn_, Param("bind", index));
}

Status Binder::UnsignedOutOfRange(std::size_t index) const {
    return detail::MakeLocalError(
        StatusCode::kOutOfRange, Param("bind", index), "unsigned value exceeds INT8");
}

Status Binder::Bind(std::size_t index, std::string_view value) {
    const std::string operation = Param("bind", index);
    Result<std::string> text = detail::ToCString(value, operation);
    if (!text.ok()) return text.error();
    return detail::Check(sqli_bind_string(stmt_, index, text->c_str()), conn_, operation);
}

Status Binder::Bind(std::size_t index, std::span<const std::uint8_t> value) {
    // libsqli rejects a null pointer even for an empty payload.
    static constexpr std::uint8_t kEmpty = 0;
    const std::uint8_t* data = value.empty() ? &kEmpty : value.data();
    return detail::Check(
        sqli_bind_bytes(stmt_, index, data, value.size()), conn_, Param("bind", index));
}

Status Binder::Bind(std::size_t index, const Decimal& value, const DecimalTarget& target) {
    Result<detail::NativeDecimal> native = detail::ToNative(value);
    if (!native.ok()) return native.error();
    sqli_decimal_target_t raw{};
    raw.precision = target.precision;
    raw.scale = target.scale;
    raw.floating_scale = target.floating_scale;
    return detail::Check(
        sqli_bind_decimal(stmt_, index, native->get(), &raw), conn_, Param("bind", index));
}

Status Binder::Bind(std::size_t index, const Date& value) {
    const sqli_date_t raw = detail::ToNative(value);
    return detail::Check(sqli_bind_date(stmt_, index, &raw), conn_, Param("bind", index));
}

Status Binder::Bind(std::size_t index,
                    const DateTime& value,
                    const std::optional<TemporalRange>& target) {
    Result<detail::NativeDateTime> native = detail::ToNative(value);
    if (!native.ok()) return native.error();
    const sqli_temporal_range_t raw = detail::ToNative(target.value_or(value.range()));
    return detail::Check(
        sqli_bind_datetime(stmt_, index, native->get(), &raw), conn_, Param("bind", index));
}

Status Binder::Bind(std::size_t index,
                    const Interval& value,
                    const std::optional<TemporalRange>& target,
                    std::optional<std::uint8_t> leading_precision) {
    Result<detail::NativeInterval> native = detail::ToNative(value);
    if (!native.ok()) return native.error();
    const TemporalRange range = target.value_or(value.range());
    const std::uint8_t leading = leading_precision.value_or(range.first == TemporalField::kFraction
                                                                ? std::uint8_t{0}
                                                                : kDefaultIntervalLeadingPrecision);
    const sqli_temporal_range_t raw = detail::ToNative(range);
    return detail::Check(sqli_bind_interval(stmt_, index, native->get(), &raw, leading),
                         conn_,
                         Param("bind", index));
}

Status Binder::Bind(std::size_t index, Timestamp value) {
    const sqli_timestamp_t raw = detail::ToNative(value);
    return detail::Check(sqli_bind_timestamp(stmt_, index, &raw), conn_, Param("bind", index));
}

Status Binder::Bind(std::size_t index, const Sblob& value) {
    return detail::Check(
        sqli_bind_sblob(stmt_, index, value.native()), conn_, Param("bind", index));
}

namespace {

template <class BindText>
Status BindTextWith(BindText bind, sqli_conn* conn, std::size_t index, std::string_view value) {
    const std::string operation = Param("bind", index);
    Result<std::string> text = detail::ToCString(value, operation);
    if (!text.ok()) return text.error();
    return detail::Check(bind(text->c_str()), conn, operation);
}

}  // namespace

Status Binder::BindDecimalText(std::size_t index, std::string_view value) {
    return BindTextWith(
        [this, index](const char* text) { return sqli_bind_decimal_string(stmt_, index, text); },
        conn_,
        index,
        value);
}

Status Binder::BindDateTimeText(std::size_t index, std::string_view value) {
    return BindTextWith(
        [this, index](const char* text) { return sqli_bind_datetime_string(stmt_, index, text); },
        conn_,
        index,
        value);
}

Status Binder::BindIntervalText(std::size_t index, std::string_view value) {
    return BindTextWith(
        [this, index](const char* text) { return sqli_bind_interval_string(stmt_, index, text); },
        conn_,
        index,
        value);
}

// --- BatchResult --------------------------------------------------------------------------

std::size_t BatchResult::size() const {
    return sqli_batch_result_count(handle_.get());
}

std::size_t BatchResult::success_count() const {
    return sqli_batch_result_success_count(handle_.get());
}

std::size_t BatchResult::error_count() const {
    return sqli_batch_result_error_count(handle_.get());
}

Result<BatchItem> BatchResult::item(std::size_t index) const {
    sqli_batch_item_result raw{};
    Status status =
        detail::Check(sqli_batch_result_item(handle_.get(), index, &raw), nullptr, "batch item");
    if (!status.ok()) return status.error();
    BatchItem item;
    item.status = detail::ToStatusCode(raw.status);
    item.rows_affected = raw.rows_affected;
    item.sqlcode = raw.sqlcode;
    item.isamcode = raw.isamcode;
    item.opcode = raw.opcode;
    item.message.assign(raw.message, strnlen(raw.message, sizeof(raw.message)));
    return item;
}

Result<std::vector<BatchItem>> BatchResult::items() const {
    std::vector<BatchItem> items;
    const std::size_t count = size();
    items.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        Result<BatchItem> entry = item(i);
        if (!entry.ok()) return entry.error();
        items.push_back(std::move(*entry));
    }
    return items;
}

// --- Statement ----------------------------------------------------------------------------

Status Statement::Execute() {
    return detail::Check(sqli_execute(handle_.get()), conn_, "execute");
}

Status Statement::ExecuteWithRetry(std::uint32_t max_retries) {
    return detail::Check(sqli_execute_with_retry(handle_.get(), max_retries), conn_, "execute");
}

Status Statement::ExecuteCancelable(CancelOperation& operation) {
    return detail::Check(
        sqli_execute_cancelable(handle_.get(), operation.native()), conn_, "execute cancelable");
}

Result<ResultSetRef> Statement::rows() const {
    sqli_result_t* result = sqli_stmt_result(handle_.get());
    if (result == nullptr) {
        return detail::MakeLocalError(StatusCode::kInvalidState, "statement", "not executed");
    }
    return ResultSetRef(result, conn_);
}

std::int64_t Statement::rows_affected() const {
    sqli_result_t* result = sqli_stmt_result(handle_.get());
    return result == nullptr ? 0 : sqli_result_rows_affected(result);
}

std::optional<ResultSetRef> Statement::generated_keys() const {
    sqli_result_t* keys = sqli_stmt_generated_keys(handle_.get());
    if (keys == nullptr) return std::nullopt;
    return ResultSetRef(keys, conn_);
}

Status Statement::AddBatch() {
    return detail::Check(sqli_stmt_batch_add(handle_.get()), conn_, "batch add");
}

void Statement::ClearBatch() noexcept {
    sqli_stmt_batch_clear(handle_.get());
}

std::size_t Statement::batch_size() const noexcept {
    return handle_ ? sqli_stmt_batch_size(handle_.get()) : 0;
}

Result<BatchResult> Statement::ExecuteBatch() {
    sqli_batch_result_t* raw = nullptr;
    const sqli_status status = sqli_stmt_batch_execute(handle_.get(), &raw);
    // A batch with failed rows still yields per-row results; they carry the failures.
    if (raw != nullptr) return BatchResult(detail::BatchResultHandle(raw));
    return detail::MakeError(status == SQLI_OK ? SQLI_ERR : status, conn_, "batch execute");
}

Result<Descriptor> Statement::DescribeColumns() const {
    sqli_descriptor_t* raw = nullptr;
    Status status = detail::Check(sqli_stmt_get_descriptor(handle_.get(), &raw), conn_, "describe");
    if (!status.ok()) return status.error();
    return Descriptor(detail::DescriptorHandle(raw));
}

Result<Descriptor> Statement::DescribeParameters() {
    sqli_descriptor_t* raw = nullptr;
    Status status = detail::Check(
        sqli_stmt_describe_parameters(handle_.get(), &raw), conn_, "describe parameters");
    if (!status.ok()) return status.error();
    return Descriptor(detail::DescriptorHandle(raw));
}

// --- CallableStatement --------------------------------------------------------------------

Binder CallableStatement::binder() const noexcept {
    return Binder(sqli_call_stmt(handle_.get()), conn_);
}

Status CallableStatement::SetMode(std::size_t index, ParamMode mode) {
    return detail::Check(
        sqli_call_set_param_mode(handle_.get(), index, static_cast<sqli_call_param_mode>(mode)),
        conn_,
        Param("set mode of", index));
}

Status CallableStatement::Execute() {
    return detail::Check(sqli_call_execute(handle_.get()), conn_, "call");
}

namespace {

template <class Native, class Getter>
Result<std::optional<Native>> ReadOutParameter(Getter getter,
                                               sqli_call* call,
                                               sqli_conn* conn,
                                               std::size_t index) {
    Native value{};
    bool is_null = false;
    Status status = detail::Check(getter(call, index, &value, &is_null), conn, Param("get", index));
    if (!status.ok()) return status.error();
    if (is_null) return std::optional<Native>();
    return std::optional<Native>(value);
}

}  // namespace

Result<std::optional<std::int64_t>> CallableStatement::GetInt64(std::size_t index) const {
    return ReadOutParameter<int64_t>(sqli_call_get_int64, handle_.get(), conn_, index);
}

Result<std::optional<double>> CallableStatement::GetDouble(std::size_t index) const {
    return ReadOutParameter<double>(sqli_call_get_double, handle_.get(), conn_, index);
}

Result<std::optional<std::string>> CallableStatement::GetString(std::size_t index) const {
    Result<std::optional<const char*>> value =
        ReadOutParameter<const char*>(sqli_call_get_string, handle_.get(), conn_, index);
    if (!value.ok()) return value.error();
    if (!value->has_value() || **value == nullptr) return std::optional<std::string>();
    return std::optional<std::string>(std::string(**value));  // copy the borrowed buffer
}

// --- InsertCursor -------------------------------------------------------------------------

Binder InsertCursor::binder() const noexcept {
    return Binder(sqli_insert_cursor_statement(handle_.get()), conn_);
}

Result<bool> InsertCursor::Put() {
    const sqli_status status = sqli_insert_cursor_put(handle_.get());
    if (status == SQLI_LIMIT_EXCEEDED) return false;
    if (status != SQLI_OK) return detail::MakeError(status, conn_, "insert cursor put");
    return true;
}

Result<InsertFlushResult> InsertCursor::Flush() {
    sqli_insert_flush_result raw{};
    Status status =
        detail::Check(sqli_insert_cursor_flush(handle_.get(), &raw), conn_, "insert cursor flush");
    if (!status.ok()) return status.error();
    InsertFlushResult result;
    result.submitted = raw.submitted;
    if (raw.rows_known) result.rows_inserted = raw.rows_inserted;
    return result;
}

}  // namespace sqlixx
