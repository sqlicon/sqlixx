// Owning smart pointers for libsqli handles. The libsqli headers stay private: the handle
// structs are only forward declared and the deleters are defined in the implementation.
#ifndef SQLIXX_HANDLES_H_
#define SQLIXX_HANDLES_H_

#include <memory>

struct sqli_batch_result;
struct sqli_call;
struct sqli_cancel_operation;
struct sqli_conn;
struct sqli_descriptor;
struct sqli_insert_cursor;
struct sqli_pool;
struct sqli_result;
struct sqli_sblob;
struct sqli_sblob_read_cursor;
struct sqli_stmt;

namespace sqlixx::detail {

// Each deleter frees its handle. Deleters that close something on the server do so
// best-effort: a destructor cannot report the outcome, so the owning classes offer an
// explicit Close()/Release() that returns it.
struct BatchResultDeleter {
    void operator()(sqli_batch_result* batch) const noexcept;
};
struct CallDeleter {
    void operator()(sqli_call* call) const noexcept;
};
struct CancelOperationDeleter {
    void operator()(sqli_cancel_operation* operation) const noexcept;
};
struct ConnectionDeleter {
    void operator()(sqli_conn* conn) const noexcept;
};
struct DescriptorDeleter {
    void operator()(sqli_descriptor* descriptor) const noexcept;
};
struct InsertCursorDeleter {
    void operator()(sqli_insert_cursor* cursor) const noexcept;
};
struct PoolDeleter {
    void operator()(sqli_pool* pool) const noexcept;
};
struct ResultDeleter {
    void operator()(sqli_result* result) const noexcept;
};
struct SblobReaderDeleter {
    void operator()(sqli_sblob_read_cursor* reader) const noexcept;
};
// Returns a borrowed connection to its pool.
struct PoolLeaseDeleter {
    sqli_pool* pool = nullptr;  // OWNERSHIP: borrowed, the pool outlives its leases
    void operator()(sqli_conn* conn) const noexcept;
};
// Closes an open upload descriptor, then frees the client handle (never the server object).
struct SblobDeleter {
    sqli_conn* conn = nullptr;  // OWNERSHIP: borrowed
    void operator()(sqli_sblob* lob) const noexcept;
};
struct StatementDeleter {
    void operator()(sqli_stmt* stmt) const noexcept;
};

using BatchResultHandle = std::unique_ptr<sqli_batch_result, BatchResultDeleter>;
using CallHandle = std::unique_ptr<sqli_call, CallDeleter>;
using CancelOperationHandle = std::unique_ptr<sqli_cancel_operation, CancelOperationDeleter>;
using ConnectionHandle = std::unique_ptr<sqli_conn, ConnectionDeleter>;
using DescriptorHandle = std::unique_ptr<sqli_descriptor, DescriptorDeleter>;
using InsertCursorHandle = std::unique_ptr<sqli_insert_cursor, InsertCursorDeleter>;
using PoolHandle = std::unique_ptr<sqli_pool, PoolDeleter>;
using PoolLeaseHandle = std::unique_ptr<sqli_conn, PoolLeaseDeleter>;
using SblobHandle = std::unique_ptr<sqli_sblob, SblobDeleter>;
using ResultHandle = std::unique_ptr<sqli_result, ResultDeleter>;
using SblobReaderHandle = std::unique_ptr<sqli_sblob_read_cursor, SblobReaderDeleter>;
using StatementHandle = std::unique_ptr<sqli_stmt, StatementDeleter>;

}  // namespace sqlixx::detail

#endif  // SQLIXX_HANDLES_H_
