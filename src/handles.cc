// Deleters of the owning libsqli handles. Teardown here is best-effort by necessity: a
// destructor cannot report failure. The owning classes expose explicit Close()/Release()
// operations for callers that need the outcome.
#include "sqlixx/handles.h"

#include <libsqli/sqli.h>
#include <libsqli/sqli_cancel.h>
#include <libsqli/sqli_sblob.h>

namespace sqlixx::detail {

void BatchResultDeleter::operator()(sqli_batch_result* batch) const noexcept {
    sqli_batch_result_destroy(batch);
}

void CallDeleter::operator()(sqli_call* call) const noexcept {
    sqli_call_destroy(call);
}

void CancelOperationDeleter::operator()(sqli_cancel_operation* operation) const noexcept {
    // Fails only while the execution is still running, which the owner's documented lifetime
    // rules out; the handle then leaks instead of being freed under the running call.
    (void)sqli_cancel_operation_destroy(operation);
}

void ConnectionDeleter::operator()(sqli_conn* conn) const noexcept {
    sqli_destroy(conn);  // closes the session first
}

void DescriptorDeleter::operator()(sqli_descriptor* descriptor) const noexcept {
    sqli_descriptor_release(descriptor);
}

void InsertCursorDeleter::operator()(sqli_insert_cursor* cursor) const noexcept {
    sqli_insert_cursor_destroy(cursor);
}

void PoolDeleter::operator()(sqli_pool* pool) const noexcept {
    // Pool::Close() reports failures; here an outstanding lease can only leak the pool.
    (void)sqli_pool_destroy(pool);
}

void PoolLeaseDeleter::operator()(sqli_conn* conn) const noexcept {
    // PooledConnection::Release() reports a rejected release; a rejected lease stays
    // accounted to the pool, which reports it when it is closed.
    (void)sqli_pool_release(pool, conn);
}

void ResultDeleter::operator()(sqli_result* result) const noexcept {
    sqli_result_destroy(result);
}

void SblobDeleter::operator()(sqli_sblob* lob) const noexcept {
    bool open = false;
    if (sqli_sblob_is_open(lob, &open) == SQLI_OK && open) {
        // Sblob::Close() reports failures; after a failed close only client memory is freed.
        (void)sqli_sblob_close_created(conn, lob);
    }
    sqli_sblob_destroy(lob);
}

void SblobReaderDeleter::operator()(sqli_sblob_read_cursor* reader) const noexcept {
    // SblobReader::Close() reports failures; closing again here is a no-op after it.
    (void)sqli_sblob_reader_close(reader);
    sqli_sblob_reader_destroy(reader);
}

void StatementDeleter::operator()(sqli_stmt* stmt) const noexcept {
    sqli_stmt_destroy(stmt);
}

}  // namespace sqlixx::detail
