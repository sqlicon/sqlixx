#include "sqlixx/cancel.h"

#include <utility>

#include <libsqli/sqli_cancel.h>

#include "internal.h"

namespace sqlixx {

namespace {

sqli_cancel_operation* Create() {
    sqli_cancel_operation* op = nullptr;
    detail::Check(sqli_cancel_operation_create(&op), nullptr, "cancel operation");
    return op;
}

sqli_cancel_operation* Valid(sqli_cancel_operation* op) {
    if (op == nullptr) throw Error(Status::kInvalidState, "cancel operation: moved-from");
    return op;
}

}  // namespace

CancelOperation::CancelOperation() : op_(Create()) {}

CancelOperation::CancelOperation(CancelOperation&& other) noexcept
    : op_(std::exchange(other.op_, nullptr)) {}

CancelOperation& CancelOperation::operator=(CancelOperation&& other) noexcept {
    std::swap(op_, other.op_);
    return *this;
}

CancelOperation::~CancelOperation() {
    // Destroying an active operation fails and keeps it alive; that is an application
    // lifetime error (the execution must be joined first) and leaks rather than crashes.
    sqli_cancel_operation_destroy(op_);
}

CancelDisposition CancelOperation::Request() {
    sqli_cancel_disposition disposition = SQLI_CANCEL_LATCHED;
    detail::Check(sqli_cancel_operation_request(Valid(op_), &disposition), nullptr, "cancel");
    return static_cast<CancelDisposition>(disposition);
}

CancelSnapshot CancelOperation::Snapshot() const {
    sqli_cancel_snapshot raw{};
    detail::Check(sqli_cancel_operation_snapshot(Valid(op_), &raw), nullptr, "cancel snapshot");
    CancelSnapshot snapshot;
    snapshot.started = raw.started;
    snapshot.requested = raw.requested;
    snapshot.send_attempted = raw.send_attempted;
    snapshot.send_status = detail::ToStatus(raw.send_status);
    snapshot.operation_status = detail::ToStatus(raw.operation_status);
    snapshot.disposal_status = detail::ToStatus(raw.disposal_status);
    snapshot.diagnostic = detail::FromNative(raw.diagnostic);
    snapshot.outcome = static_cast<CancelOutcome>(raw.outcome);
    snapshot.connection_discarded = raw.connection_discarded;
    return snapshot;
}

}  // namespace sqlixx
