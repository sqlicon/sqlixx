#include "sqlixx/statement.h"

#include <cstring>
#include <utility>

#include <libsqli/sqli.h>
#include <libsqli/sqli_cancel.h>
#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_sblob.h>
#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "sqlixx/cancel.h"
#include "sqlixx/sblob.h"
#include "temporal_internal.h"

namespace sqlixx {

namespace {

std::string Param(const char* what, std::size_t index) {
    return std::string(what) + " parameter " + std::to_string(index);
}

sqli_stmt_t* Valid(sqli_stmt_t* stmt) {
    if (stmt == nullptr) throw Error(Status::kInvalidState, "statement: moved-from or closed");
    return stmt;
}

}  // namespace

// --- Binding ------------------------------------------------------------------------------

StatementRef& StatementRef::BindNull(std::size_t index) {
    detail::Check(sqli_bind_null(Valid(stmt_), index), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindNullInt(std::size_t index) {
    detail::Check(sqli_bind_null_int(Valid(stmt_), index), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindNullInt64(std::size_t index) {
    detail::Check(sqli_bind_null_int64(Valid(stmt_), index), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindNullDouble(std::size_t index) {
    detail::Check(sqli_bind_null_double(Valid(stmt_), index), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindInt(std::size_t index, std::int32_t value) {
    detail::Check(sqli_bind_int(Valid(stmt_), index, value), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindInt64(std::size_t index, std::int64_t value) {
    detail::Check(sqli_bind_int64(Valid(stmt_), index, value), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindBool(std::size_t index, bool value) {
    detail::Check(sqli_bind_bool(Valid(stmt_), index, value), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindDouble(std::size_t index, double value) {
    detail::Check(sqli_bind_double(Valid(stmt_), index, value), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index, std::string_view value) {
    const std::string what = Param("bind", index);
    const std::string text = detail::CString(value, what);
    detail::Check(sqli_bind_string(Valid(stmt_), index, text.c_str()), conn_, what);
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index, std::span<const std::uint8_t> value) {
    // libsqli rejects a null pointer even for an empty payload.
    static const std::uint8_t kEmpty = 0;
    const std::uint8_t* data = value.empty() ? &kEmpty : value.data();
    detail::Check(
        sqli_bind_bytes(Valid(stmt_), index, data, value.size()), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index,
                                 const Decimal& value,
                                 const DecimalTarget& target) {
    sqli_decimal_target_t raw{};
    raw.precision = target.precision;
    raw.scale = target.scale;
    raw.floating_scale = target.floating_scale;
    detail::Check(
        sqli_bind_decimal(Valid(stmt_), index, value.native(), &raw), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index, const Date& value) {
    const sqli_date_t raw = detail::ToNative(value);
    detail::Check(sqli_bind_date(Valid(stmt_), index, &raw), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index,
                                 const DateTime& value,
                                 const std::optional<TemporalRange>& target) {
    if (!target && value.is_null()) {
        throw Error(Status::kInvalidArgument,
                    Param("bind", index) + ": a NULL DATETIME needs an explicit target qualifier");
    }
    const sqli_temporal_range_t raw = detail::ToNative(target ? *target : value.range());
    detail::Check(
        sqli_bind_datetime(Valid(stmt_), index, value.native(), &raw), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index,
                                 const Interval& value,
                                 const std::optional<TemporalRange>& target,
                                 std::optional<std::uint8_t> leading_precision) {
    if (!target && value.is_null()) {
        throw Error(Status::kInvalidArgument,
                    Param("bind", index) + ": a NULL INTERVAL needs an explicit target qualifier");
    }
    const TemporalRange range = target ? *target : value.range();
    const std::uint8_t leading = leading_precision.value_or(
        range.first == TemporalField::kFraction ? std::uint8_t{0} : std::uint8_t{9});
    const sqli_temporal_range_t raw = detail::ToNative(range);
    detail::Check(sqli_bind_interval(Valid(stmt_), index, value.native(), &raw, leading),
                  conn_,
                  Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index, const Timestamp& value) {
    const sqli_timestamp_t raw = detail::ToNative(value);
    detail::Check(sqli_bind_timestamp(Valid(stmt_), index, &raw), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::Bind(std::size_t index, const Sblob& value) {
    detail::Check(
        sqli_bind_sblob(Valid(stmt_), index, value.native()), conn_, Param("bind", index));
    return *this;
}

StatementRef& StatementRef::BindDecimalText(std::size_t index, std::string_view value) {
    const std::string what = Param("bind", index);
    const std::string text = detail::CString(value, what);
    detail::Check(sqli_bind_decimal_string(Valid(stmt_), index, text.c_str()), conn_, what);
    return *this;
}

StatementRef& StatementRef::BindDateTimeText(std::size_t index, std::string_view value) {
    const std::string what = Param("bind", index);
    const std::string text = detail::CString(value, what);
    detail::Check(sqli_bind_datetime_string(Valid(stmt_), index, text.c_str()), conn_, what);
    return *this;
}

StatementRef& StatementRef::BindIntervalText(std::size_t index, std::string_view value) {
    const std::string what = Param("bind", index);
    const std::string text = detail::CString(value, what);
    detail::Check(sqli_bind_interval_string(Valid(stmt_), index, text.c_str()), conn_, what);
    return *this;
}

// --- BatchResult --------------------------------------------------------------------------

BatchResult::BatchResult(BatchResult&& other) noexcept
    : batch_(std::exchange(other.batch_, nullptr)) {}

BatchResult& BatchResult::operator=(BatchResult&& other) noexcept {
    std::swap(batch_, other.batch_);
    return *this;
}

BatchResult::~BatchResult() {
    sqli_batch_result_destroy(batch_);
}

std::size_t BatchResult::size() const {
    return sqli_batch_result_count(batch_);
}

std::size_t BatchResult::success_count() const {
    return sqli_batch_result_success_count(batch_);
}

std::size_t BatchResult::error_count() const {
    return sqli_batch_result_error_count(batch_);
}

BatchItem BatchResult::item(std::size_t index) const {
    sqli_batch_item_result raw{};
    detail::Check(sqli_batch_result_item(batch_, index, &raw), nullptr, "batch item");
    BatchItem item;
    item.status = detail::ToStatus(raw.status);
    item.rows_affected = raw.rows_affected;
    item.sqlcode = raw.sqlcode;
    item.isamcode = raw.isamcode;
    item.opcode = raw.opcode;
    item.message.assign(raw.message, strnlen(raw.message, sizeof(raw.message)));
    return item;
}

std::vector<BatchItem> BatchResult::items() const {
    std::vector<BatchItem> items;
    const std::size_t count = size();
    items.reserve(count);
    for (std::size_t i = 0; i < count; ++i) items.push_back(item(i));
    return items;
}

// --- Statement ----------------------------------------------------------------------------

Statement::Statement(Statement&& other) noexcept
    : StatementRef(std::exchange(other.stmt_, nullptr), other.conn_),
      param_count_(other.param_count_) {}

Statement& Statement::operator=(Statement&& other) noexcept {
    std::swap(stmt_, other.stmt_);
    std::swap(conn_, other.conn_);
    std::swap(param_count_, other.param_count_);
    return *this;
}

Statement::~Statement() {
    sqli_stmt_destroy(stmt_);
}

Statement& Statement::Execute() {
    detail::Check(sqli_execute(Valid(stmt_)), conn_, "execute");
    return *this;
}

Statement& Statement::ExecuteWithRetry(std::uint32_t max_retries) {
    detail::Check(sqli_execute_with_retry(Valid(stmt_), max_retries), conn_, "execute");
    return *this;
}

Status Statement::ExecuteCancelable(CancelOperation& operation) {
    // The outcome, including cancellation, is reported by the operation's snapshot; only
    // misuse of the API is turned into an exception here.
    sqli_status status = sqli_execute_cancelable(Valid(stmt_), operation.native());
    if (status == SQLI_INVALID_ARGUMENT || status == SQLI_UNSUPPORTED) {
        detail::Throw(status, conn_, "execute cancelable");
    }
    return detail::ToStatus(status);
}

ResultRef Statement::result() const {
    sqli_result_t* result = sqli_stmt_result(Valid(stmt_));
    if (result == nullptr) throw Error(Status::kInvalidState, "statement: no result, not executed");
    return ResultRef(result, conn_);
}

bool Statement::Next() {
    sqli_status status = sqli_stmt_fetch(Valid(stmt_));
    if (status == SQLI_EOF) return false;
    detail::Check(status, conn_, "fetch");
    return true;
}

std::int64_t Statement::rows_affected() const {
    return sqli_result_rows_affected(sqli_stmt_result(Valid(stmt_)));
}

std::optional<ResultRef> Statement::generated_keys() const {
    sqli_result_t* keys = sqli_stmt_generated_keys(Valid(stmt_));
    if (keys == nullptr) return std::nullopt;
    return ResultRef(keys, conn_);
}

Statement& Statement::AddBatch() {
    detail::Check(sqli_stmt_batch_add(Valid(stmt_)), conn_, "batch add");
    return *this;
}

void Statement::ClearBatch() noexcept {
    sqli_stmt_batch_clear(stmt_);
}

std::size_t Statement::batch_size() const noexcept {
    return stmt_ == nullptr ? 0 : sqli_stmt_batch_size(stmt_);
}

BatchResult Statement::ExecuteBatch() {
    sqli_batch_result_t* batch = nullptr;
    sqli_status status = sqli_stmt_batch_execute(Valid(stmt_), &batch);
    // A batch with failed rows still yields per-row results; keep them for inspection.
    if (batch != nullptr) return BatchResult(batch);
    detail::Throw(status == SQLI_OK ? SQLI_ERR : status, conn_, "batch execute");
}

Descriptor Statement::descriptor() const {
    sqli_descriptor_t* descriptor = nullptr;
    detail::Check(sqli_stmt_get_descriptor(Valid(stmt_), &descriptor), conn_, "describe");
    return Descriptor(descriptor);
}

Descriptor Statement::DescribeParameters() {
    sqli_descriptor_t* descriptor = nullptr;
    detail::Check(
        sqli_stmt_describe_parameters(Valid(stmt_), &descriptor), conn_, "describe parameters");
    return Descriptor(descriptor);
}

void Statement::Close() noexcept {
    sqli_stmt_close(stmt_);
}

// --- CallableStatement --------------------------------------------------------------------

CallableStatement::CallableStatement(sqli_call* adopted, sqli_conn* conn, int param_count) noexcept
    : call_(adopted), params_(sqli_call_stmt(adopted), conn), param_count_(param_count) {}

CallableStatement::CallableStatement(CallableStatement&& other) noexcept
    : call_(std::exchange(other.call_, nullptr)),
      params_(std::exchange(other.params_, StatementRef(nullptr, nullptr))),
      param_count_(other.param_count_) {}

CallableStatement& CallableStatement::operator=(CallableStatement&& other) noexcept {
    std::swap(call_, other.call_);
    std::swap(params_, other.params_);
    std::swap(param_count_, other.param_count_);
    return *this;
}

CallableStatement::~CallableStatement() {
    sqli_call_destroy(call_);
}

namespace {

sqli_call_t* Valid(sqli_call_t* call) {
    if (call == nullptr) throw Error(Status::kInvalidState, "call: moved-from");
    return call;
}

}  // namespace

CallableStatement& CallableStatement::SetMode(std::size_t index, ParamMode mode) {
    detail::Check(
        sqli_call_set_param_mode(Valid(call_), index, static_cast<sqli_call_param_mode>(mode)),
        params_.connection(),
        Param("set mode of", index));
    return *this;
}

CallableStatement& CallableStatement::Execute() {
    detail::Check(sqli_call_execute(Valid(call_)), params_.connection(), "call");
    return *this;
}

std::optional<std::int64_t> CallableStatement::GetInt64(std::size_t index) const {
    int64_t value = 0;
    bool null = false;
    detail::Check(sqli_call_get_int64(Valid(call_), index, &value, &null),
                  params_.connection(),
                  Param("get", index));
    if (null) return std::nullopt;
    return value;
}

std::optional<double> CallableStatement::GetDouble(std::size_t index) const {
    double value = 0;
    bool null = false;
    detail::Check(sqli_call_get_double(Valid(call_), index, &value, &null),
                  params_.connection(),
                  Param("get", index));
    if (null) return std::nullopt;
    return value;
}

std::optional<std::string> CallableStatement::GetString(std::size_t index) const {
    const char* value = nullptr;
    bool null = false;
    detail::Check(sqli_call_get_string(Valid(call_), index, &value, &null),
                  params_.connection(),
                  Param("get", index));
    if (null || value == nullptr) return std::nullopt;
    return std::string(value);  // copy: the library buffer is borrowed
}

// --- InsertCursor -------------------------------------------------------------------------

InsertCursor::InsertCursor(sqli_insert_cursor* adopted, sqli_conn* conn) noexcept
    : cursor_(adopted), params_(sqli_insert_cursor_statement(adopted), conn) {}

InsertCursor::InsertCursor(InsertCursor&& other) noexcept
    : cursor_(std::exchange(other.cursor_, nullptr)),
      params_(std::exchange(other.params_, StatementRef(nullptr, nullptr))) {}

InsertCursor& InsertCursor::operator=(InsertCursor&& other) noexcept {
    std::swap(cursor_, other.cursor_);
    std::swap(params_, other.params_);
    return *this;
}

InsertCursor::~InsertCursor() {
    sqli_insert_cursor_destroy(cursor_);
}

bool InsertCursor::Put() {
    if (cursor_ == nullptr) throw Error(Status::kInvalidState, "insert cursor: moved-from");
    sqli_status status = sqli_insert_cursor_put(cursor_);
    if (status == SQLI_LIMIT_EXCEEDED) return false;
    detail::Check(status, params_.connection(), "insert cursor put");
    return true;
}

InsertFlushResult InsertCursor::Flush() {
    if (cursor_ == nullptr) throw Error(Status::kInvalidState, "insert cursor: moved-from");
    sqli_insert_flush_result raw{};
    detail::Check(
        sqli_insert_cursor_flush(cursor_, &raw), params_.connection(), "insert cursor flush");
    InsertFlushResult result;
    result.submitted = raw.submitted;
    if (raw.rows_known) result.rows_inserted = raw.rows_inserted;
    return result;
}

}  // namespace sqlixx
