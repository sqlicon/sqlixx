// Connection pool with RAII leases.
#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

#include "sqlixx/session.h"
#include "sqlixx/types.h"

struct sqli_pool;

namespace sqlixx {

class Pool;

// A connection borrowed from a Pool. Move-only; the destructor returns it to the pool.
// Destroy every statement, result and LOB handle of the lease first.
class PooledConnection : public Session {
 public:
    PooledConnection(PooledConnection&& other) noexcept;
    PooledConnection& operator=(PooledConnection&& other) noexcept;
    ~PooledConnection();

    // Returns the connection early; throws if the pool rejects it (the lease is kept then).
    void Release();

 private:
    friend class Pool;
    PooledConnection(sqli_pool* pool, sqli_conn* conn) noexcept : Session(conn), pool_(pool) {}
    void ReleaseNoThrow() noexcept;

    sqli_pool* pool_;  // OWNERSHIP: borrowed, the Pool must outlive the lease
};

// A fixed-size pool. Connections are opened lazily and a dead connection is reconnected on
// acquire. Thread safe for Acquire/Release; each lease is used by one thread at a time.
// The Pool must outlive all its leases.
class Pool {
 public:
    Pool(const ConnectParams& params, std::size_t size);
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    Pool(Pool&& other) noexcept;
    Pool& operator=(Pool&& other) noexcept;
    ~Pool();

    // Blocks until a connection is free.
    PooledConnection Acquire();
    // Empty if none is free right now.
    std::optional<PooledConnection> TryAcquire();
    // Empty on timeout.
    std::optional<PooledConnection> Acquire(std::chrono::milliseconds timeout);

    // Closes all connections; throws while leases are outstanding.
    void Destroy();

 private:
    sqli_pool* pool_;  // OWNERSHIP: owned
};

}  // namespace sqlixx
