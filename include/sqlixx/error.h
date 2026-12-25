// Error reporting for sqlixx.
//
// Every failing libsqli call surfaces as a sqlixx::Error exception carrying the library status
// and, where the server reported one, the Informix diagnostics (SQLCODE, ISAM code, SQLSTATE).
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

namespace sqlixx {

// Mirrors sqli_status. The numeric values are identical.
enum class Status : int {
    kOk = 0,
    kError,
    kEof,
    kTimeout,
    kAuthFailed,
    kProtocolError,
    kIoError,
    kAllocFailed,
    kInvalidState,
    kInvalidArgument,
    kOutOfRange,
    kInexact,
    kBufferTooSmall,
    kNullValue,
    kLimitExceeded,
    kMetadataUnavailable,
    kTypeMismatch,
    kCanceled,
    kUnsupported,
};

// Short constant name ("SQLI_IO_ERROR") and human readable description of a status.
const char* StatusName(Status status) noexcept;
const char* StatusDescription(Status status) noexcept;

enum class ErrorClass {
    kNone = 0,
    kAuth,
    kNetwork,
    kProtocol,
    kServer,
    kData,
    kUnknown,
};

// Diagnostics of the last failed operation on a connection (copy of sqli_error_info).
struct ErrorInfo {
    bool has_error = false;
    Status status = Status::kOk;
    int sqlcode = 0;
    int isamcode = 0;
    std::string sqlstate;
    std::uint16_t opcode = 0;
    std::string opcode_name;
    std::string context;
    std::string server_message;
    std::string sql_message;
    std::string isam_message;
    std::string message;  // Composed message, the most useful single line.
};

class Error : public std::runtime_error {
 public:
    Error(Status status, const std::string& what, ErrorInfo info = {});

    Status status() const noexcept { return status_; }
    // Informix SQLCODE, 0 when the failure was local (argument, conversion, transport).
    int sqlcode() const noexcept { return info_.sqlcode; }
    int isamcode() const noexcept { return info_.isamcode; }
    const std::string& sqlstate() const noexcept { return info_.sqlstate; }
    const ErrorInfo& info() const noexcept { return info_; }

 private:
    Status status_;
    ErrorInfo info_;
};

// Informix message text for an SQLCODE or ISAM code from the built-in catalog, empty if unknown.
std::string ErrorMessage(std::int32_t code);

enum class LogLevel { kNone = 0, kError, kWarn, kInfo, kDebug };

// Process-wide libsqli log level (stderr).
void SetLogLevel(LogLevel level) noexcept;

}  // namespace sqlixx
