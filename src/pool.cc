#include "sqlixx/pool.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

#include <libsqli/sqli.h>

#include "internal.h"
#include "params.h"

namespace sqlixx {

// --- PooledConnection ---------------------------------------------------------------------

PooledConnection::PooledConnection(detail::PoolLeaseHandle lease) noexcept
    : Session(lease.get()), lease_(std::move(lease)) {}

PooledConnection::PooledConnection(PooledConnection&& other) noexcept
    : Session(other.lease_.get()), lease_(std::move(other.lease_)) {
    other.Rebind(nullptr);
}

PooledConnection& PooledConnection::operator=(PooledConnection&& other) noexcept {
    lease_ = std::move(other.lease_);  // returns the current lease, best effort
    Rebind(lease_.get());
    other.Rebind(nullptr);
    return *this;
}

Status PooledConnection::Release() {
    if (!lease_) {
        return detail::MakeLocalError(StatusCode::kInvalidState, "pool release", "not leased");
    }
    Status released = detail::Check(
        sqli_pool_release(lease_.get_deleter().pool, lease_.get()), lease_.get(), "pool release");
    if (!released.ok()) return released;  // the lease stays owned and can be released again
    (void)lease_.release();               // OWNERSHIP: returned to the pool above
    Rebind(nullptr);
    return OkStatus();
}

// --- Pool ---------------------------------------------------------------------------------

Result<Pool> Pool::Create(const ConnectParams& params, std::size_t size) {
    Status valid = detail::ValidateConnectParams(params);
    if (!valid.ok()) return valid.error();
    if (size == 0) {
        return detail::MakeLocalError(StatusCode::kInvalidArgument, "pool create", "size is 0");
    }
    const detail::NativeConnectParams native(params);
    sqli_pool_t* raw = nullptr;
    Status created =
        detail::Check(sqli_pool_create(&raw, native.get(), size), nullptr, "pool create");
    if (!created.ok()) return created.error();
    return Pool(detail::PoolHandle(raw));
}

Result<PooledConnection> Pool::Acquire() {
    sqli_conn_t* conn = nullptr;
    Status status = detail::Check(sqli_pool_acquire(handle_.get(), &conn), nullptr, "pool acquire");
    if (!status.ok()) return status.error();
    return PooledConnection(detail::PoolLeaseHandle(conn, {handle_.get()}));
}

Result<std::optional<PooledConnection>> Pool::TryAcquire() {
    sqli_conn_t* conn = nullptr;
    const sqli_status status = sqli_pool_try_acquire(handle_.get(), &conn);
    if (status == SQLI_TIMEOUT) return std::optional<PooledConnection>();
    if (status != SQLI_OK) return detail::MakeError(status, nullptr, "pool acquire");
    return std::optional<PooledConnection>(
        PooledConnection(detail::PoolLeaseHandle(conn, {handle_.get()})));
}

Result<std::optional<PooledConnection>> Pool::Acquire(std::chrono::milliseconds timeout) {
    constexpr auto kMaxTimeoutMs = static_cast<std::int64_t>(std::numeric_limits<uint32_t>::max());
    const auto ms = std::clamp<std::int64_t>(timeout.count(), 0, kMaxTimeoutMs);
    sqli_conn_t* conn = nullptr;
    const sqli_status status =
        sqli_pool_acquire_timeout(handle_.get(), &conn, static_cast<uint32_t>(ms));
    if (status == SQLI_TIMEOUT) return std::optional<PooledConnection>();
    if (status != SQLI_OK) return detail::MakeError(status, nullptr, "pool acquire");
    return std::optional<PooledConnection>(
        PooledConnection(detail::PoolLeaseHandle(conn, {handle_.get()})));
}

Status Pool::Close() {
    if (!handle_) return detail::MakeLocalError(StatusCode::kInvalidState, "pool close", "closed");
    Status destroyed = detail::Check(sqli_pool_destroy(handle_.get()), nullptr, "pool close");
    if (!destroyed.ok()) return destroyed;  // the pool stays alive for a later retry
    (void)handle_.release();                // OWNERSHIP: freed by sqli_pool_destroy
    return OkStatus();
}

}  // namespace sqlixx
