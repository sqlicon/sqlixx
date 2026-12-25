// Prepared, callable and buffered-insert statements.
#ifndef SQLIXX_STATEMENT_H_
#define SQLIXX_STATEMENT_H_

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
#include "sqlixx/handles.h"
#include "sqlixx/result.h"
#include "sqlixx/result_set.h"
#include "sqlixx/temporal.h"

namespace sqlixx {

class CancelOperation;
class Sblob;

// Leading precision of an INTERVAL parameter when none is given (the Informix maximum); ranges
// that start at FRACTION have no leading field and use 0.
inline constexpr std::uint8_t kDefaultIntervalLeadingPrecision = 9;

// Parameter binding on a statement the caller does not own. It is the binding surface of
// Statement, CallableStatement and InsertCursor.
//
// Parameter indices are zero-based. Bindings copy their input. A failed bind keeps the
// previous binding.
class Binder {
 public:
    // `stmt` and `conn` must not be null.
    Binder(sqli_stmt* stmt, sqli_conn* conn) noexcept : stmt_(stmt), conn_(conn) {}

    [[nodiscard]] Status BindNull(std::size_t index);
    // bool binds BOOLEAN; other integers bind INT or INT8 depending on their width. An
    // unsigned 64-bit value above INT8's range is kOutOfRange.
    template <std::integral T>
    [[nodiscard]] Status Bind(std::size_t index, T value);
    template <std::floating_point T>
    [[nodiscard]] Status Bind(std::size_t index, T value) {
        return BindDouble(index, static_cast<double>(value));
    }
    // Text in the connection's client locale; embedded NUL characters are kInvalidArgument.
    [[nodiscard]] Status Bind(std::size_t index, std::string_view value);
    [[nodiscard]] Status Bind(std::size_t index, const char* value) {
        return Bind(index, std::string_view(value));
    }
    [[nodiscard]] Status Bind(std::size_t index, const std::string& value) {
        return Bind(index, std::string_view(value));
    }
    [[nodiscard]] Status Bind(std::size_t index, std::span<const std::uint8_t> value);
    [[nodiscard]] Status Bind(std::size_t index, const Bytes& value) {
        return Bind(index, std::span<const std::uint8_t>(value));
    }
    [[nodiscard]] Status Bind(std::size_t index,
                              const Decimal& value,
                              const DecimalTarget& target = DecimalTarget::Floating());
    [[nodiscard]] Status Bind(std::size_t index, const Date& value);
    // The target qualifier defaults to the value's own range.
    [[nodiscard]] Status Bind(std::size_t index,
                              const DateTime& value,
                              const std::optional<TemporalRange>& target = std::nullopt);
    [[nodiscard]] Status Bind(std::size_t index,
                              const Interval& value,
                              const std::optional<TemporalRange>& target = std::nullopt,
                              std::optional<std::uint8_t> leading_precision = std::nullopt);
    [[nodiscard]] Status Bind(std::size_t index, Timestamp value);
    [[nodiscard]] Status Bind(std::size_t index, const Sblob& value);
    // std::nullopt binds SQL NULL (typed for integers and floating point).
    template <class T>
    [[nodiscard]] Status Bind(std::size_t index, const std::optional<T>& value);
    [[nodiscard]] Status Bind(std::size_t index, std::nullopt_t) { return BindNull(index); }

    // Binds the arguments to parameters 0, 1, 2, ...; stops at the first failure.
    template <class... Args>
    [[nodiscard]] Status BindAll(const Args&... args);

    // Text conveniences converted by the server.
    [[nodiscard]] Status BindDecimalText(std::size_t index, std::string_view value);
    [[nodiscard]] Status BindDateTimeText(std::size_t index, std::string_view value);
    [[nodiscard]] Status BindIntervalText(std::size_t index, std::string_view value);

    [[nodiscard]] sqli_stmt* native() const noexcept { return stmt_; }

 private:
    [[nodiscard]] Status BindInt(std::size_t index, std::int32_t value);
    [[nodiscard]] Status BindInt64(std::size_t index, std::int64_t value);
    [[nodiscard]] Status BindBool(std::size_t index, bool value);
    [[nodiscard]] Status BindDouble(std::size_t index, double value);
    [[nodiscard]] Status BindNullInt(std::size_t index);
    [[nodiscard]] Status BindNullInt64(std::size_t index);
    [[nodiscard]] Status BindNullDouble(std::size_t index);
    [[nodiscard]] Status UnsignedOutOfRange(std::size_t index) const;
    template <class T>
    [[nodiscard]] Status BindTypedNull(std::size_t index);
    template <class First, class... Rest>
    [[nodiscard]] Status BindFrom(std::size_t index, const First& first, const Rest&... rest);

