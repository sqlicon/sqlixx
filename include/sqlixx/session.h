// Connections: the operations of an open connection (Session), the owning Connection, and
// RAII transaction / savepoint guards.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "sqlixx/error.h"
#include "sqlixx/result.h"
#include "sqlixx/statement.h"
#include "sqlixx/types.h"

struct sqli_conn;

namespace sqlixx {

// Operations on an open connection, independent of who owns it (Connection or
// PooledConnection). Not copyable; pass it by reference.
//
// A connection is not thread safe: synchronize all use of one connection and of every
// result, statement and LOB handle created from it. Those objects borrow the connection and
// must be destroyed before it.
class Session {
 public:
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // --- Direct SQL -----------------------------------------------------------------------
    Result Query(std::string_view sql);
    Result Query(std::string_view sql, const QueryOptions& options);
    Result QueryWithRetry(std::string_view sql, std::uint32_t max_retries);
    // Executes a statement without result rows and returns the affected row count.
    std::int64_t Execute(std::string_view sql);
    // Streams rows without buffering the result; on_row returns false to stop early.
    // Returns the number of rows delivered. Exceptions thrown by on_row propagate.
    std::int64_t QueryStream(std::string_view sql,
                             const std::function<bool(const ResultRef&)>& on_row);
    // Executes several statements in one round trip, reporting each one.
    BatchResult ExecuteBatch(const std::vector<std::string>& statements);

    // --- Prepared statements --------------------------------------------------------------
    Statement Prepare(std::string_view sql);
    Statement PrepareWithRetry(std::string_view sql, std::uint32_t max_retries);
    Statement PrepareGeneratedKeys(std::string_view sql);
    CallableStatement PrepareCall(std::string_view sql);
    InsertCursor OpenInsertCursor(std::string_view sql, std::size_t buffer_bytes = 32 * 1024);

    // --- Transactions ---------------------------------------------------------------------
    // Prefer the Transaction guard below.
    void Begin();
    void Commit();
    void Rollback();
    bool in_transaction() const;
    void SetAutocommit(bool on);
    bool autocommit() const;
    void SetIsolation(Isolation level);
    Isolation isolation() const;
    // seconds >= 0: SET LOCK MODE TO WAIT seconds; negative: NOT WAIT.
    void SetLockWait(int seconds);

    // --- Behaviour ------------------------------------------------------------------------
    void SetTrimTrailingSpaces(bool enabled);
    bool trim_trailing_spaces() const;
    void SetStrictProtocol(bool enabled);
    bool strict_protocol() const;
    // Defaults for Query() without options.
    void SetCursorType(CursorType type);
    CursorType cursor_type() const;
    void SetHoldability(Holdability holdability);
    Holdability holdability() const;

    // --- Diagnostics ----------------------------------------------------------------------
    ErrorInfo last_error() const;
    bool last_error_retryable() const;
    ErrorClass last_error_class() const;
    RetryAdvice RecommendRetry(std::uint32_t attempt) const;

    sqli_conn* native() const noexcept { return conn_; }

 protected:
    explicit Session(sqli_conn* conn) noexcept : conn_(conn) {}
    ~Session() = default;

    sqli_conn* conn_;  // OWNERSHIP: borrowed here, owned by the derived class

    friend class Savepoint;
};

// An owned connection. Move-only. The destructor closes and frees it.
//
//   auto db = sqlixx::Connection::Open(params);
//   auto rows = db.Query("SELECT tabname FROM systables");
class Connection : public Session {
 public:
    // An unconnected handle.
    Connection();
    static Connection Open(const ConnectParams& params);
    // "informix+onsoctcp://host:9088/db?INFORMIXSERVER=ol_informix"
    static Connection OpenUri(std::string_view uri,
                              std::string_view username,
                              std::string_view password);

    Connection(Connection&& other) noexcept;
    Connection& operator=(Connection&& other) noexcept;
    ~Connection();

    void Connect(const ConnectParams& params);
    void ConnectUri(std::string_view uri, std::string_view username, std::string_view password);
    // Closes the session; the handle can connect again.
    void Close() noexcept;
};

// Begins a transaction and rolls it back on destruction unless Commit() was called.
//
//   sqlixx::Transaction tx(db);
//   db.Execute("UPDATE ...");
//   tx.Commit();
class Transaction {
 public:
    explicit Transaction(Session& session);
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction();

    void Commit();
    void Rollback();
    bool active() const noexcept { return active_; }

 private:
    Session& session_;
    bool active_ = true;
};

// A savepoint inside an open transaction. Rolls back to it on destruction unless Release()
// was called.
class Savepoint {
 public:
    Savepoint(Session& session, std::string name, bool unique = false);
    Savepoint(const Savepoint&) = delete;
    Savepoint& operator=(const Savepoint&) = delete;
    ~Savepoint();

    void Release();
    void Rollback();
    const std::string& name() const noexcept { return name_; }

 private:
    Session& session_;
    std::string name_;
    bool active_ = true;
};

}  // namespace sqlixx
