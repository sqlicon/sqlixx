#include "sqlixx/pool.h"

#include <utility>

#include <libsqli/sqli.h>

#include "internal.h"

namespace sqlixx {

namespace {

const char* OrNull(const std::string& text) {
    return text.empty() ? nullptr : text.c_str();
}

sqli_pool_t* Valid(sqli_pool_t* pool) {
    if (pool == nullptr) throw Error(Status::kInvalidState, "pool: moved-from or destroyed");
    return pool;
}

}  // namespace

// --- PooledConnection ---------------------------------------------------------------------

PooledConnection::PooledConnection(PooledConnection&& other) noexcept
    : Session(std::exchange(other.conn_, nullptr)), pool_(std::exchange(other.pool_, nullptr)) {}

PooledConnection& PooledConnection::operator=(PooledConnection&& other) noexcept {
    if (this != &other) {
        ReleaseNoThrow();
        conn_ = std::exchange(other.conn_, nullptr);
        pool_ = std::exchange(other.pool_, nullptr);
    }
    return *this;
}

PooledConnection::~PooledConnection() {
    ReleaseNoThrow();
}

void PooledConnection::Release() {
    if (conn_ == nullptr) return;
    detail::Check(sqli_pool_release(pool_, conn_), conn_, "pool release");
    conn_ = nullptr;
    pool_ = nullptr;
}

void PooledConnection::ReleaseNoThrow() noexcept {
    if (conn_ == nullptr) return;
    // A rejected release keeps the lease in the pool's books; the pool reports it when it is
    // destroyed. Nothing else can be done from a destructor.
    sqli_pool_release(pool_, conn_);
    conn_ = nullptr;
    pool_ = nullptr;
}

// --- Pool ---------------------------------------------------------------------------------

Pool::Pool(const ConnectParams& params, std::size_t size) : pool_(nullptr) {
    sqli_connect_params raw{};
    raw.server = OrNull(params.server);
    raw.hostname = OrNull(params.hostname);
    raw.service = OrNull(params.service);
    raw.database = OrNull(params.database);
    raw.username = OrNull(params.username);
    raw.password = OrNull(params.password);
    raw.client_locale = OrNull(params.client_locale);
    raw.db_locale = OrNull(params.db_locale);
    raw.ssl_enable = params.ssl_enable;
    raw.ssl_verify_peer = params.ssl_verify_peer;
    raw.ssl_ca_file = OrNull(params.ssl_ca_file);
    detail::Check(sqli_pool_create(&pool_, &raw, size), nullptr, "pool create");
}

Pool::Pool(Pool&& other) noexcept : pool_(std::exchange(other.pool_, nullptr)) {}

Pool& Pool::operator=(Pool&& other) noexcept {
    std::swap(pool_, other.pool_);
    return *this;
}

Pool::~Pool() {
    if (pool_ != nullptr) sqli_pool_destroy(pool_);
}

PooledConnection Pool::Acquire() {
    sqli_conn_t* conn = nullptr;
    detail::Check(sqli_pool_acquire(Valid(pool_), &conn), nullptr, "pool acquire");
    return PooledConnection(pool_, conn);
}

std::optional<PooledConnection> Pool::TryAcquire() {
    sqli_conn_t* conn = nullptr;
    sqli_status status = sqli_pool_try_acquire(Valid(pool_), &conn);
    if (status == SQLI_OK && conn != nullptr) return PooledConnection(pool_, conn);
    if (status == SQLI_OK || status == SQLI_TIMEOUT || status == SQLI_LIMIT_EXCEEDED) {
        return std::nullopt;
    }
    detail::Throw(status, nullptr, "pool acquire");
}

std::optional<PooledConnection> Pool::Acquire(std::chrono::milliseconds timeout) {
    sqli_conn_t* conn = nullptr;
    const auto ms = timeout.count() < 0 ? 0 : timeout.count();
    sqli_status status = sqli_pool_acquire_timeout(
        Valid(pool_), &conn, ms > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(ms));
    if (status == SQLI_TIMEOUT) return std::nullopt;
    detail::Check(status, nullptr, "pool acquire");
    return PooledConnection(pool_, conn);
}

void Pool::Destroy() {
    if (pool_ == nullptr) return;
    detail::Check(sqli_pool_destroy(pool_), nullptr, "pool destroy");
    pool_ = nullptr;
}

}  // namespace sqlixx
