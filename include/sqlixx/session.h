// Connections: the operations of an open connection (Session), the owning Connection, and
// transaction / savepoint guards.
#ifndef SQLIXX_SESSION_H_
#define SQLIXX_SESSION_H_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sqlixx/handles.h"
#include "sqlixx/result.h"
#include "sqlixx/result_set.h"
#include "sqlixx/statement.h"
#include "sqlixx/types.h"

namespace sqlixx {

// Client buffer of an insert cursor when none is given.
inline constexpr std::size_t kDefaultInsertCursorBufferBytes = 32 * 1024;

// Operations on an open connection, independent of its owner (Connection or
// PooledConnection). Passed by reference; neither copyable nor movable on its own.
//
// A connection is not thread safe: synchronize all use of one connection and of every result
// set, statement and LOB handle created from it. Those objects borrow the connection and
// must be destroyed before it.
class Session {
 public:
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // --- Direct SQL -----------------------------------------------------------------------
    [[nodiscard]] Result<ResultSet> Query(std::string_view sql);
    [[nodiscard]] Result<ResultSet> Query(std::string_view sql, const QueryOptions& options);
    [[nodiscard]] Result<ResultSet> QueryWithRetry(std::string_view sql, std::uint32_t max_retries);
    // Executes a statement without result rows and returns the affected row count.
    [[nodiscard]] Result<std::int64_t> Execute(std::string_view sql);
    // Streams rows without buffering the result. `on_row` returns true to continue, false to
    // stop early, or an error to abort. Returns the number of rows delivered.
    [[nodiscard]] Result<std::int64_t> QueryStream(
        std::string_view sql, const std::function<Result<bool>(const ResultSetRef& row)>& on_row);
    // Executes several statements in one round trip and reports each one.
    [[nodiscard]] Result<BatchResult> ExecuteBatch(const std::vector<std::string>& statements);

    // --- Prepared statements --------------------------------------------------------------
    [[nodiscard]] Result<Statement> Prepare(std::string_view sql);
    [[nodiscard]] Result<Statement> PrepareWithRetry(std::string_view sql,
                                                     std::uint32_t max_retries);
    [[nodiscard]] Result<Statement> PrepareGeneratedKeys(std::string_view sql);
    [[nodiscard]] Result<CallableStatement> PrepareCall(std::string_view sql);
    [[nodiscard]] Result<InsertCursor> OpenInsertCursor(
        std::string_view sql, std::size_t buffer_bytes = kDefaultInsertCursorBufferBytes);

    // --- Transactions (prefer the Transaction guard) --------------------------------------
    [[nodiscard]] Status Begin();
    [[nodiscard]] Status Commit();
    [[nodiscard]] Status Rollback();
    [[nodiscard]] bool in_transaction() const;
    [[nodiscard]] Status SetAutocommit(bool enabled);
    [[nodiscard]] bool autocommit() const;
    [[nodiscard]] Status SetIsolation(Isolation level);
    [[nodiscard]] Isolation isolation() const;
    // SET LOCK MODE TO WAIT `wait` seconds; std::nullopt selects NOT WAIT.
    [[nodiscard]] Status SetLockWait(std::optional<std::chrono::seconds> wait);

    // --- Behaviour ------------------------------------------------------------------------
    [[nodiscard]] Status SetTrimTrailingSpaces(bool enabled);
    [[nodiscard]] bool trim_trailing_spaces() const;
    [[nodiscard]] Status SetStrictProtocol(bool enabled);
    [[nodiscard]] bool strict_protocol() const;
    // Defaults for Query() without options.
    [[nodiscard]] Status SetCursorType(CursorType type);
    [[nodiscard]] CursorType cursor_type() const;
    [[nodiscard]] Status SetHoldability(Holdability holdability);
    [[nodiscard]] Holdability holdability() const;

    // --- Diagnostics of the last failed operation -----------------------------------------
    [[nodiscard]] bool last_error_retryable() const;
    [[nodiscard]] Result<ErrorClass> ClassifyLastError() const;
    [[nodiscard]] Result<RetryAdvice> RecommendRetry(std::uint32_t attempt) const;

    [[nodiscard]] sqli_conn* native() const noexcept { return conn_; }

 protected:
    // `conn` must not be null.
    explicit Session(sqli_conn* conn) noexcept : conn_(conn) {}
    ~Session() = default;
    void Rebind(sqli_conn* conn) noexcept { conn_ = conn; }

 private:
    sqli_conn* conn_;  // OWNERSHIP: borrowed, owned by the derived class
};

// An owned, open connection. Move-only; the destructor closes it.
//
//   Result<Connection> db = Connection::Open(params);
//   if (!db.ok()) return db.error();
//   Result<ResultSet> tables = db->Query(kListTablesSql);
class Connection : public Session {
 public:
    // Validates `params` (hostname, service as a TCP port, database, username) and connects.
    [[nodiscard]] static Result<Connection> Open(const ConnectParams& params);
    // "informix+onsoctcp://host:9088/db?INFORMIXSERVER=ol_informix"
    [[nodiscard]] static Result<Connection> OpenUri(std::string_view uri,
                                                    std::string_view username,
                                                    std::string_view password);

    Connection(Connection&& other) noexcept;
    Connection& operator=(Connection&& other) noexcept;
    ~Connection() = default;

 private:
    explicit Connection(detail::ConnectionHandle handle) noexcept;

    detail::ConnectionHandle handle_;
};

// Begins a transaction; rolls it back on destruction unless Commit() or Rollback() was called.
// A rollback in the destructor cannot report failure; call Rollback() to observe it.
//
//   Result<Transaction> tx = Transaction::Begin(db);
//   ...
//   return tx->Commit();
class Transaction {
 public:
    [[nodiscard]] static Result<Transaction> Begin(Session& session);
    Transaction(Transaction&& other) noexcept;
    Transaction& operator=(Transaction&&) = delete;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction();

    [[nodiscard]] Status Commit();
    [[nodiscard]] Status Rollback();
    [[nodiscard]] bool active() const noexcept { return session_ != nullptr; }

 private:
    explicit Transaction(Session& session) noexcept : session_(&session) {}

    Session* session_;  // OWNERSHIP: borrowed; null once finished
};

// A savepoint inside an open transaction; rolls back to it on destruction unless Release() or
// Rollback() was called.
class Savepoint {
 public:
    // Savepoint names follow SQL identifier rules (letters, digits, '_').
    [[nodiscard]] static Result<Savepoint> Set(Session& session,
                                               std::string name,
                                               bool unique = false);
    Savepoint(Savepoint&& other) noexcept;
    Savepoint& operator=(Savepoint&&) = delete;
    Savepoint(const Savepoint&) = delete;
    Savepoint& operator=(const Savepoint&) = delete;
    ~Savepoint();

    [[nodiscard]] Status Release();
    [[nodiscard]] Status Rollback();
    [[nodiscard]] const std::string& name() const noexcept { return name_; }

 private:
    Savepoint(Session& session, std::string name) noexcept
        : session_(&session), name_(std::move(name)) {}

    Session* session_;  // OWNERSHIP: borrowed; null once finished
    std::string name_;
};

}  // namespace sqlixx

#endif  // SQLIXX_SESSION_H_
