// Prepared, callable and buffered-insert statements.
#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "sqlixx/decimal.h"
#include "sqlixx/descriptor.h"
#include "sqlixx/error.h"
#include "sqlixx/result.h"
#include "sqlixx/temporal.h"

struct sqli_stmt;
struct sqli_conn;
struct sqli_batch_result;
struct sqli_call;
struct sqli_insert_cursor;

namespace sqlixx {

class Sblob;
class CancelOperation;

// Parameter binding and execution on a statement the caller does not own (the base of
// Statement, and the binding surface of CallableStatement and InsertCursor).
//
// Parameter indices are zero-based. Bindings copy their input, so the bound value may be
// destroyed right after the call. A failed bind keeps the previous binding.
class StatementRef {
 public:
    StatementRef(sqli_stmt* stmt, sqli_conn* conn) noexcept : stmt_(stmt), conn_(conn) {}

    // --- Binding ------------------------------------------------------------------------
    StatementRef& BindNull(std::size_t index);
    // Typed NULL for parameters whose type the server cannot infer.
    template <class T>
    StatementRef& BindNull(std::size_t index);

    StatementRef& Bind(std::size_t index, std::nullptr_t) { return BindNull(index); }
    StatementRef& Bind(std::size_t index, std::nullopt_t) { return BindNull(index); }
    // bool binds BOOLEAN; other integers bind INT or INT8 depending on their range.
    template <std::integral T>
    StatementRef& Bind(std::size_t index, T value);
    template <std::floating_point T>
    StatementRef& Bind(std::size_t index, T value) {
        return BindDouble(index, static_cast<double>(value));
    }
    // Text in the connection's client locale. Embedded NUL characters are rejected.
    StatementRef& Bind(std::size_t index, std::string_view value);
    StatementRef& Bind(std::size_t index, const char* value) {
        return Bind(index, std::string_view(value));
    }
    StatementRef& Bind(std::size_t index, std::span<const std::uint8_t> value);
    StatementRef& Bind(std::size_t index, const Bytes& value) {
        return Bind(index, std::span<const std::uint8_t>(value));
    }
    StatementRef& Bind(std::size_t index,
                       const Decimal& value,
                       const DecimalTarget& target = DecimalTarget::Floating());
    StatementRef& Bind(std::size_t index, const Date& value);
    // The target qualifier defaults to the value's own range; a NULL value has none, so it
    // needs an explicit target. An interval's leading precision
    // defaults to 9 digits (0 for FRACTION TO FRACTION).
    StatementRef& Bind(std::size_t index,
                       const DateTime& value,
                       const std::optional<TemporalRange>& target = std::nullopt);
    StatementRef& Bind(std::size_t index,
                       const Interval& value,
                       const std::optional<TemporalRange>& target = std::nullopt,
                       std::optional<std::uint8_t> leading_precision = std::nullopt);
    StatementRef& Bind(std::size_t index, const Timestamp& value);
    StatementRef& Bind(std::size_t index, const Sblob& value);
    template <class T>
    StatementRef& Bind(std::size_t index, const std::optional<T>& value) {
        return value ? Bind(index, *value) : BindNull<T>(index);
    }

    // Binds the arguments to parameters 0, 1, 2, ...
    template <class... Args>
    StatementRef& BindAll(Args&&... args) {
        std::size_t index = 0;
        (Bind(index++, std::forward<Args>(args)), ...);
        return *this;
    }

    // Text conveniences converted by the server.
    StatementRef& BindDecimalText(std::size_t index, std::string_view value);
    StatementRef& BindDateTimeText(std::size_t index, std::string_view value);
    StatementRef& BindIntervalText(std::size_t index, std::string_view value);

    sqli_stmt* native() const noexcept { return stmt_; }
    sqli_conn* connection() const noexcept { return conn_; }

