#include "params.h"

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

#include "internal.h"

namespace sqlixx::detail {

namespace {

constexpr std::uint32_t kMinPort = 1;
constexpr std::uint32_t kMaxPort = 65535;

const char* OrNull(const std::string& text) {
    return text.empty() ? nullptr : text.c_str();
}

Error Invalid(std::string_view detail) {
    return MakeLocalError(StatusCode::kInvalidArgument, "connect", detail);
}

bool IsPort(std::string_view service) {
    std::uint32_t port = 0;
    const char* end = service.data() + service.size();
    const auto [last, error] = std::from_chars(service.data(), end, port);
    return error == std::errc() && last == end && port >= kMinPort && port <= kMaxPort;
}

}  // namespace

Status ValidateConnectParams(const ConnectParams& params) {
    if (params.hostname.empty()) return Invalid("hostname is required");
    if (!IsPort(params.service)) return Invalid("service must be a TCP port 1..65535");
    if (params.database.empty()) return Invalid("database is required");
    if (params.username.empty()) return Invalid("username is required");
    for (const std::string* text : {&params.server,
                                    &params.hostname,
                                    &params.service,
                                    &params.database,
                                    &params.username,
                                    &params.password,
                                    &params.client_locale,
                                    &params.db_locale,
                                    &params.ssl_ca_file}) {
        if (text->find('\0') != std::string::npos) return Invalid("text contains a NUL character");
    }
    return OkStatus();
}

NativeConnectParams::NativeConnectParams(const ConnectParams& params) noexcept {
    raw_.server = OrNull(params.server);
    raw_.hostname = OrNull(params.hostname);
    raw_.service = OrNull(params.service);
    raw_.database = OrNull(params.database);
    raw_.username = OrNull(params.username);
    raw_.password = OrNull(params.password);
    raw_.client_locale = OrNull(params.client_locale);
    raw_.db_locale = OrNull(params.db_locale);
    raw_.ssl_enable = params.ssl_enable;
    raw_.ssl_verify_peer = params.ssl_verify_peer;
    raw_.ssl_ca_file = OrNull(params.ssl_ca_file);
}

}  // namespace sqlixx::detail