    sqli_stmt* stmt_;  // OWNERSHIP: borrowed
    sqli_conn* conn_;  // OWNERSHIP: borrowed, used for diagnostics
};

struct BatchItem {
    StatusCode status = StatusCode::kOk;
    std::int64_t rows_affected = 0;  // valid when status is kOk
    int sqlcode = 0;
    int isamcode = 0;
    std::uint16_t opcode = 0;
    std::string message;
};

// Per-statement outcome of a statement or SQL batch. Move-only.
class BatchResult {
 public:
    // Takes over `handle`, which must not be null.
    explicit BatchResult(detail::BatchResultHandle handle) noexcept : handle_(std::move(handle)) {}

    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] std::size_t success_count() const;
    [[nodiscard]] std::size_t error_count() const;
    [[nodiscard]] Result<BatchItem> item(std::size_t index) const;
    [[nodiscard]] Result<std::vector<BatchItem>> items() const;

 private:
    detail::BatchResultHandle handle_;
};

// An owned prepared statement. Move-only; it must not outlive its connection.
//
//   Result<Statement> select = db.Prepare(kSelectCustomerSql);
//   if (!select.ok()) return select.error();
//   if (Status s = select->Execute(customer_id); !s.ok()) return s;
class Statement {
 public:
    // Takes over `handle`, which must not be null.
    Statement(detail::StatementHandle handle, sqli_conn* conn, int param_count) noexcept
        : handle_(std::move(handle)), conn_(conn), param_count_(param_count) {}
    Statement(Statement&&) noexcept = default;
    Statement& operator=(Statement&&) noexcept = default;

    // Number of '?' markers, counted locally from the SQL text.
    [[nodiscard]] int param_count() const noexcept { return param_count_; }
    [[nodiscard]] Binder binder() const noexcept { return Binder(handle_.get(), conn_); }

    // Executes with the current bindings.
    [[nodiscard]] Status Execute();
    // Binds the arguments to parameters 0..n-1, then executes.
    template <class... Args>
        requires(sizeof...(Args) > 0)
    [[nodiscard]] Status Execute(const Args&... args);
    // Retries transient failures following libsqli's retry recommendation.
    [[nodiscard]] Status ExecuteWithRetry(std::uint32_t max_retries);
    // Executes DML and returns the number of affected rows.
    template <class... Args>
    [[nodiscard]] Result<std::int64_t> Update(const Args&... args);
    // Prepared DML that another thread may cancel through `operation`. On failure,
    // operation.Snapshot() tells whether the DML ran, was interrupted or is unknown.
    [[nodiscard]] Status ExecuteCancelable(CancelOperation& operation);

    // Rows of the last execution; kInvalidState before the first one.
    [[nodiscard]] Result<ResultSetRef> rows() const;
    [[nodiscard]] std::int64_t rows_affected() const;
    // Generated columns for statements prepared with Session::PrepareGeneratedKeys.
    [[nodiscard]] std::optional<ResultSetRef> generated_keys() const;

    // --- Batches --------------------------------------------------------------------------
    // Snapshots the current bindings as one batch row.
    [[nodiscard]] Status AddBatch();
    void ClearBatch() noexcept;
    [[nodiscard]] std::size_t batch_size() const noexcept;
    [[nodiscard]] Result<BatchResult> ExecuteBatch();

    // --- Metadata -------------------------------------------------------------------------
    [[nodiscard]] Result<Descriptor> DescribeColumns() const;
    // Asks the server for the parameter types (requires no open cursor).
    [[nodiscard]] Result<Descriptor> DescribeParameters();

 private:
    detail::StatementHandle handle_;
    sqli_conn* conn_;  // OWNERSHIP: borrowed
    int param_count_;
};

enum class ParamMode { kIn = 0, kOut = 1, kInOut = 2 };

// A stored procedure or function call, e.g. "EXECUTE PROCEDURE p(?, ?)". Move-only.
class CallableStatement {
 public:
    // Takes over `handle`, which must not be null.
    CallableStatement(detail::CallHandle handle, sqli_conn* conn, int param_count) noexcept
        : handle_(std::move(handle)), conn_(conn), param_count_(param_count) {}
    CallableStatement(CallableStatement&&) noexcept = default;
    CallableStatement& operator=(CallableStatement&&) noexcept = default;

