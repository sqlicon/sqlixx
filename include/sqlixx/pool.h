// Connection pool with RAII leases.
#ifndef SQLIXX_POOL_H_
#define SQLIXX_POOL_H_

#include <chrono>
#include <cstddef>
#include <optional>

#include "sqlixx/handles.h"
#include "sqlixx/result.h"
#include "sqlixx/session.h"
#include "sqlixx/types.h"

namespace sqlixx {

// A connection borrowed from a Pool. Move-only; the destructor returns it to the pool.
// Destroy every statement, result set and LOB handle of the lease first.
class PooledConnection : public Session {
 public:
    PooledConnection(PooledConnection&& other) noexcept;
    PooledConnection& operator=(PooledConnection&& other) noexcept;
    ~PooledConnection() = default;

    // Returns the connection early and reports a rejected release (the lease is kept then).
    [[nodiscard]] Status Release();

 private:
    friend class Pool;
    explicit PooledConnection(detail::PoolLeaseHandle lease) noexcept;

    detail::PoolLeaseHandle lease_;
};

// A fixed-size connection pool. Connections are opened lazily; a dead connection is
// reconnected on acquire. Acquire is thread safe; each lease is used by one thread at a time.
// The Pool must outlive all of its leases.
class Pool {
 public:
    // Validates `params` like Connection::Open; `size` must be at least 1.
    [[nodiscard]] static Result<Pool> Create(const ConnectParams& params, std::size_t size);
    Pool(Pool&&) noexcept = default;
    Pool& operator=(Pool&&) noexcept = default;
    ~Pool() = default;

    // Blocks until a connection is free.
    [[nodiscard]] Result<PooledConnection> Acquire();
    // std::nullopt if no connection is free right now.
    [[nodiscard]] Result<std::optional<PooledConnection>> TryAcquire();
    // std::nullopt if none became free within `timeout`.
    [[nodiscard]] Result<std::optional<PooledConnection>> Acquire(
        std::chrono::milliseconds timeout);

    // Closes all connections and reports failures, e.g. kInvalidState while leases are
    // outstanding (the pool stays usable then). The destructor does the same silently.
    [[nodiscard]] Status Close();

 private:
    explicit Pool(detail::PoolHandle handle) noexcept : handle_(std::move(handle)) {}

    detail::PoolHandle handle_;
};

}  // namespace sqlixx

#endif  // SQLIXX_POOL_H_
