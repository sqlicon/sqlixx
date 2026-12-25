#include "sqlixx/session.h"

#include <exception>
#include <utility>

#include <libsqli/sqli.h>

#include "internal.h"

namespace sqlixx {

namespace {

const char* OrNull(const std::string& text) {
    return text.empty() ? nullptr : text.c_str();
}

sqli_conn_t* Valid(sqli_conn_t* conn) {
    if (conn == nullptr) throw Error(Status::kInvalidState, "connection: moved-from");
    return conn;
}

}  // namespace

// --- Direct SQL ---------------------------------------------------------------------------

Result Session::Query(std::string_view sql) {
    const std::string text = detail::CString(sql, "query");
    sqli_result_t* result = nullptr;
    detail::Check(sqli_query(Valid(conn_), text.c_str(), &result), conn_, "query");
    return Result(result, conn_);
}

Result Session::Query(std::string_view sql, const QueryOptions& options) {
    const std::string text = detail::CString(sql, "query");
    sqli_query_options raw{};
    raw.cursor_type = static_cast<sqli_cursor_type>(options.cursor_type);
    raw.holdability = static_cast<sqli_cursor_holdability>(options.holdability);
    sqli_result_t* result = nullptr;
    detail::Check(sqli_query_ex(Valid(conn_), text.c_str(), &raw, &result), conn_, "query");
    return Result(result, conn_);
}

Result Session::QueryWithRetry(std::string_view sql, std::uint32_t max_retries) {
    const std::string text = detail::CString(sql, "query");
    sqli_result_t* result = nullptr;
    detail::Check(
        sqli_query_with_retry(Valid(conn_), text.c_str(), max_retries, &result), conn_, "query");
    return Result(result, conn_);
}

std::int64_t Session::Execute(std::string_view sql) {
    Result result = Query(sql);
    while (result.Next()) {
    }
    return result.rows_affected();
}

std::int64_t Session::QueryStream(std::string_view sql,
                                  const std::function<bool(const ResultRef&)>& on_row) {
    const std::string text = detail::CString(sql, "query");
    struct Context {
        const std::function<bool(const ResultRef&)>* callback;
        sqli_conn_t* conn;
        std::exception_ptr error;
        bool stopped;
    } context{&on_row, conn_, nullptr, false};
    auto trampoline = [](sqli_result_t* row, void* ctx) -> int {
        auto* state = static_cast<Context*>(ctx);
        try {
            if ((*state->callback)(ResultRef(row, state->conn))) return 0;
            state->stopped = true;
        } catch (...) {
            state->error = std::current_exception();
        }
        return 1;
    };
    int64_t rows = 0;
    sqli_status status = sqli_query_stream(Valid(conn_), text.c_str(), trampoline, &context, &rows);
    if (context.error) std::rethrow_exception(context.error);
    // A callback asking to stop aborts the stream, which libsqli reports as SQLI_ERR.
    if (!context.stopped) detail::Check(status, conn_, "query stream");
    return rows;
}

BatchResult Session::ExecuteBatch(const std::vector<std::string>& statements) {
    std::vector<std::string> texts;
    std::vector<const char*> pointers;
    texts.reserve(statements.size());
    pointers.reserve(statements.size());
    for (const std::string& sql : statements) {
        texts.push_back(detail::CString(sql, "batch"));
        pointers.push_back(texts.back().c_str());
    }
    sqli_batch_result_t* batch = nullptr;
    sqli_status status = sqli_batch_execute(Valid(conn_), pointers.data(), pointers.size(), &batch);
    if (batch != nullptr) return BatchResult(batch);
    detail::Throw(status == SQLI_OK ? SQLI_ERR : status, conn_, "batch execute");
}

// --- Prepared statements ------------------------------------------------------------------

Statement Session::Prepare(std::string_view sql) {
    const std::string text = detail::CString(sql, "prepare");
    sqli_stmt_t* stmt = nullptr;
    int count = 0;
    detail::Check(sqli_prepare(Valid(conn_), text.c_str(), &count, &stmt), conn_, "prepare");
    return Statement(stmt, conn_, count);
}

Statement Session::PrepareWithRetry(std::string_view sql, std::uint32_t max_retries) {
    const std::string text = detail::CString(sql, "prepare");
    sqli_stmt_t* stmt = nullptr;
    int count = 0;
    detail::Check(sqli_prepare_with_retry(Valid(conn_), text.c_str(), max_retries, &count, &stmt),
                  conn_,
                  "prepare");
    return Statement(stmt, conn_, count);
}

Statement Session::PrepareGeneratedKeys(std::string_view sql) {
    const std::string text = detail::CString(sql, "prepare");
    sqli_stmt_t* stmt = nullptr;
    int count = 0;
    detail::Check(
        sqli_prepare_generated_keys(Valid(conn_), text.c_str(), &count, &stmt), conn_, "prepare");
    return Statement(stmt, conn_, count);
}

CallableStatement Session::PrepareCall(std::string_view sql) {
    const std::string text = detail::CString(sql, "prepare call");
    sqli_call_t* call = nullptr;
    int count = 0;
    detail::Check(
        sqli_call_prepare(Valid(conn_), text.c_str(), &count, &call), conn_, "prepare call");
    return CallableStatement(call, conn_, count);
}

InsertCursor Session::OpenInsertCursor(std::string_view sql, std::size_t buffer_bytes) {
    const std::string text = detail::CString(sql, "insert cursor");
    sqli_insert_cursor_t* cursor = nullptr;
    detail::Check(sqli_insert_cursor_open(Valid(conn_), text.c_str(), buffer_bytes, &cursor),
                  conn_,
                  "insert cursor open");
    return InsertCursor(cursor, conn_);
}

// --- Transactions -------------------------------------------------------------------------

void Session::Begin() {
    detail::Check(sqli_begin(Valid(conn_)), conn_, "begin work");
}
void Session::Commit() {
    detail::Check(sqli_commit(Valid(conn_)), conn_, "commit work");
}
void Session::Rollback() {
    detail::Check(sqli_rollback(Valid(conn_)), conn_, "rollback work");
}
bool Session::in_transaction() const {
    return sqli_in_transaction(Valid(conn_));
}

void Session::SetAutocommit(bool on) {
    detail::Check(sqli_set_autocommit(Valid(conn_), on), conn_, "set autocommit");
}
bool Session::autocommit() const {
    return sqli_get_autocommit(Valid(conn_));
}

void Session::SetIsolation(Isolation level) {
    detail::Check(sqli_set_isolation_level(Valid(conn_), static_cast<sqli_isolation_level>(level)),
                  conn_,
                  "set isolation");
}
Isolation Session::isolation() const {
    return static_cast<Isolation>(sqli_get_isolation_level(Valid(conn_)));
}

void Session::SetLockWait(int seconds) {
    detail::Check(sqli_set_lock_wait(Valid(conn_), seconds), conn_, "set lock mode");
}

// --- Behaviour ----------------------------------------------------------------------------

void Session::SetTrimTrailingSpaces(bool enabled) {
    detail::Check(sqli_set_trim_trailing_spaces(Valid(conn_), enabled), conn_, "set trim");
}
bool Session::trim_trailing_spaces() const {
    return sqli_get_trim_trailing_spaces(Valid(conn_));
}

void Session::SetStrictProtocol(bool enabled) {
    detail::Check(sqli_set_strict_protocol(Valid(conn_), enabled), conn_, "set strict protocol");
}
bool Session::strict_protocol() const {
    return sqli_get_strict_protocol(Valid(conn_));
}

void Session::SetCursorType(CursorType type) {
    detail::Check(sqli_set_cursor_type(Valid(conn_), static_cast<sqli_cursor_type>(type)),
                  conn_,
                  "set cursor type");
}
CursorType Session::cursor_type() const {
    return static_cast<CursorType>(sqli_get_cursor_type(Valid(conn_)));
}

void Session::SetHoldability(Holdability holdability) {
    detail::Check(sqli_set_cursor_holdability(Valid(conn_),
                                              static_cast<sqli_cursor_holdability>(holdability)),
                  conn_,
                  "set holdability");
}
Holdability Session::holdability() const {
    return static_cast<Holdability>(sqli_get_cursor_holdability(Valid(conn_)));
}

// --- Diagnostics --------------------------------------------------------------------------

ErrorInfo Session::last_error() const {
    return detail::ReadErrorInfo(conn_);
}

bool Session::last_error_retryable() const {
    return sqli_error_is_retryable(Valid(conn_));
}

ErrorClass Session::last_error_class() const {
    sqli_error_class error_class = SQLI_ERROR_CLASS_NONE;
    bool retryable = false;
    detail::Check(sqli_error_classify(Valid(conn_), &error_class, &retryable), nullptr, "classify");
    return static_cast<ErrorClass>(error_class);
}

RetryAdvice Session::RecommendRetry(std::uint32_t attempt) const {
    RetryAdvice advice;
    detail::Check(
        sqli_retry_recommend(Valid(conn_), attempt, &advice.should_retry, &advice.delay_ms),
        nullptr,
        "retry recommend");
    return advice;
}

// --- Connection ---------------------------------------------------------------------------

namespace {

sqli_conn_t* CreateConnection() {
    sqli_conn_t* conn = nullptr;
    detail::Check(sqli_create(&conn), nullptr, "create connection");
    return conn;
}

}  // namespace

Connection::Connection() : Session(CreateConnection()) {}

Connection Connection::Open(const ConnectParams& params) {
    Connection connection;
    connection.Connect(params);
    return connection;
}

Connection Connection::OpenUri(std::string_view uri,
                               std::string_view username,
                               std::string_view password) {
    Connection connection;
    connection.ConnectUri(uri, username, password);
    return connection;
}

Connection::Connection(Connection&& other) noexcept
    : Session(std::exchange(other.conn_, nullptr)) {}

Connection& Connection::operator=(Connection&& other) noexcept {
    std::swap(conn_, other.conn_);
    return *this;
}

Connection::~Connection() {
    sqli_destroy(conn_);
}

void Connection::Connect(const ConnectParams& params) {
    sqli_connect_params raw{};
    raw.server = OrNull(params.server);
    raw.hostname = OrNull(params.hostname);
    raw.service = OrNull(params.service);
    raw.database = OrNull(params.database);
    raw.username = OrNull(params.username);
    raw.password = OrNull(params.password);
    raw.client_locale = OrNull(params.client_locale);
    raw.db_locale = OrNull(params.db_locale);
    raw.ssl_enable = params.ssl_enable;
    raw.ssl_verify_peer = params.ssl_verify_peer;
    raw.ssl_ca_file = OrNull(params.ssl_ca_file);
    detail::Check(sqli_connect(Valid(conn_), &raw), conn_, "connect");
}

void Connection::ConnectUri(std::string_view uri,
                            std::string_view username,
                            std::string_view password) {
    const std::string uri_text = detail::CString(uri, "connect");
    const std::string user = detail::CString(username, "connect");
    const std::string secret = detail::CString(password, "connect");
    detail::Check(sqli_connect_uri(Valid(conn_), uri_text.c_str(), user.c_str(), secret.c_str()),
                  conn_,
                  "connect");
}

void Connection::Close() noexcept {
    sqli_close(conn_);
}

// --- Transaction --------------------------------------------------------------------------

Transaction::Transaction(Session& session) : session_(session) {
    session_.Begin();
}

Transaction::~Transaction() {
    if (!active_) return;
    try {
        session_.Rollback();
    } catch (...) {
        // A failed rollback (e.g. a broken connection) leaves nothing to do here; the server
        // rolls the transaction back when the session ends.
    }
}

void Transaction::Commit() {
    if (!active_) throw Error(Status::kInvalidState, "transaction: already finished");
    active_ = false;
    session_.Commit();
}

void Transaction::Rollback() {
    if (!active_) throw Error(Status::kInvalidState, "transaction: already finished");
    active_ = false;
    session_.Rollback();
}

// --- Savepoint ----------------------------------------------------------------------------

Savepoint::Savepoint(Session& session, std::string name, bool unique)
    : session_(session), name_(detail::CString(name, "savepoint")) {
    detail::Check(sqli_savepoint_set(Valid(session_.conn_), name_.c_str(), unique),
                  session_.conn_,
                  "savepoint");
}

Savepoint::~Savepoint() {
    if (!active_) return;
    sqli_savepoint_rollback(session_.conn_, name_.c_str());
}

void Savepoint::Release() {
    if (!active_) throw Error(Status::kInvalidState, "savepoint: already finished");
    active_ = false;
    detail::Check(sqli_savepoint_release(Valid(session_.conn_), name_.c_str()),
                  session_.conn_,
                  "release savepoint");
}

void Savepoint::Rollback() {
    if (!active_) throw Error(Status::kInvalidState, "savepoint: already finished");
    active_ = false;
    detail::Check(sqli_savepoint_rollback(Valid(session_.conn_), name_.c_str()),
                  session_.conn_,
                  "rollback to savepoint");
}

}  // namespace sqlixx
