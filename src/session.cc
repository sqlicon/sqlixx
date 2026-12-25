#include "sqlixx/session.h"

#include <charconv>
#include <exception>
#include <limits>
#include <utility>

#include <libsqli/sqli.h>

#include "internal.h"
#include "params.h"

namespace sqlixx {

namespace {

constexpr int kStreamContinue = 0;
constexpr int kStreamStop = 1;

}  // namespace

// --- Direct SQL ---------------------------------------------------------------------------

Result<ResultSet> Session::Query(std::string_view sql) {
    Result<std::string> text = detail::ToCString(sql, "query");
    if (!text.ok()) return text.error();
    sqli_result_t* raw = nullptr;
    Status status = detail::Check(sqli_query(conn_, text->c_str(), &raw), conn_, "query");
    if (!status.ok()) return status.error();
    return ResultSet(detail::ResultHandle(raw), conn_);
}

Result<ResultSet> Session::Query(std::string_view sql, const QueryOptions& options) {
    Result<std::string> text = detail::ToCString(sql, "query");
    if (!text.ok()) return text.error();
    sqli_query_options raw_options{};
    raw_options.cursor_type = static_cast<sqli_cursor_type>(options.cursor_type);
    raw_options.holdability = static_cast<sqli_cursor_holdability>(options.holdability);
    sqli_result_t* raw = nullptr;
    Status status =
        detail::Check(sqli_query_ex(conn_, text->c_str(), &raw_options, &raw), conn_, "query");
    if (!status.ok()) return status.error();
    return ResultSet(detail::ResultHandle(raw), conn_);
}

Result<ResultSet> Session::QueryWithRetry(std::string_view sql, std::uint32_t max_retries) {
    Result<std::string> text = detail::ToCString(sql, "query");
    if (!text.ok()) return text.error();
    sqli_result_t* raw = nullptr;
    Status status = detail::Check(
        sqli_query_with_retry(conn_, text->c_str(), max_retries, &raw), conn_, "query");
    if (!status.ok()) return status.error();
    return ResultSet(detail::ResultHandle(raw), conn_);
}

Result<std::int64_t> Session::Execute(std::string_view sql) {
    Result<ResultSet> result = Query(sql);
    if (!result.ok()) return result.error();
    // Drain any rows so that the affected-row count is final.
    Status drained = result->ForEach([](const ResultSetRef&) { return OkStatus(); });
    if (!drained.ok()) return drained.error();
    return result->rows_affected();
}

Result<std::int64_t> Session::QueryStream(
    std::string_view sql, const std::function<Result<bool>(const ResultSetRef& row)>& on_row) {
    Result<std::string> text = detail::ToCString(sql, "query stream");
    if (!text.ok()) return text.error();
    struct Context {
        const std::function<Result<bool>(const ResultSetRef&)>* callback;
        sqli_conn_t* conn;
        std::optional<Error> failure;
        bool stopped;
    } context{&on_row, conn_, std::nullopt, false};
    // System boundary: the C library must not see a C++ exception.
    auto trampoline = [](sqli_result_t* row, void* opaque) -> int {
        auto* state = static_cast<Context*>(opaque);
        try {
            Result<bool> next = (*state->callback)(ResultSetRef(row, state->conn));
            if (!next.ok()) {
                state->failure = next.error();
            } else if (*next) {
                return kStreamContinue;
            } else {
                state->stopped = true;
            }
        } catch (const std::exception& e) {
            state->failure = Error(StatusCode::kError, std::string("row callback: ") + e.what());
        } catch (...) {
            state->failure = Error(StatusCode::kError, "row callback: unknown exception");
        }
        return kStreamStop;
    };
    int64_t rows = 0;
    const sqli_status status = sqli_query_stream(conn_, text->c_str(), trampoline, &context, &rows);
    if (context.failure) return *context.failure;
    // A callback asking to stop aborts the stream, which libsqli reports as SQLI_ERR.
    if (!context.stopped && status != SQLI_OK) {
        return detail::MakeError(status, conn_, "query stream");
    }
    return rows;
}

Result<BatchResult> Session::ExecuteBatch(const std::vector<std::string>& statements) {
    std::vector<std::string> texts;
    std::vector<const char*> pointers;
    texts.reserve(statements.size());
    pointers.reserve(statements.size());
    for (const std::string& sql : statements) {
        Result<std::string> text = detail::ToCString(sql, "batch");
        if (!text.ok()) return text.error();
        texts.push_back(std::move(*text));
        pointers.push_back(texts.back().c_str());
    }
    sqli_batch_result_t* raw = nullptr;
    const sqli_status status = sqli_batch_execute(conn_, pointers.data(), pointers.size(), &raw);
    // A batch with failed statements still yields per-statement results.
    if (raw != nullptr) return BatchResult(detail::BatchResultHandle(raw));
    return detail::MakeError(status == SQLI_OK ? SQLI_ERR : status, conn_, "batch execute");
}

// --- Prepared statements ------------------------------------------------------------------

namespace {

template <class Prepare>
Result<Statement> PrepareWith(Prepare prepare, sqli_conn* conn, std::string_view sql) {
    Result<std::string> text = detail::ToCString(sql, "prepare");
    if (!text.ok()) return text.error();
    sqli_stmt_t* raw = nullptr;
    int count = 0;
    Status status = detail::Check(prepare(text->c_str(), &count, &raw), conn, "prepare");
    if (!status.ok()) return status.error();
    return Statement(detail::StatementHandle(raw), conn, count);
}

}  // namespace

Result<Statement> Session::Prepare(std::string_view sql) {
    sqli_conn* conn = conn_;
    return PrepareWith(
        [conn](const char* text, int* count, sqli_stmt_t** out) {
            return sqli_prepare(conn, text, count, out);
        },
        conn,
        sql);
}

Result<Statement> Session::PrepareWithRetry(std::string_view sql, std::uint32_t max_retries) {
    sqli_conn* conn = conn_;
    return PrepareWith(
        [conn, max_retries](const char* text, int* count, sqli_stmt_t** out) {
            return sqli_prepare_with_retry(conn, text, max_retries, count, out);
        },
        conn,
        sql);
}

Result<Statement> Session::PrepareGeneratedKeys(std::string_view sql) {
    sqli_conn* conn = conn_;
    return PrepareWith(
        [conn](const char* text, int* count, sqli_stmt_t** out) {
            return sqli_prepare_generated_keys(conn, text, count, out);
        },
        conn,
        sql);
}

Result<CallableStatement> Session::PrepareCall(std::string_view sql) {
    Result<std::string> text = detail::ToCString(sql, "prepare call");
    if (!text.ok()) return text.error();
    sqli_call_t* raw = nullptr;
    int count = 0;
    Status status =
        detail::Check(sqli_call_prepare(conn_, text->c_str(), &count, &raw), conn_, "prepare call");
    if (!status.ok()) return status.error();
    return CallableStatement(detail::CallHandle(raw), conn_, count);
}

Result<InsertCursor> Session::OpenInsertCursor(std::string_view sql, std::size_t buffer_bytes) {
    Result<std::string> text = detail::ToCString(sql, "insert cursor");
    if (!text.ok()) return text.error();
    sqli_insert_cursor_t* raw = nullptr;
    Status status = detail::Check(sqli_insert_cursor_open(conn_, text->c_str(), buffer_bytes, &raw),
                                  conn_,
                                  "insert cursor open");
    if (!status.ok()) return status.error();
    return InsertCursor(detail::InsertCursorHandle(raw), conn_);
}

// --- Transactions -------------------------------------------------------------------------

Status Session::Begin() {
    return detail::Check(sqli_begin(conn_), conn_, "begin work");
}
Status Session::Commit() {
    return detail::Check(sqli_commit(conn_), conn_, "commit work");
}
Status Session::Rollback() {
    return detail::Check(sqli_rollback(conn_), conn_, "rollback work");
}
bool Session::in_transaction() const {
    return sqli_in_transaction(conn_);
}

Status Session::SetAutocommit(bool enabled) {
    return detail::Check(sqli_set_autocommit(conn_, enabled), conn_, "set autocommit");
}
bool Session::autocommit() const {
    return sqli_get_autocommit(conn_);
}

Status Session::SetIsolation(Isolation level) {
    return detail::Check(sqli_set_isolation_level(conn_, static_cast<sqli_isolation_level>(level)),
                         conn_,
                         "set isolation");
}
Isolation Session::isolation() const {
    return static_cast<Isolation>(sqli_get_isolation_level(conn_));
}

Status Session::SetLockWait(std::optional<std::chrono::seconds> wait) {
    // libsqli selects NOT WAIT with a negative value.
    constexpr int kNotWait = -1;
    int seconds = kNotWait;
    if (wait.has_value()) {
        if (wait->count() < 0 || wait->count() > std::numeric_limits<int>::max()) {
            return detail::MakeLocalError(
                StatusCode::kOutOfRange, "set lock mode", "wait must be 0..INT_MAX seconds");
        }
        seconds = static_cast<int>(wait->count());
    }
    return detail::Check(sqli_set_lock_wait(conn_, seconds), conn_, "set lock mode");
}

// --- Behaviour ----------------------------------------------------------------------------

Status Session::SetTrimTrailingSpaces(bool enabled) {
    return detail::Check(sqli_set_trim_trailing_spaces(conn_, enabled), conn_, "set trim");
}
bool Session::trim_trailing_spaces() const {
    return sqli_get_trim_trailing_spaces(conn_);
}

Status Session::SetStrictProtocol(bool enabled) {
    return detail::Check(sqli_set_strict_protocol(conn_, enabled), conn_, "set strict protocol");
}
bool Session::strict_protocol() const {
    return sqli_get_strict_protocol(conn_);
}

Status Session::SetCursorType(CursorType type) {
    return detail::Check(
        sqli_set_cursor_type(conn_, static_cast<sqli_cursor_type>(type)), conn_, "set cursor type");
}
CursorType Session::cursor_type() const {
    return static_cast<CursorType>(sqli_get_cursor_type(conn_));
}

Status Session::SetHoldability(Holdability holdability) {
    return detail::Check(
        sqli_set_cursor_holdability(conn_, static_cast<sqli_cursor_holdability>(holdability)),
        conn_,
        "set holdability");
}
Holdability Session::holdability() const {
    return static_cast<Holdability>(sqli_get_cursor_holdability(conn_));
}

// --- Diagnostics --------------------------------------------------------------------------

bool Session::last_error_retryable() const {
    return sqli_error_is_retryable(conn_);
}

Result<ErrorClass> Session::ClassifyLastError() const {
    sqli_error_class error_class = SQLI_ERROR_CLASS_NONE;
    bool retryable = false;
    Status status =
        detail::Check(sqli_error_classify(conn_, &error_class, &retryable), nullptr, "classify");
    if (!status.ok()) return status.error();
    return static_cast<ErrorClass>(error_class);
}

Result<RetryAdvice> Session::RecommendRetry(std::uint32_t attempt) const {
    bool should_retry = false;
    uint32_t delay_ms = 0;
    Status status = detail::Check(
        sqli_retry_recommend(conn_, attempt, &should_retry, &delay_ms), nullptr, "retry recommend");
    if (!status.ok()) return status.error();
    return RetryAdvice{should_retry, std::chrono::milliseconds(delay_ms)};
}

// --- Connection ---------------------------------------------------------------------------

namespace {

Result<detail::ConnectionHandle> CreateConnection() {
    sqli_conn_t* raw = nullptr;
    Status status = detail::Check(sqli_create(&raw), nullptr, "create connection");
    if (!status.ok()) return status.error();
    return detail::ConnectionHandle(raw);
}

}  // namespace

Connection::Connection(detail::ConnectionHandle handle) noexcept
    : Session(handle.get()), handle_(std::move(handle)) {}

Connection::Connection(Connection&& other) noexcept
    : Session(other.handle_.get()), handle_(std::move(other.handle_)) {
    other.Rebind(nullptr);
}

Connection& Connection::operator=(Connection&& other) noexcept {
    handle_ = std::move(other.handle_);
    Rebind(handle_.get());
    other.Rebind(nullptr);
    return *this;
}

Result<Connection> Connection::Open(const ConnectParams& params) {
    Status valid = detail::ValidateConnectParams(params);
    if (!valid.ok()) return valid.error();
    Result<detail::ConnectionHandle> handle = CreateConnection();
    if (!handle.ok()) return handle.error();
    const detail::NativeConnectParams native(params);
    Status connected =
        detail::Check(sqli_connect(handle->get(), native.get()), handle->get(), "connect");
    if (!connected.ok()) return connected.error();
    return Connection(std::move(*handle));
}

Result<Connection> Connection::OpenUri(std::string_view uri,
                                       std::string_view username,
                                       std::string_view password) {
    Result<std::string> uri_text = detail::ToCString(uri, "connect");
    if (!uri_text.ok()) return uri_text.error();
    Result<std::string> user = detail::ToCString(username, "connect");
    if (!user.ok()) return user.error();
    Result<std::string> secret = detail::ToCString(password, "connect");
    if (!secret.ok()) return secret.error();
    Result<detail::ConnectionHandle> handle = CreateConnection();
    if (!handle.ok()) return handle.error();
    Status connected = detail::Check(
        sqli_connect_uri(handle->get(), uri_text->c_str(), user->c_str(), secret->c_str()),
        handle->get(),
        "connect");
    if (!connected.ok()) return connected.error();
    return Connection(std::move(*handle));
}

// --- Transaction --------------------------------------------------------------------------

Result<Transaction> Transaction::Begin(Session& session) {
    Status begun = session.Begin();
    if (!begun.ok()) return begun.error();
    return Transaction(session);
}

Transaction::Transaction(Transaction&& other) noexcept
    : session_(std::exchange(other.session_, nullptr)) {}

Transaction::~Transaction() {
    if (session_ == nullptr) return;
    // Best effort: a destructor cannot report failure. If the rollback fails (e.g. a broken
    // connection) the server rolls the transaction back when the session ends.
    (void)session_->Rollback();
}

Status Transaction::Commit() {
    if (session_ == nullptr) {
        return detail::MakeLocalError(StatusCode::kInvalidState, "commit", "transaction finished");
    }
    return std::exchange(session_, nullptr)->Commit();
}

Status Transaction::Rollback() {
    if (session_ == nullptr) {
        return detail::MakeLocalError(
            StatusCode::kInvalidState, "rollback", "transaction finished");
    }
    return std::exchange(session_, nullptr)->Rollback();
}

// --- Savepoint ----------------------------------------------------------------------------

namespace {

bool IsIdentifier(std::string_view name) {
    if (name.empty()) return false;
    const auto is_letter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    };
    if (!is_letter(name.front()) && name.front() != '_') return false;
    for (char c : name) {
        if (!is_letter(c) && !(c >= '0' && c <= '9') && c != '_') return false;
    }
    return true;
}

}  // namespace

