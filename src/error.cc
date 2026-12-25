#include "sqlixx/error.h"

#include <array>
#include <cstring>
#include <string>

#include <libsqli/sqli.h>

#include "internal.h"

namespace sqlixx {

Error::Error(Status status, const std::string& what, ErrorInfo info)
    : std::runtime_error(what), status_(status), info_(std::move(info)) {
    if (info_.status == Status::kOk) info_.status = status;
}

const char* StatusName(Status status) noexcept {
    return sqli_status_name(static_cast<sqli_status>(status));
}

const char* StatusDescription(Status status) noexcept {
    return sqli_status_description(static_cast<sqli_status>(status));
}

std::string ErrorMessage(std::int32_t code) {
    std::array<char, SQLI_ERRMSG_MAX_LEN + 1> buffer{};
    if (sqli_error_message_lookup(code, buffer.data(), buffer.size()) < 0) return {};
    return std::string(buffer.data());
}

void SetLogLevel(LogLevel level) noexcept {
    sqli_log_set_level(static_cast<sqli_log_level>(level));
}

namespace detail {

namespace {

template <std::size_t N>
std::string Field(const char (&text)[N]) {
    return std::string(text, strnlen(text, N));
}

}  // namespace

ErrorInfo FromNative(const sqli_error_info& raw) {
    ErrorInfo info;
    info.has_error = raw.has_error;
    info.status = ToStatus(raw.status);
    info.sqlcode = raw.sqlcode;
    info.isamcode = raw.isamcode;
    info.sqlstate = Field(raw.sqlstate);
    info.opcode = raw.opcode;
    info.opcode_name = Field(raw.opcode_name);
    info.context = Field(raw.context);
    info.server_message = Field(raw.server_message);
    info.sql_message = Field(raw.sql_message);
    info.isam_message = Field(raw.isam_message);
    info.message = Field(raw.message);
    return info;
}

ErrorInfo ReadErrorInfo(sqli_conn_t* conn) {
    if (conn == nullptr) return {};
    sqli_error_info raw{};
    if (sqli_error_get_info(conn, &raw) != SQLI_OK) return {};
    return FromNative(raw);
}

void Throw(sqli_status status, sqli_conn_t* conn, std::string_view what) {
    ErrorInfo info = ReadErrorInfo(conn);
    std::string message(what);
    message += ": ";
    if (info.has_error && !info.message.empty()) {
        message += info.message;
    } else {
        message += sqli_status_description(status);
        info = ErrorInfo{};
    }
    message += " [";
    message += sqli_status_name(status);
    if (info.sqlcode != 0) message += ", SQLCODE " + std::to_string(info.sqlcode);
    if (info.isamcode != 0) message += ", ISAM " + std::to_string(info.isamcode);
    message += "]";
    throw Error(ToStatus(status), message, std::move(info));
}

std::string CString(std::string_view text, std::string_view what) {
    if (text.find('\0') != std::string_view::npos) {
        throw Error(Status::kInvalidArgument,
                    std::string(what) + ": text contains a NUL character");
    }
    return std::string(text);
}

}  // namespace detail
}  // namespace sqlixx
