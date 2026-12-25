// Cancellation of prepared DML (Statement::ExecuteCancelable). Available on POSIX; on Windows
// CancelOperation::Create returns kUnsupported.
#ifndef SQLIXX_CANCEL_H_
#define SQLIXX_CANCEL_H_

#include "sqlixx/error.h"
#include "sqlixx/handles.h"
#include "sqlixx/result.h"

namespace sqlixx {

enum class CancelDisposition {
    kLatched,           // recorded before or while sending the request
    kSent,              // urgent byte sent; execution may still succeed
    kSendFailed,        // the connection must be discarded anyway
    kAlreadyRequested,  // duplicate request
    kCompleted,         // execution had already finished
};

enum class CancelOutcome {
    kNotExecuted,  // canceled locally before the DML was sent
    kExecuted,     // the server executed it, possibly racing the cancel
    kInterrupted,  // the server reported SQLCODE -213
    kFailed,       // see operation_status and diagnostics
    kUnknown,      // transport failure, outcome unknown: never replay automatically
};

struct CancelSnapshot {
    bool started = false;
    bool requested = false;
    bool send_attempted = false;
    StatusCode send_status = StatusCode::kOk;
    StatusCode operation_status = StatusCode::kOk;
    StatusCode disposal_status = StatusCode::kOk;
    Diagnostics diagnostics;
    CancelOutcome outcome = CancelOutcome::kUnknown;
    // After a cancel attempt the connection is unusable; close it or discard the pool lease.
    bool connection_discarded = false;
};

// A single-use cancellation capability. Request() is the only call that may come from another
// thread. Move-only; it must outlive the execution it cancels.
class CancelOperation {
 public:
    [[nodiscard]] static Result<CancelOperation> Create();

    [[nodiscard]] Result<CancelDisposition> Request();
    // The outcome of the finished execution; kInvalidState before it completed.
    [[nodiscard]] Result<CancelSnapshot> Snapshot() const;

    [[nodiscard]] sqli_cancel_operation* native() const noexcept { return handle_.get(); }

 private:
    explicit CancelOperation(detail::CancelOperationHandle handle) noexcept
        : handle_(std::move(handle)) {}

    detail::CancelOperationHandle handle_;
};

}  // namespace sqlixx

#endif  // SQLIXX_CANCEL_H_
