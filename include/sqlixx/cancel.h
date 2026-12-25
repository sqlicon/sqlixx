// Cancellation of prepared DML (Statement::ExecuteCancelable). POSIX only; on Windows creating
// a CancelOperation throws Error(kUnsupported).
#pragma once

#include "sqlixx/error.h"

struct sqli_cancel_operation;

namespace sqlixx {

enum class CancelDisposition {
    kLatched,           // recorded before / while sending the request
    kSent,              // urgent byte sent; execution may still succeed
    kSendFailed,        // connection must be discarded anyway
    kAlreadyRequested,  // duplicate request
    kCompleted,         // execution was already finished
};

enum class CancelOutcome {
    kNotExecuted,  // canceled locally before the DML was sent
    kExecuted,     // the server executed it, possibly racing the cancel
    kInterrupted,  // server reported SQLCODE -213
    kFailed,       // see operation_status / diagnostic
    kUnknown,      // transport failure, outcome unknown: never replay automatically
};

struct CancelSnapshot {
    bool started = false;
    bool requested = false;
    bool send_attempted = false;
    Status send_status = Status::kOk;
    Status operation_status = Status::kOk;
    Status disposal_status = Status::kOk;
    ErrorInfo diagnostic;
    CancelOutcome outcome = CancelOutcome::kUnknown;
    // After a cancel attempt the connection is unusable; close it or discard the pool lease.
    bool connection_discarded = false;
};

// A single-use cancellation capability. Request() is the only call that may come from
// another thread. Move-only; the destructor requires the execution to be finished.
class CancelOperation {
 public:
    CancelOperation();
    CancelOperation(CancelOperation&& other) noexcept;
    CancelOperation& operator=(CancelOperation&& other) noexcept;
    CancelOperation(const CancelOperation&) = delete;
    CancelOperation& operator=(const CancelOperation&) = delete;
    ~CancelOperation();

    CancelDisposition Request();
    CancelSnapshot Snapshot() const;

    sqli_cancel_operation* native() const noexcept { return op_; }

 private:
    sqli_cancel_operation* op_;  // OWNERSHIP: owned
};

}  // namespace sqlixx
