# sqlixx

A C++20 RAII wrapper around [libsqli](https://github.com/sqlicon/libsqli), the C11 client for the
Informix SQLI wire protocol. It needs no Informix CSDK.

- Every libsqli handle has exactly one owner (`std::unique_ptr` with a libsqli deleter):
  connections, pools and their leases, result sets, statements, batches, descriptors,
  Smart-LOBs and cancellation handles.
- No exceptions. Every fallible call returns `sqlixx::Result<T>` or `sqlixx::Status`, whose
  `Error` carries the status code, a message naming the failed operation and the server's
  SQLCODE, ISAM code and SQLSTATE. Objects are created by factories (`Connection::Open`,
  `Pool::Create`, `Transaction::Begin`, ...), so there are no half-initialized objects.
- SQL NULL comes back as `std::optional`. Values are plain, validated C++ types: exact
  `Decimal`, `Date` (`std::chrono::year_month_day`), `DateTime`, `Interval`, `Timestamp`
  (`std::chrono::sys_time<microseconds>`) and `Bytes`.
- The public headers do not include libsqli. Its C API is linked privately; handle classes have
  a `native()` accessor as an escape hatch.

```cpp
#include <sqlixx/sqlixx.h>

constexpr std::string_view kInsertOrderSql = R"SQL(
    INSERT INTO orders (customer, total, due)
    VALUES (?, ?, ?)
)SQL";

constexpr std::string_view kOrderTotalsSql = R"SQL(
    SELECT total
      FROM orders
     WHERE customer = ?
)SQL";

sqlixx::Status PlaceOrder(const sqlixx::ConnectParams& params) {
    sqlixx::Result<sqlixx::Connection> db = sqlixx::Connection::Open(params);
    if (!db.ok()) return db.error();

    sqlixx::Result<sqlixx::Decimal> total = sqlixx::Decimal::Parse("199.95");
    if (!total.ok()) return total.error();
    sqlixx::Result<sqlixx::Date> due = sqlixx::Date::FromYmd(2026, 12, 31);
    if (!due.ok()) return due.error();

    // Transactions roll back unless committed.
    sqlixx::Result<sqlixx::Transaction> tx = sqlixx::Transaction::Begin(*db);
    if (!tx.ok()) return tx.error();

    // Prepared statements: zero-based parameters, bindings are copied.
    sqlixx::Result<sqlixx::Statement> insert = db->Prepare(kInsertOrderSql);
    if (!insert.ok()) return insert.error();
    if (sqlixx::Status s = insert->Execute(42, *total, *due); !s.ok()) return s;

    sqlixx::Result<sqlixx::Statement> select = db->Prepare(kOrderTotalsSql);
    if (!select.ok()) return select.error();
    if (sqlixx::Status s = select->Execute(42); !s.ok()) return s;
    sqlixx::Result<sqlixx::ResultSetRef> rows = select->rows();
    if (!rows.ok()) return rows.error();
    sqlixx::Status read = rows->ForEach([](const sqlixx::ResultSetRef& row) -> sqlixx::Status {
        sqlixx::Result<sqlixx::Decimal> amount = row.Value<sqlixx::Decimal>(0);  // NULL: error
        if (!amount.ok()) return amount.error();
        return sqlixx::OkStatus();
    });
    if (!read.ok()) return read;

    return tx->Commit();
}
```

A failed server call reports the Informix diagnostics:

```cpp
sqlixx::Result<sqlixx::ResultSet> rows = db->Query(kMissingTableSql);
if (!rows.ok()) {
    rows.error().code();     // StatusCode::kProtocolError (server-reported error)
    rows.error().sqlcode();  // -206
    rows.error().message();  // "query: SQLCODE -206 (ISAM -111): The specified table ..."
}
```

Calling `value()` on a failed `Result` (or `error()` on a successful one) is a programming
error and terminates the process with a message.

## API overview

| Header | Contents |
| --- | --- |
| `result.h` | `Result<T>`, `Status`, `OkStatus()` |
| `error.h` | `Error`, `StatusCode`, `Diagnostics`, `ErrorClass`, `LookupErrorMessage()`, `SetLibraryLogLevel()` |
| `session.h` | `Session` (operations of an open connection), `Connection`, `Transaction`, `Savepoint` |
| `pool.h` | `Pool`, `PooledConnection` (returns itself to the pool) |
| `statement.h` | `Statement`, `Binder` (parameter binding), `BatchResult`, `CallableStatement`, `InsertCursor` |
| `result_set.h` | `ResultSet` (owned), `ResultSetRef` (row view, getters, `ForEach`, scrolling) |
| `descriptor.h` | `Descriptor` (column/parameter metadata snapshot), `FieldInfo` |
| `decimal.h` | `Decimal`, `DecimalTarget` |
| `temporal.h` | `Date`, `DateTime`, `Interval`, `TemporalRange`, `Timestamp` |
| `sblob.h` | `Sblob` (upload), `SblobReader`, `LoDescriptor` |
| `cancel.h` | `CancelOperation` for `Statement::ExecuteCancelable` (POSIX only) |
| `types.h` | `ConnectParams`, `ColumnType`, cursor and isolation enums, `ParseSqlhosts()` |
| `handles.h` | owning handle types and their deleters |

`Get<T>` returns `Result<std::optional<T>>` and `Value<T>` returns `Result<T>` (SQL NULL is
`kNullValue`) for `bool`, `int16_t`, `int32_t`, `int64_t`, `double`, `std::string`, `Bytes`,
`Decimal`, `Date`, `DateTime`, `Interval` and `Timestamp`. A lossy conversion is an error
(`kInexact`, `kOutOfRange`, `kTypeMismatch`), never a silent truncation.

`Binder::Bind` accepts integers (INT or INT8 by width), floating point, `bool`, text, `Bytes`,
the value types, `Sblob`, `std::nullopt` (an untyped NULL) and `std::optional<T>` (a typed NULL
for numbers). `Statement::Execute(args...)` and `Update(args...)` bind and execute in one call.

`Connection::Open` and `Pool::Create` validate the parameters first: hostname, a numeric TCP port
as service, database and username are required. Error messages never contain the password.

## Lifetimes and threads

Result sets, statements, Smart-LOBs and the other handles borrow the connection they were created
on and must be destroyed before it. `ResultSetRef`, `Binder` and `Session&` are non-owning views.
Destructors release resources best-effort; call `Close()`, `Release()`, `Commit()` or
`Rollback()` to observe failures. A connection and everything created from it may be used by only
one thread at a time. `Pool::Acquire` is thread safe.

## Notes

- Use the Informix locale spelling `en_US.utf8` (the default). The server rejects
  `en_US.UTF-8`.
- CHAR values come back with trailing blanks trimmed. Use `Session::SetTrimTrailingSpaces(false)`
  to keep them.
- Cancellation is not available on Windows: `CancelOperation::Create` returns `kUnsupported`.
- sqlixx does not log. `SetLibraryLogLevel` controls libsqli's own diagnostics on stderr.

## Building

libsqli is fetched with CMake `FetchContent`, pinned to a commit in `CMakeLists.txt`. Set
`SQLIXX_LIBSQLI_SOURCE_DIR` to use a local checkout instead. libsqli needs OpenSSL.

```sh
# Linux (system OpenSSL and GTest)
cmake --preset linux-debug && cmake --build --preset linux-debug && ctest --preset linux-debug
```

```powershell
# Windows (vcpkg manifest: openssl, gtest)
$env:VCPKG_ROOT = 'C:/work/vcpkg'
cmake --preset windows-debug; cmake --build --preset windows-debug; ctest --preset windows-debug
```

As a subproject, `add_subdirectory` or `FetchContent` this repository and link `sqlixx::sqlixx`.
Tests are built only when sqlixx is the top-level project (`SQLIXX_BUILD_TESTS`).

### Live tests

The `Live.*` tests run against a real server when `SQLIXX_TEST_HOST` is set. They also read
`SQLIXX_TEST_PORT`, `SQLIXX_TEST_SERVER`, `SQLIXX_TEST_DB`, `SQLIXX_TEST_USER`,
`SQLIXX_TEST_PASSWORD`, `SQLIXX_TEST_CLIENT_LOCALE` and `SQLIXX_TEST_DB_LOCALE`. They use TEMP
tables. The transaction test needs a logged database, and because TEMP tables are not logged
under `TEMPTAB_NOLOG` it creates a uniquely named table and drops it again.
