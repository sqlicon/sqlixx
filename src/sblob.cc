#include "sqlixx/sblob.h"

#include <exception>
#include <utility>

#include <libsqli/sqli_sblob.h>

#include "internal.h"
#include "sqlixx/session.h"

namespace sqlixx {

namespace {

sqli_sblob_t* Valid(sqli_sblob_t* lob) {
    if (lob == nullptr) throw Error(Status::kInvalidState, "sblob: moved-from");
    return lob;
}

}  // namespace

// --- Sblob --------------------------------------------------------------------------------

Sblob Sblob::Create(Session& session, SblobType type, const SblobOptions& options) {
    sqli_sblob_options raw{};
    raw.sbspace = options.sbspace ? options.sbspace->c_str() : nullptr;
    raw.estimated_bytes = options.estimated_bytes.value_or(-1);
    raw.maximum_bytes = options.maximum_bytes.value_or(-1);
    raw.extent_kib = options.extent_kib.value_or(-1);
    raw.create_flags = options.create_flags;
    raw.open_mode = static_cast<int>(options.open_mode);
    sqli_sblob_t* lob = nullptr;
    detail::Check(
        sqli_sblob_create(session.native(), static_cast<sqli_sblob_type>(type), &raw, &lob),
        session.native(),
        "sblob create");
    return Sblob(lob, session.native());
}

Sblob::Sblob(Sblob&& other) noexcept
    : lob_(std::exchange(other.lob_, nullptr)), conn_(other.conn_) {}

Sblob& Sblob::operator=(Sblob&& other) noexcept {
    if (this != &other) {
        Reset();
        lob_ = std::exchange(other.lob_, nullptr);
        conn_ = other.conn_;
    }
    return *this;
}

Sblob::~Sblob() {
    Reset();
}

void Sblob::Reset() noexcept {
    if (lob_ == nullptr) return;
    bool open = false;
    if (sqli_sblob_is_open(lob_, &open) == SQLI_OK && open) sqli_sblob_close_created(conn_, lob_);
    sqli_sblob_destroy(lob_);
    lob_ = nullptr;
}

void Sblob::Write(std::span<const std::uint8_t> data) {
    detail::Check(sqli_sblob_write_buffer(conn_, Valid(lob_), data.data(), data.size()),
                  conn_,
                  "sblob write");
}

std::uint64_t Sblob::WriteStream(
    const std::function<std::size_t(std::span<std::uint8_t>)>& source) {
    struct Context {
        const std::function<std::size_t(std::span<std::uint8_t>)>* source;
        std::exception_ptr error;
    } context{&source, nullptr};
    auto trampoline = [](void* ctx, unsigned char* buffer, size_t capacity, size_t* read) {
        auto* state = static_cast<Context*>(ctx);
        try {
            const std::size_t n = (*state->source)({buffer, capacity});
            if (n > capacity) return SQLI_OUT_OF_RANGE;
            *read = n;
            return SQLI_OK;
        } catch (...) {
            state->error = std::current_exception();
            return SQLI_CANCELED;
        }
    };
    uint64_t written = 0;
    sqli_status status =
        sqli_sblob_write_stream(conn_, Valid(lob_), trampoline, &context, &written);
    if (context.error) std::rethrow_exception(context.error);
    detail::Check(status, conn_, "sblob write");
    return written;
}

void Sblob::Close() {
    detail::Check(sqli_sblob_close_created(conn_, Valid(lob_)), conn_, "sblob close");
}

void Sblob::Release() {
    detail::Check(sqli_sblob_release(conn_, Valid(lob_)), conn_, "sblob release");
}

bool Sblob::is_open() const {
    bool open = false;
    detail::Check(sqli_sblob_is_open(Valid(lob_), &open), nullptr, "sblob state");
    return open;
}

SblobType Sblob::type() const {
    sqli_sblob_type type = SQLI_SBLOB_BLOB;
    detail::Check(sqli_sblob_get_type(Valid(lob_), &type), nullptr, "sblob type");
    return static_cast<SblobType>(type);
}

// --- SblobReader --------------------------------------------------------------------------

SblobReader::SblobReader(Session& session, const Sblob& source) : reader_(nullptr) {
    detail::Check(sqli_sblob_reader_open(session.native(), Valid(source.native()), &reader_),
                  session.native(),
                  "sblob reader open");
}

SblobReader::SblobReader(SblobReader&& other) noexcept
    : reader_(std::exchange(other.reader_, nullptr)) {}

SblobReader& SblobReader::operator=(SblobReader&& other) noexcept {
    if (this != &other) {
        Reset();
        reader_ = std::exchange(other.reader_, nullptr);
    }
    return *this;
}

SblobReader::~SblobReader() {
    Reset();
}

void SblobReader::Reset() noexcept {
    if (reader_ == nullptr) return;
    sqli_sblob_reader_close(reader_);
    sqli_sblob_reader_destroy(reader_);
    reader_ = nullptr;
}

namespace {

sqli_sblob_read_cursor_t* Valid(sqli_sblob_read_cursor_t* reader) {
    if (reader == nullptr) throw Error(Status::kInvalidState, "sblob reader: moved-from");
    return reader;
}

}  // namespace

std::size_t SblobReader::Read(std::span<std::uint8_t> buffer) {
    size_t read = 0;
    detail::Check(sqli_sblob_reader_read(Valid(reader_), buffer.data(), buffer.size(), &read),
                  nullptr,
                  "sblob read");
    return read;
}

std::size_t SblobReader::ReadSeek(std::int64_t relative_offset, std::span<std::uint8_t> buffer) {
    size_t read = 0;
    detail::Check(sqli_sblob_reader_read_seek(
                      Valid(reader_), relative_offset, buffer.data(), buffer.size(), &read),
                  nullptr,
                  "sblob read");
    return read;
}

std::vector<std::uint8_t> SblobReader::ReadAll() {
    std::vector<std::uint8_t> data;
    std::vector<std::uint8_t> chunk(1024 * 1024);
    for (;;) {
        const std::size_t n = Read(chunk);
        if (n == 0) break;
        data.insert(data.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(n));
    }
    return data;
}

void SblobReader::Close() {
    detail::Check(sqli_sblob_reader_close(Valid(reader_)), nullptr, "sblob reader close");
}

// --- LoDescriptor -------------------------------------------------------------------------

LoDescriptor LoDescriptor::Open(Session& session, const std::string& locator_hex, LoMode mode) {
    int fd = -1;
    detail::Check(sqli_sblob_open(session.native(),
                                  detail::CString(locator_hex, "lo open").c_str(),
                                  static_cast<int>(mode),
                                  &fd),
                  session.native(),
                  "lo open");
    return LoDescriptor(session.native(), fd);
}

LoDescriptor LoDescriptor::OpenClob(Session& session, const std::string& locator_hex, LoMode mode) {
    int fd = -1;
    detail::Check(sqli_sblob_open_clob(session.native(),
                                       detail::CString(locator_hex, "lo open").c_str(),
                                       static_cast<int>(mode),
                                       &fd),
                  session.native(),
                  "lo open");
    return LoDescriptor(session.native(), fd);
}

LoDescriptor LoDescriptor::OpenQuery(Session& session, const std::string& open_sql) {
    int fd = -1;
    detail::Check(
        sqli_sblob_open_query(session.native(), detail::CString(open_sql, "lo open").c_str(), &fd),
        session.native(),
        "lo open");
    return LoDescriptor(session.native(), fd);
}

LoDescriptor::LoDescriptor(LoDescriptor&& other) noexcept
    : conn_(other.conn_), fd_(std::exchange(other.fd_, -1)) {}

LoDescriptor& LoDescriptor::operator=(LoDescriptor&& other) noexcept {
    if (this != &other) {
        Reset();
        conn_ = other.conn_;
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

LoDescriptor::~LoDescriptor() {
    Reset();
}

void LoDescriptor::Reset() noexcept {
    if (fd_ < 0) return;
    sqli_sblob_close(conn_, fd_);
    fd_ = -1;
}

std::size_t LoDescriptor::Read(std::span<std::uint8_t> buffer) {
    if (fd_ < 0) throw Error(Status::kInvalidState, "lo: closed");
    size_t read = 0;
    detail::Check(
        sqli_sblob_read(conn_, fd_, buffer.data(), buffer.size(), &read), conn_, "lo read");
    return read;
}

std::size_t LoDescriptor::ReadAt(std::int64_t offset, std::span<std::uint8_t> buffer) {
    if (fd_ < 0) throw Error(Status::kInvalidState, "lo: closed");
    size_t read = 0;
    detail::Check(sqli_sblob_read_seek(conn_, fd_, offset, buffer.data(), buffer.size(), &read),
                  conn_,
                  "lo read");
    return read;
}

std::size_t LoDescriptor::Write(std::span<const std::uint8_t> data) {
    if (fd_ < 0) throw Error(Status::kInvalidState, "lo: closed");
    size_t written = 0;
    detail::Check(
        sqli_sblob_write(conn_, fd_, data.data(), data.size(), &written), conn_, "lo write");
    return written;
}

void LoDescriptor::Close() {
    if (fd_ < 0) return;
    const int fd = std::exchange(fd_, -1);
    detail::Check(sqli_sblob_close(conn_, fd), conn_, "lo close");
}

}  // namespace sqlixx