 protected:
    StatementRef& BindInt(std::size_t index, std::int32_t value);
    StatementRef& BindInt64(std::size_t index, std::int64_t value);
    StatementRef& BindBool(std::size_t index, bool value);
    StatementRef& BindDouble(std::size_t index, double value);
    StatementRef& BindNullInt(std::size_t index);
    StatementRef& BindNullInt64(std::size_t index);
    StatementRef& BindNullDouble(std::size_t index);

    sqli_stmt* stmt_;  // OWNERSHIP: borrowed here, owned by Statement / CallableStatement
    sqli_conn* conn_;  // OWNERSHIP: borrowed
};

struct BatchItem {
    Status status = Status::kOk;
    std::int64_t rows_affected = 0;  // valid when status == kOk
    int sqlcode = 0;
    int isamcode = 0;
    std::uint16_t opcode = 0;
    std::string message;
};

// Per-statement outcome of a statement or SQL batch. Move-only.
class BatchResult {
 public:
    explicit BatchResult(sqli_batch_result* adopted) noexcept : batch_(adopted) {}
    BatchResult(BatchResult&& other) noexcept;
    BatchResult& operator=(BatchResult&& other) noexcept;
    BatchResult(const BatchResult&) = delete;
    BatchResult& operator=(const BatchResult&) = delete;
    ~BatchResult();

    std::size_t size() const;
    std::size_t success_count() const;
    std::size_t error_count() const;
    BatchItem item(std::size_t index) const;
    std::vector<BatchItem> items() const;

 private:
    sqli_batch_result* batch_;  // OWNERSHIP: owned
};

// An owned prepared statement. Move-only; must not outlive its connection.
//
//   auto stmt = db.Prepare("SELECT name FROM customer WHERE id = ?");
//   stmt.Execute(42);
//   for (const auto& row : stmt.result()) ...
class Statement : public StatementRef {
 public:
    Statement(sqli_stmt* adopted, sqli_conn* conn, int param_count) noexcept
        : StatementRef(adopted, conn), param_count_(param_count) {}
    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    ~Statement();

    // Number of '?' markers, counted locally from the SQL text.
    int param_count() const noexcept { return param_count_; }

    // Executes with the current bindings.
    Statement& Execute();
    // Binds the arguments to parameters 0..n-1, then executes.
    template <class... Args>
        requires(sizeof...(Args) > 0)
    Statement& Execute(Args&&... args) {
        BindAll(std::forward<Args>(args)...);
        return Execute();
    }
    // Retries transient failures following the library's retry recommendation.
    Statement& ExecuteWithRetry(std::uint32_t max_retries);
    // Prepared DML that another thread may cancel through `operation`. Unlike the other calls
    // this does not throw for execution failures: it returns the status, and
    // operation.Snapshot() tells whether the DML ran, was interrupted or is unknown.
    Status ExecuteCancelable(CancelOperation& operation);
    // Executes DML and returns the number of affected rows.
    template <class... Args>
    std::int64_t Update(Args&&... args) {
        if constexpr (sizeof...(Args) > 0) BindAll(std::forward<Args>(args)...);
        Execute();
        return rows_affected();
    }

    // Result of the last execution; throws Error(kInvalidState) if there is none.
    ResultRef result() const;
    // Advances the result of the last execution; false at the end.
    bool Next();
    std::int64_t rows_affected() const;
    // Rows of generated columns for statements prepared with Session::PrepareGeneratedKeys.
    std::optional<ResultRef> generated_keys() const;

    // --- Batches --------------------------------------------------------------------------
    // Snapshots the current bindings as one batch row.
    Statement& AddBatch();
    void ClearBatch() noexcept;
    std::size_t batch_size() const noexcept;
    BatchResult ExecuteBatch();

    // --- Metadata -------------------------------------------------------------------------
    Descriptor descriptor() const;  // result columns
    // Asks the server for the parameter types (requires no open cursor).
    Descriptor DescribeParameters();

    // Closes the server statement early; the destructor does it otherwise.
    void Close() noexcept;

