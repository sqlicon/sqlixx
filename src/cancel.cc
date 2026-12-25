#include "sqlixx/cancel.h"

#include <utility>

#include <libsqli/sqli_cancel.h>

#include "internal.h"

namespace sqlixx {

Result<CancelOperation> CancelOperation::Create() {
    sqli_cancel_operation* raw = nullptr;
    Status status = detail::Check(sqli_cancel_operation_create(&raw), nullptr, "cancel operation");
    if (!status.ok()) return status.error();
    return CancelOperation(detail::CancelOperationHandle(raw));
}

Result<CancelDisposition> CancelOperation::Request() {
    sqli_cancel_disposition disposition = SQLI_CANCEL_LATCHED;
    Status status = detail::Check(
        sqli_cancel_operation_request(handle_.get(), &disposition), nullptr, "cancel request");
    if (!status.ok()) return status.error();
    return static_cast<CancelDisposition>(disposition);
}

Result<CancelSnapshot> CancelOperation::Snapshot() const {
    sqli_cancel_snapshot raw{};
    Status status = detail::Check(
        sqli_cancel_operation_snapshot(handle_.get(), &raw), nullptr, "cancel snapshot");
    if (!status.ok()) return status.error();
    CancelSnapshot snapshot;
    snapshot.started = raw.started;
    snapshot.requested = raw.requested;
    snapshot.send_attempted = raw.send_attempted;
    snapshot.send_status = detail::ToStatusCode(raw.send_status);
    snapshot.operation_status = detail::ToStatusCode(raw.operation_status);
    snapshot.disposal_status = detail::ToStatusCode(raw.disposal_status);
    snapshot.diagnostics = detail::FromNative(raw.diagnostic);
    snapshot.outcome = static_cast<CancelOutcome>(raw.outcome);
    snapshot.connection_discarded = raw.connection_discarded;
    return snapshot;
}

}  // namespace sqlixx
