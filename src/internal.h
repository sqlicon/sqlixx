// Shared helpers of the sqlixx implementation (not installed).
#ifndef SQLIXX_SRC_INTERNAL_H_
#define SQLIXX_SRC_INTERNAL_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <libsqli/sqli.h>

#include "sqlixx/error.h"
#include "sqlixx/result.h"

namespace sqlixx::detail {

[[nodiscard]] inline StatusCode ToStatusCode(sqli_status status) noexcept {
    return static_cast<StatusCode>(status);
}

[[nodiscard]] Diagnostics FromNative(const sqli_error_info& info);

// Error for a failed libsqli call. `operation` names it, e.g. "prepare". The connection's
// diagnostics are attached when it reports an error for this call.
[[nodiscard]] Error MakeError(sqli_status status, sqli_conn_t* conn, std::string_view operation);

// Error for a local precondition, e.g. an invalid argument or a moved-from object.
[[nodiscard]] Error MakeLocalError(StatusCode code,
                                   std::string_view operation,
                                   std::string_view detail);

[[nodiscard]] inline Status Check(sqli_status status,
                                  sqli_conn_t* conn,
                                  std::string_view operation) {
    if (status == SQLI_OK) return OkStatus();
    return MakeError(status, conn, operation);
}

// Rejects text with embedded NUL characters, which the C API cannot represent.
[[nodiscard]] Result<std::string> ToCString(std::string_view text, std::string_view operation);

// Runs a libsqli formatter with the checked-buffer contract (size query, then fill). The
// formatter has the signature (char* buffer, size_t capacity, size_t* required, bool* is_null).
// The result is empty for SQL NULL.
template <class Formatter>
[[nodiscard]] Result<std::optional<std::string>> FormatText(Formatter&& format,
                                                            sqli_conn_t* conn,
                                                            std::string_view operation) {
    size_t required = 0;
    bool is_null = false;
    sqli_status status = format(static_cast<char*>(nullptr), size_t{0}, &required, &is_null);
    if (status != SQLI_OK && status != SQLI_BUFFER_TOO_SMALL) {
        return MakeError(status, conn, operation);
    }
    if (is_null) return std::optional<std::string>();
    std::string text(required, '\0');
    status = format(text.data(), text.size(), &required, &is_null);
    if (status != SQLI_OK) return MakeError(status, conn, operation);
    if (is_null) return std::optional<std::string>();
    text.resize(required > 0 ? required - 1 : 0);  // drop the terminating NUL
    return std::optional<std::string>(std::move(text));
}

// Like FormatText for values that are never NULL.
template <class Formatter>
[[nodiscard]] Result<std::string> FormatValue(Formatter&& format, std::string_view operation) {
    Result<std::optional<std::string>> text =
        FormatText(std::forward<Formatter>(format), nullptr, operation);
    if (!text.ok()) return text.error();
    if (!text->has_value()) {
        return MakeLocalError(StatusCode::kNullValue, operation, "value is NULL");
    }
    return std::move(**text);
}

}  // namespace sqlixx::detail

#endif  // SQLIXX_SRC_INTERNAL_H_
