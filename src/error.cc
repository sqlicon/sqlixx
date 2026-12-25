#include "sqlixx/error.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

#include <libsqli/sqli.h>

#include "internal.h"
#include "sqlixx/result.h"

namespace sqlixx {

Error::Error(StatusCode code, std::string message, Diagnostics diagnostics)
    : code_(code), message_(std::move(message)), diagnostics_(std::move(diagnostics)) {}

const char* StatusCodeName(StatusCode code) noexcept {
    return sqli_status_name(static_cast<sqli_status>(code));
}

const char* StatusCodeDescription(StatusCode code) noexcept {
    return sqli_status_description(static_cast<sqli_status>(code));
}

std::string LookupErrorMessage(std::int32_t code) {
    std::array<char, SQLI_ERRMSG_MAX_LEN + 1> buffer{};
    if (sqli_error_message_lookup(code, buffer.data(), buffer.size()) < 0) return {};
    return std::string(buffer.data());
}

void SetLibraryLogLevel(LogLevel level) noexcept {
    sqli_log_set_level(static_cast<sqli_log_level>(level));
}

namespace detail {

void FailPrecondition(const char* message) noexcept {
    std::fputs("sqlixx: precondition violated: ", stderr);
    std::fputs(message, stderr);
    std::fputc('\n', stderr);
    std::abort();
}

namespace {

template <std::size_t N>
std::string FixedText(const char (&text)[N]) {
    return std::string(text, strnlen(text, N));
}

}  // namespace

Diagnostics FromNative(const sqli_error_info& info) {
    Diagnostics diagnostics;
    diagnostics.sqlcode = info.sqlcode;
    diagnostics.isamcode = info.isamcode;
    diagnostics.sqlstate = FixedText(info.sqlstate);
    diagnostics.opcode = info.opcode;
    diagnostics.opcode_name = FixedText(info.opcode_name);
    diagnostics.context = FixedText(info.context);
    diagnostics.server_message = FixedText(info.server_message);
    diagnostics.sql_message = FixedText(info.sql_message);
    diagnostics.isam_message = FixedText(info.isam_message);
    diagnostics.message = FixedText(info.message);
    return diagnostics;
}

Error MakeError(sqli_status status, sqli_conn_t* conn, std::string_view operation) {
    sqli_error_info info{};
    const bool has_diagnostics =
        conn != nullptr && sqli_error_get_info(conn, &info) == SQLI_OK && info.has_error;
    Diagnostics diagnostics = has_diagnostics ? FromNative(info) : Diagnostics{};

    // libsqli's composed message already names SQLCODE and ISAM code.
    const bool composed = has_diagnostics && !diagnostics.message.empty();
    std::string message(operation);
    message += ": ";
    message += composed ? diagnostics.message : sqli_status_description(status);
    message += " [";
    message += sqli_status_name(status);
    if (!composed && diagnostics.sqlcode != 0) {
        message += ", SQLCODE " + std::to_string(diagnostics.sqlcode);
    }
    if (!composed && diagnostics.isamcode != 0) {
        message += ", ISAM " + std::to_string(diagnostics.isamcode);
    }
    message += "]";
    return Error(ToStatusCode(status), std::move(message), std::move(diagnostics));
}

Error MakeLocalError(StatusCode code, std::string_view operation, std::string_view detail) {
    std::string message(operation);
    message += ": ";
    message += detail;
    return Error(code, std::move(message));
}

Result<std::string> ToCString(std::string_view text, std::string_view operation) {
    if (text.find('\0') != std::string_view::npos) {
        return MakeLocalError(
            StatusCode::kInvalidArgument, operation, "text contains a NUL character");
    }
    return std::string(text);
}

}  // namespace detail
}  // namespace sqlixx