    [[nodiscard]] int param_count() const noexcept { return param_count_; }
    [[nodiscard]] Binder binder() const noexcept;
    [[nodiscard]] Status SetMode(std::size_t index, ParamMode mode);
    [[nodiscard]] Status Execute();

    [[nodiscard]] Result<std::optional<std::int64_t>> GetInt64(std::size_t index) const;
    [[nodiscard]] Result<std::optional<double>> GetDouble(std::size_t index) const;
    [[nodiscard]] Result<std::optional<std::string>> GetString(std::size_t index) const;

 private:
    detail::CallHandle handle_;
    sqli_conn* conn_;  // OWNERSHIP: borrowed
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
    // Takes over `handle`, which must not be null.
    InsertCursor(detail::InsertCursorHandle handle, sqli_conn* conn) noexcept
        : handle_(std::move(handle)), conn_(conn) {}
    InsertCursor(InsertCursor&&) noexcept = default;
    InsertCursor& operator=(InsertCursor&&) noexcept = default;

    [[nodiscard]] Binder binder() const noexcept;
    // Buffers the current bindings as one row. false means the buffer is full: Flush() and
    // put the row again.
    [[nodiscard]] Result<bool> Put();
    [[nodiscard]] Result<InsertFlushResult> Flush();

 private:
    detail::InsertCursorHandle handle_;
    sqli_conn* conn_;  // OWNERSHIP: borrowed
};

// --- Template definitions -----------------------------------------------------------------

template <std::integral T>
Status Binder::Bind(std::size_t index, T value) {
    if constexpr (std::same_as<T, bool>) {
        return BindBool(index, value);
    } else if constexpr (std::is_signed_v<T> && sizeof(T) <= sizeof(std::int32_t)) {
        return BindInt(index, static_cast<std::int32_t>(value));
    } else if constexpr (std::is_unsigned_v<T> && sizeof(T) < sizeof(std::int32_t)) {
        return BindInt(index, static_cast<std::int32_t>(value));
    } else if constexpr (std::is_signed_v<T>) {
        return BindInt64(index, static_cast<std::int64_t>(value));
    } else {
        constexpr auto kInt64Max =
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        if (static_cast<std::uint64_t>(value) > kInt64Max) return UnsignedOutOfRange(index);
        return BindInt64(index, static_cast<std::int64_t>(value));
    }
}

template <class T>
Status Binder::BindTypedNull(std::size_t index) {
    if constexpr (std::floating_point<T>) {
        return BindNullDouble(index);
    } else if constexpr (!std::integral<T> || std::same_as<T, bool>) {
        return BindNull(index);
    } else if constexpr (sizeof(T) < sizeof(std::int32_t) ||
                         (std::is_signed_v<T> && sizeof(T) == sizeof(std::int32_t))) {
        return BindNullInt(index);
    } else {
        return BindNullInt64(index);
    }
}

template <class T>
Status Binder::Bind(std::size_t index, const std::optional<T>& value) {
    if (!value.has_value()) return BindTypedNull<T>(index);
    return Bind(index, *value);
}

template <class First, class... Rest>
Status Binder::BindFrom(std::size_t index, const First& first, const Rest&... rest) {
    Status status = Bind(index, first);
    if (!status.ok()) return status;
    if constexpr (sizeof...(Rest) > 0) {
        return BindFrom(index + 1, rest...);
    } else {
        return OkStatus();
    }
}

template <class... Args>
Status Binder::BindAll(const Args&... args) {
    if constexpr (sizeof...(Args) == 0) {
        return OkStatus();
    } else {
        return BindFrom(0, args...);
    }
}

template <class... Args>
    requires(sizeof...(Args) > 0)
Status Statement::Execute(const Args&... args) {
    Status bound = binder().BindAll(args...);
    if (!bound.ok()) return bound;
    return Execute();
}

template <class... Args>
Result<std::int64_t> Statement::Update(const Args&... args) {
    Status bound = binder().BindAll(args...);
    if (!bound.ok()) return bound.error();
    Status executed = Execute();
    if (!executed.ok()) return executed.error();
    return rows_affected();
}

}  // namespace sqlixx

#endif  // SQLIXX_STATEMENT_H_