 private:
    int param_count_;
};

enum class ParamMode { kIn = 0, kOut = 1, kInOut = 2 };

// A stored procedure / function call: "EXECUTE PROCEDURE p(?, ?)". Move-only.
class CallableStatement {
 public:
    CallableStatement(sqli_call* adopted, sqli_conn* conn, int param_count) noexcept;
    CallableStatement(CallableStatement&& other) noexcept;
    CallableStatement& operator=(CallableStatement&& other) noexcept;
    CallableStatement(const CallableStatement&) = delete;
    CallableStatement& operator=(const CallableStatement&) = delete;
    ~CallableStatement();

    int param_count() const noexcept { return param_count_; }
    StatementRef& parameters() noexcept { return params_; }
    template <class... Args>
    CallableStatement& Bind(std::size_t index, Args&&... args) {
        params_.Bind(index, std::forward<Args>(args)...);
        return *this;
    }
    CallableStatement& SetMode(std::size_t index, ParamMode mode);
    CallableStatement& Execute();

    std::optional<std::int64_t> GetInt64(std::size_t index) const;
    std::optional<double> GetDouble(std::size_t index) const;
    std::optional<std::string> GetString(std::size_t index) const;

 private:
    sqli_call* call_;  // OWNERSHIP: owned
    StatementRef params_;
    int param_count_;
};

struct InsertFlushResult {
    std::size_t submitted = 0;
    std::optional<std::int64_t> rows_inserted;  // empty when the server count is unknown
};

// Buffered INSERT cursor (PUT/FLUSH) for INTEGER, SMALLINT and CHAR columns. Move-only.
// Unflushed rows are discarded on destruction.
class InsertCursor {
 public:
    InsertCursor(sqli_insert_cursor* adopted, sqli_conn* conn) noexcept;
    InsertCursor(InsertCursor&& other) noexcept;
    InsertCursor& operator=(InsertCursor&& other) noexcept;
    InsertCursor(const InsertCursor&) = delete;
    InsertCursor& operator=(const InsertCursor&) = delete;
    ~InsertCursor();

    StatementRef& parameters() noexcept { return params_; }
    template <class... Args>
    InsertCursor& BindAll(Args&&... args) {
        params_.BindAll(std::forward<Args>(args)...);
        return *this;
    }
    // Buffers the current bindings as one row. Returns false when the buffer is full: Flush()
    // and put the row again.
    bool Put();
    InsertFlushResult Flush();

 private:
    sqli_insert_cursor* cursor_;  // OWNERSHIP: owned
    StatementRef params_;
};

// --- Template definitions -----------------------------------------------------------------

template <std::integral T>
StatementRef& StatementRef::Bind(std::size_t index, T value) {
    if constexpr (std::same_as<T, bool>) {
        return BindBool(index, value);
    } else if constexpr (std::is_signed_v<T> && sizeof(T) <= sizeof(std::int32_t)) {
        return BindInt(index, static_cast<std::int32_t>(value));
    } else if constexpr (std::is_unsigned_v<T> && sizeof(T) < sizeof(std::int32_t)) {
        return BindInt(index, static_cast<std::int32_t>(value));
    } else if constexpr (std::is_signed_v<T>) {
        return BindInt64(index, static_cast<std::int64_t>(value));
    } else {
        if (value > static_cast<T>(std::numeric_limits<std::int64_t>::max())) {
            throw Error(Status::kOutOfRange, "unsigned parameter exceeds INT8");
        }
        return BindInt64(index, static_cast<std::int64_t>(value));
    }
}

template <class T>
StatementRef& StatementRef::BindNull(std::size_t index) {
    if constexpr (std::same_as<T, bool> || !std::integral<T>) {
        if constexpr (std::floating_point<T>) {
            return BindNullDouble(index);
        } else {
            return BindNull(index);
        }
    } else if constexpr (sizeof(T) < sizeof(std::int32_t) ||
                         (std::is_signed_v<T> && sizeof(T) == sizeof(std::int32_t))) {
        return BindNullInt(index);
    } else {
        return BindNullInt64(index);
    }
}

}  // namespace sqlixx
