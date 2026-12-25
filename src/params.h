// Validation and conversion of connection parameters (not installed).
#ifndef SQLIXX_SRC_PARAMS_H_
#define SQLIXX_SRC_PARAMS_H_

#include <libsqli/sqli.h>

#include "sqlixx/result.h"
#include "sqlixx/types.h"

namespace sqlixx::detail {

// Requires hostname, a numeric TCP port 1..65535 as service, database and username, and no
// embedded NUL characters.
[[nodiscard]] Status ValidateConnectParams(const ConnectParams& params);

// A sqli_connect_params view of `params`; `params` must outlive it.
class NativeConnectParams {
 public:
    explicit NativeConnectParams(const ConnectParams& params) noexcept;
    [[nodiscard]] const sqli_connect_params* get() const noexcept { return &raw_; }

 private:
    sqli_connect_params raw_{};
};

}  // namespace sqlixx::detail

#endif  // SQLIXX_SRC_PARAMS_H_
