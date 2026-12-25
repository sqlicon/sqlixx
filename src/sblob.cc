#include "sqlixx/sblob.h"

#include <exception>
#include <utility>

#include <libsqli/sqli_sblob.h>

#include "internal.h"
#include "sqlixx/session.h"

namespace sqlixx {

namespace {

// libsqli marks unspecified numeric creation settings with -1.
constexpr std::int64_t kUnspecified = -1;
// Chunk size of SblobReader::ReadAll.
constexpr std::size_t kReadAllChunkBytes = 64 * 1024;

}  // namespace

// --- Sblob --------------------------------------------------------------------------------

Result<Sblob> Sblob::Create(Session& session, SblobType type, const SblobOptions& options) {
    if (options.sbspace && options.sbspace->find('\0') != std::string::npos) {
        return detail::MakeLocalError(
            StatusCode::kInvalidArgument, "sblob create", "sbspace contains a NUL character");
    }
    sqli_sblob_options raw{};
    raw.sbspace = options.sbspace ? options.sbspace->c_str() : nullptr;
    raw.estimated_bytes = options.estimated_bytes.value_or(kUnspecified);
    raw.maximum_bytes = options.maximum_bytes.value_or(kUnspecified);
    raw.extent_kib = static_cast<std::int32_t>(options.extent_kib.value_or(kUnspecified));
    raw.create_flags = options.create_flags;
    raw.open_mode = static_cast<int>(options.open_mode);
    sqli_conn* conn = session.native();
    sqli_sblob_t* lob = nullptr;
    Status created =
        detail::Check(sqli_sblob_create(conn, static_cast<sqli_sblob_type>(type), &raw, &lob),
                      conn,
                      "sblob create");
    if (!created.ok()) return created.error();
    return Sblob(detail::SblobHandle(lob, {conn}));
}

Status Sblob::Write(std::span<const std::uint8_t> data) {
    return detail::Check(sqli_sblob_write_buffer(conn(), handle_.get(), data.data(), data.size()),
                         conn(),
                         "sblob write");
}

Result<std::uint64_t> Sblob::WriteStream(
    const std::function<Result<std::size_t>(std::span<std::uint8_t> buffer)>& source) {
    struct Context {
        const std::function<Result<std::size_t>(std::span<std::uint8_t>)>* source;
        std::optional<Error> failure;
    } context{&source, std::nullopt};
    // System boundary: the C library must not see a C++ exception.
    auto trampoline = [](void* opaque, unsigned char* buffer, size_t capacity, size_t* supplied) {
        auto* state = static_cast<Context*>(opaque);
        try {
            Result<std::size_t> n = (*state->source)({buffer, capacity});
            if (!n.ok()) {
                state->failure = n.error();
                return SQLI_CANCELED;
            }
            if (*n > capacity) {
                state->failure = detail::MakeLocalError(
                    StatusCode::kOutOfRange, "sblob write", "source overran its buffer");
                return SQLI_OUT_OF_RANGE;
            }
            *supplied = *n;
            return SQLI_OK;
        } catch (const std::exception& e) {
            state->failure = Error(StatusCode::kError, std::string("sblob source: ") + e.what());
        } catch (...) {
            state->failure = Error(StatusCode::kError, "sblob source: unknown exception");
        }
        return SQLI_CANCELED;
    };
    uint64_t written = 0;
    const sqli_status status =
        sqli_sblob_write_stream(conn(), handle_.get(), trampoline, &context, &written);
    if (context.failure) return *context.failure;
    if (status != SQLI_OK) return detail::MakeError(status, conn(), "sblob write");
    return written;
}

Status Sblob::Close() {
    return detail::Check(sqli_sblob_close_created(conn(), handle_.get()), conn(), "sblob close");
}

Status Sblob::Release() {
    return detail::Check(sqli_sblob_release(conn(), handle_.get()), conn(), "sblob release");
}

Result<bool> Sblob::is_open() const {
    bool open = false;
    Status status = detail::Check(sqli_sblob_is_open(handle_.get(), &open), nullptr, "sblob state");
    if (!status.ok()) return status.error();
    return open;
}

Result<SblobType> Sblob::type() const {
    sqli_sblob_type type = SQLI_SBLOB_BLOB;
    Status status = detail::Check(sqli_sblob_get_type(handle_.get(), &type), nullptr, "sblob type");
    if (!status.ok()) return status.error();
    return static_cast<SblobType>(type);
}

// --- SblobReader --------------------------------------------------------------------------

Result<SblobReader> SblobReader::Open(Session& session, const Sblob& source) {
    sqli_sblob_read_cursor_t* raw = nullptr;
    Status status = detail::Check(sqli_sblob_reader_open(session.native(), source.native(), &raw),
                                  session.native(),
                                  "sblob reader open");
    if (!status.ok()) return status.error();
    return SblobReader(detail::SblobReaderHandle(raw));
}

Result<std::size_t> SblobReader::Read(std::span<std::uint8_t> buffer) {
    size_t read = 0;
    Status status =
        detail::Check(sqli_sblob_reader_read(handle_.get(), buffer.data(), buffer.size(), &read),
                      nullptr,
                      "sblob read");
    if (!status.ok()) return status.error();
    return read;
}

Result<std::size_t> SblobReader::ReadSeek(std::int64_t relative_offset,
                                          std::span<std::uint8_t> buffer) {
    size_t read = 0;
    Status status =
        detail::Check(sqli_sblob_reader_read_seek(
                          handle_.get(), relative_offset, buffer.data(), buffer.size(), &read),
                      nullptr,
                      "sblob read");
    if (!status.ok()) return status.error();
    return read;
}

Result<std::vector<std::uint8_t>> SblobReader::ReadAll() {
    std::vector<std::uint8_t> data;
    std::vector<std::uint8_t> chunk(kReadAllChunkBytes);
    while (true) {
        Result<std::size_t> n = Read(chunk);
        if (!n.ok()) return n.error();
        if (*n == 0) return data;
        data.insert(data.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(*n));
    }
}

Status SblobReader::Close() {
    return detail::Check(sqli_sblob_reader_close(handle_.get()), nullptr, "sblob reader close");
}

// --- LoDescriptor -------------------------------------------------------------------------

namespace {

template <class OpenFn>
Result<int> OpenDescriptor(OpenFn open, sqli_conn* conn, std::string_view text) {
    Result<std::string> c_text = detail::ToCString(text, "lo open");
    if (!c_text.ok()) return c_text.error();
    int fd = -1;
    Status status = detail::Check(open(c_text->c_str(), &fd), conn, "lo open");
    if (!status.ok()) return status.error();
    return fd;
}

}  // namespace

Result<LoDescriptor> LoDescriptor::Open(Session& session,
                                        const std::string& locator_hex,
                                        LoMode mode) {
    sqli_conn* conn = session.native();
    Result<int> fd = OpenDescriptor(
        [conn, mode](const char* locator, int* out) {
            return sqli_sblob_open(conn, locator, static_cast<int>(mode), out);
        },
        conn,
        locator_hex);
    if (!fd.ok()) return fd.error();
    return LoDescriptor(conn, *fd);
}

Result<LoDescriptor> LoDescriptor::OpenClob(Session& session,
                                            const std::string& locator_hex,
                                            LoMode mode) {
    sqli_conn* conn = session.native();
    Result<int> fd = OpenDescriptor(
        [conn, mode](const char* locator, int* out) {
            return sqli_sblob_open_clob(conn, locator, static_cast<int>(mode), out);
        },
        conn,
        locator_hex);
    if (!fd.ok()) return fd.error();
    return LoDescriptor(conn, *fd);
}

Result<LoDescriptor> LoDescriptor::OpenQuery(Session& session, const std::string& open_sql) {
    sqli_conn* conn = session.native();
    Result<int> fd = OpenDescriptor(
        [conn](const char* sql, int* out) { return sqli_sblob_open_query(conn, sql, out); },
        conn,
        open_sql);
    if (!fd.ok()) return fd.error();
    return LoDescriptor(conn, *fd);
}

LoDescriptor::LoDescriptor(LoDescriptor&& other) noexcept
    : conn_(other.conn_), fd_(std::exchange(other.fd_, kClosed)) {}

LoDescriptor& LoDescriptor::operator=(LoDescriptor&& other) noexcept {
    if (this != &other) {
        CloseQuietly();
        conn_ = other.conn_;
        fd_ = std::exchange(other.fd_, kClosed);
    }
    return *this;
}

LoDescriptor::~LoDescriptor() {
    CloseQuietly();
}

void LoDescriptor::CloseQuietly() noexcept {
    if (fd_ == kClosed) return;
    // Best effort; Close() reports failures.
    (void)sqli_sblob_close(conn_, std::exchange(fd_, kClosed));
}

namespace {

Error ClosedDescriptor(std::string_view operation) {
    return detail::MakeLocalError(StatusCode::kInvalidState, operation, "descriptor is closed");
}

}  // namespace

Result<std::size_t> LoDescriptor::Read(std::span<std::uint8_t> buffer) {
    if (fd_ == kClosed) return ClosedDescriptor("lo read");
    size_t read = 0;
    Status status = detail::Check(
        sqli_sblob_read(conn_, fd_, buffer.data(), buffer.size(), &read), conn_, "lo read");
    if (!status.ok()) return status.error();
    return read;
}

Result<std::size_t> LoDescriptor::ReadAt(std::int64_t offset, std::span<std::uint8_t> buffer) {
    if (fd_ == kClosed) return ClosedDescriptor("lo read");
    size_t read = 0;
    Status status =
        detail::Check(sqli_sblob_read_seek(conn_, fd_, offset, buffer.data(), buffer.size(), &read),
                      conn_,
                      "lo read");
    if (!status.ok()) return status.error();
    return read;
}

Result<std::size_t> LoDescriptor::Write(std::span<const std::uint8_t> data) {
    if (fd_ == kClosed) return ClosedDescriptor("lo write");
    size_t written = 0;
    Status status = detail::Check(
        sqli_sblob_write(conn_, fd_, data.data(), data.size(), &written), conn_, "lo write");
    if (!status.ok()) return status.error();
    return written;
}

Status LoDescriptor::Close() {
    if (fd_ == kClosed) return ClosedDescriptor("lo close");
    return detail::Check(sqli_sblob_close(conn_, std::exchange(fd_, kClosed)), conn_, "lo close");
}

}  // namespace sqlixx
