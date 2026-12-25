// Shared helpers of the sqlixx implementation (not installed).
#pragma once

#include <string>
#include <string_view>
#include <utility>

#include <libsqli/sqli.h>

#include "sqlixx/error.h"

namespace sqlixx::detail {

inline Status ToStatus(sqli_status status) noexcept {
    return static_cast<Status>(status);
}

ErrorInfo FromNative(const sqli_error_info& raw);

// Copies the connection's diagnostics; empty info for a null connection.
ErrorInfo ReadErrorInfo(sqli_conn_t* conn);

// Throws Error for a failed status. `what` names the operation, e.g. "prepare".
// Server diagnostics are attached when the connection reports an error for this status.
[[noreturn]] void Throw(sqli_status status, sqli_conn_t* conn, std::string_view what);

inline void Check(sqli_status status, sqli_conn_t* conn, std::string_view what) {
    if (status != SQLI_OK) Throw(status, conn, what);
}

// Runs a libsqli formatter with the checked-buffer contract (size query, then fill).
// Returns false for SQL NULL.
template <class Format>
bool FormatText(Format&& format, std::string& out, sqli_conn_t* conn, std::string_view what) {
    size_t required = 0;
    bool is_null = false;
    sqli_status status = format(static_cast<char*>(nullptr), size_t{0}, &required, &is_null);
    if (status != SQLI_OK && status != SQLI_BUFFER_TOO_SMALL) Throw(status, conn, what);
    if (is_null) return false;
    std::string text(required, '\0');
    status = format(text.data(), text.size(), &required, &is_null);
    Check(status, conn, what);
    if (is_null) return false;
    text.resize(required > 0 ? required - 1 : 0);  // drop the terminating NUL
    out = std::move(text);
    return true;
}

// NUL-terminated copy of SQL text or a parameter; rejects embedded NUL characters.
std::string CString(std::string_view text, std::string_view what);

}  // namespace sqlixx::detail