Result<Savepoint> Savepoint::Set(Session& session, std::string name, bool unique) {
    if (!IsIdentifier(name)) {
        return detail::MakeLocalError(
            StatusCode::kInvalidArgument, "savepoint", "name is not an SQL identifier");
    }
    Status set = detail::Check(
        sqli_savepoint_set(session.native(), name.c_str(), unique), session.native(), "savepoint");
    if (!set.ok()) return set.error();
    return Savepoint(session, std::move(name));
}

Savepoint::Savepoint(Savepoint&& other) noexcept
    : session_(std::exchange(other.session_, nullptr)), name_(std::move(other.name_)) {}

Savepoint::~Savepoint() {
    if (session_ == nullptr) return;
    // Best effort, see Transaction::~Transaction.
    (void)sqli_savepoint_rollback(session_->native(), name_.c_str());
}

Status Savepoint::Release() {
    if (session_ == nullptr) {
        return detail::MakeLocalError(StatusCode::kInvalidState, "release", "savepoint finished");
    }
    sqli_conn* conn = std::exchange(session_, nullptr)->native();
    return detail::Check(sqli_savepoint_release(conn, name_.c_str()), conn, "release savepoint");
}

Status Savepoint::Rollback() {
    if (session_ == nullptr) {
        return detail::MakeLocalError(StatusCode::kInvalidState, "rollback", "savepoint finished");
    }
    sqli_conn* conn = std::exchange(session_, nullptr)->native();
    return detail::Check(
        sqli_savepoint_rollback(conn, name_.c_str()), conn, "rollback to savepoint");
}

}  // namespace sqlixx
