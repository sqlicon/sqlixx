# sqlixx

A C++20 RAII wrapper around [libsqli](https://github.com/sqlicon/libsqli), the C11 client for the
Informix SQLI wire protocol. It needs no Informix CSDK.

- Every libsqli handle has exactly one owner that frees it: connections, pools and their leases,
  results, statements, batches, descriptors, decimals, DATETIME/INTERVAL values, Smart-LOBs and
  cancellation handles.
- Failures throw `sqlixx::Error`, which carries the libsqli status and the server's SQLCODE, ISAM
  code and SQLSTATE.
- SQL NULL comes back as `std::optional`. Values have their own types: exact `Decimal`, `Date`
  (convertible to `std::chrono`), `DateTime`, `Interval`, `Timestamp` and `Bytes`.
- The public headers do not include libsqli. Its C API is linked privately, and every class has a
  `native()` accessor as an escape hatch.

```cpp
#include <sqlixx/sqlixx.h>

sqlixx::ConnectParams params;
params.server = "ol_informix";
params.hostname = "db.example";
params.service = "9088";
params.database = "stores_demo";
params.username = "informix";
params.password = secret;

auto db = sqlixx::Connection::Open(params);

// Direct SQL
for (const sqlixx::ResultRef& row : db.Query("SELECT tabid, tabname FROM systables")) {
    std::int32_t id = row.Value<std::int32_t>(0);               // throws on NULL
    std::optional<std::string> name = row.Get<std::string>("tabname");
}

// Prepared statements: zero-based parameters, bindings are copied
auto insert = db.Prepare("INSERT INTO orders (customer, total, due) VALUES (?, ?, ?)");
insert.Execute(42, sqlixx::Decimal::Parse("199.95"), sqlixx::Date(2026, 12, 31));
std::optional<std::int64_t> order_id = insert.result().generated_serial();

auto select = db.Prepare("SELECT total FROM orders WHERE customer = ?");
select.Execute(42);
while (select.Next()) {
    sqlixx::Decimal total = select.result().Value<sqlixx::Decimal>(0);
}

// Transactions roll back unless committed
{
    sqlixx::Transaction tx(db);
    db.Execute("UPDATE stock SET qty = qty - 1 WHERE id = 7");
    tx.Commit();
}

// Errors
try {
    db.Query("SELECT * FROM missing");
} catch (const sqlixx::Error& error) {
    error.sqlcode();  // -206
}
```

## API overview

| Header | Contents |
| --- | --- |
| `session.h` | `Session` (operations of an open connection), `Connection`, `Transaction`, `Savepoint` |
| `pool.h` | `Pool`, `PooledConnection` (returns itself to the pool) |
| `statement.h` | `Statement`, `StatementRef` (binding), `BatchResult`, `CallableStatement`, `InsertCursor` |
| `result.h` | `Result` (owned), `ResultRef` (row view, getters, iteration, scrolling) |
| `descriptor.h` | `Descriptor` (shared column/parameter metadata), `FieldInfo` |
| `decimal.h` | `Decimal`, `DecimalParts`, `DecimalTarget` |
| `temporal.h` | `Date`, `DateTime`, `Interval`, `TemporalRange`, `Timestamp` |
| `sblob.h` | `Sblob` (upload), `SblobReader`, `LoDescriptor` |
| `cancel.h` | `CancelOperation` for `Statement::ExecuteCancelable` (POSIX only) |
| `error.h` | `Status`, `Error`, `ErrorInfo`, `ErrorMessage()`, `SetLogLevel()` |
| `types.h` | `ConnectParams`, `ColumnType`, cursor and isolation enums, `ParseSqlhosts()` |

`Get<T>` / `Value<T>` support `bool`, `int16_t`, `int32_t`, `int64_t`, `double`, `std::string`,
`Bytes`, `Decimal`, `Date`, `DateTime`, `Interval` and `Timestamp`. A lossy conversion throws
(`kInexact`, `kOutOfRange`, `kTypeMismatch`) instead of truncating.

`Bind` accepts integers (INT or INT8 by range), floating point, `bool`, text, `Bytes`, the value
types, `Sblob`, `nullptr`/`std::nullopt`, and `std::optional<T>`, which binds a typed NULL. A NULL
`DateTime`/`Interval` has no qualifier, so it needs an explicit target range.

## Lifetimes and threads

`Result`, `Statement`, `Sblob` and the other handles borrow the connection they were created on
and must be destroyed before it. `ResultRef` and `StatementRef` are non-owning views. A connection
and everything created from it may be used by only one thread at a time. `Pool::Acquire` is
thread safe.

## Notes

- Use the Informix locale spelling `en_US.utf8` (the default). The server rejects
  `en_US.UTF-8`.
- CHAR values come back with trailing blanks trimmed. Use `Session::SetTrimTrailingSpaces(false)`
  to keep them.
- libsqli 20a9b27: a Smart-LOB read that leaves data behind stalls until the I/O timeout. Read with
  a buffer at least as large as the remaining data; `SblobReader::ReadAll` reads 1 MiB per call.
  The disabled test `Live.DISABLED_ReadsSmartLobsInChunks` reproduces it.
- Cancellation is not available on Windows: libsqli builds its cancel stub there.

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
