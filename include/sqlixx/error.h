// Error values of sqlixx. Failures are returned as Result<T> / Status (see result.h), never
// thrown.
#ifndef SQLIXX_ERROR_H_
#define SQLIXX_ERROR_H_

#include <cstdint>
#include <string>

namespace sqlixx {

// Mirrors sqli_status; the numeric values are identical.
enum class StatusCode : int {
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

// Constant name ("SQLI_IO_ERROR") and description of a status code.
[[nodiscard]] const char* StatusCodeName(StatusCode code) noexcept;
[[nodiscard]] const char* StatusCodeDescription(StatusCode code) noexcept;

enum class ErrorClass {
    kNone = 0,
    kAuth,
    kNetwork,
    kProtocol,
    kServer,
    kData,
    kUnknown,
};

// Server diagnostics of a failed operation (copy of sqli_error_info).
struct Diagnostics {
    int sqlcode = 0;   // Informix SQLCODE, 0 for local failures
    int isamcode = 0;  // Informix ISAM code
    std::string sqlstate;
    std::uint16_t opcode = 0;
    std::string opcode_name;
    std::string context;
    std::string server_message;
    std::string sql_message;
    std::string isam_message;
    std::string message;  // composed message
};

// A failure: the library status code, a message naming the failed operation, and the server
// diagnostics when the server reported the error.
class Error {
 public:
    Error(StatusCode code, std::string message, Diagnostics diagnostics = {});

    [[nodiscard]] StatusCode code() const noexcept { return code_; }
    [[nodiscard]] const std::string& message() const noexcept { return message_; }
    [[nodiscard]] const Diagnostics& diagnostics() const noexcept { return diagnostics_; }
    [[nodiscard]] int sqlcode() const noexcept { return diagnostics_.sqlcode; }
    [[nodiscard]] int isamcode() const noexcept { return diagnostics_.isamcode; }

 private:
    StatusCode code_;
    std::string message_;
    Diagnostics diagnostics_;
};

// Informix message text for an SQLCODE or ISAM code from the built-in catalog, empty if unknown.
[[nodiscard]] std::string LookupErrorMessage(std::int32_t code);

enum class LogLevel { kNone = 0, kError, kWarn, kInfo, kDebug };

// Process-wide level of libsqli's own diagnostics on stderr. sqlixx itself does not log;
// it reports every failure through its return values.
void SetLibraryLogLevel(LogLevel level) noexcept;

}  // namespace sqlixx

#endif  // SQLIXX_ERROR_H_
