// Smart large objects (BLOB / CLOB).
#ifndef SQLIXX_SBLOB_H_
#define SQLIXX_SBLOB_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sqlixx/handles.h"
#include "sqlixx/result.h"

namespace sqlixx {

class Session;

enum class SblobType { kBlob = 0, kClob = 1 };

// Open modes (SQLI_LO_*).
enum class LoMode : int { kAppend = 1, kWriteOnly = 2, kReadOnly = 4, kReadWrite = 8 };

struct SblobOptions {
    std::optional<std::string> sbspace;  // empty: column or server default
    std::optional<std::int64_t> estimated_bytes;
    std::optional<std::int64_t> maximum_bytes;
    std::optional<std::int32_t> extent_kib;
    std::uint32_t create_flags = 0;
    LoMode open_mode = LoMode::kWriteOnly;
};

// A Smart-LOB created on the server for upload and bound as an INSERT/UPDATE parameter.
// Move-only; borrows the connection.
//
// The destructor closes the open descriptor but never deletes server data: call Release() to
// free an object that was not stored in a row.
class Sblob {
 public:
    [[nodiscard]] static Result<Sblob> Create(Session& session,
                                              SblobType type,
                                              const SblobOptions& options = {});

    [[nodiscard]] Status Write(std::span<const std::uint8_t> data);
    // Pulls data from `source` until it supplies 0 bytes or fails. `source` fills the buffer
    // it is given and returns the number of bytes supplied. Returns the bytes written.
    [[nodiscard]] Result<std::uint64_t> WriteStream(
        const std::function<Result<std::size_t>(std::span<std::uint8_t> buffer)>& source);
    // Closes the upload descriptor; the object stays bindable.
    [[nodiscard]] Status Close();
    // Frees an unreferenced server object.
    [[nodiscard]] Status Release();

    [[nodiscard]] Result<bool> is_open() const;
    [[nodiscard]] Result<SblobType> type() const;

    [[nodiscard]] sqli_sblob* native() const noexcept { return handle_.get(); }

 private:
    explicit Sblob(detail::SblobHandle handle) noexcept : handle_(std::move(handle)) {}
    [[nodiscard]] sqli_conn* conn() const noexcept { return handle_.get_deleter().conn; }

    detail::SblobHandle handle_;
};

// An independent read cursor over a created Smart-LOB. Move-only; closes on destruction.
class SblobReader {
 public:
    [[nodiscard]] static Result<SblobReader> Open(Session& session, const Sblob& source);

    // Returns the bytes read; 0 at the end.
    [[nodiscard]] Result<std::size_t> Read(std::span<std::uint8_t> buffer);
    // Moves by a signed offset relative to the current position, then reads.
    [[nodiscard]] Result<std::size_t> ReadSeek(std::int64_t relative_offset,
                                               std::span<std::uint8_t> buffer);
    // Reads everything from the current position.
    [[nodiscard]] Result<std::vector<std::uint8_t>> ReadAll();
    [[nodiscard]] Status Close();

 private:
    explicit SblobReader(detail::SblobReaderHandle handle) noexcept : handle_(std::move(handle)) {}

    detail::SblobReaderHandle handle_;
};

// A low-level Smart-LOB descriptor opened from a locator or an open query. Move-only; closes
// on destruction.
class LoDescriptor {
 public:
    [[nodiscard]] static Result<LoDescriptor> Open(Session& session,
                                                   const std::string& locator_hex,
                                                   LoMode mode);
    [[nodiscard]] static Result<LoDescriptor> OpenClob(Session& session,
                                                       const std::string& locator_hex,
                                                       LoMode mode);
    [[nodiscard]] static Result<LoDescriptor> OpenQuery(Session& session,
                                                        const std::string& open_sql);
    LoDescriptor(LoDescriptor&& other) noexcept;
    LoDescriptor& operator=(LoDescriptor&& other) noexcept;
    LoDescriptor(const LoDescriptor&) = delete;
    LoDescriptor& operator=(const LoDescriptor&) = delete;
    ~LoDescriptor();

    [[nodiscard]] Result<std::size_t> Read(std::span<std::uint8_t> buffer);
    // Reads at an absolute offset.
    [[nodiscard]] Result<std::size_t> ReadAt(std::int64_t offset, std::span<std::uint8_t> buffer);
    [[nodiscard]] Result<std::size_t> Write(std::span<const std::uint8_t> data);
    [[nodiscard]] Status Close();

 private:
    static constexpr int kClosed = -1;

    LoDescriptor(sqli_conn* conn, int fd) noexcept : conn_(conn), fd_(fd) {}
    void CloseQuietly() noexcept;

    sqli_conn* conn_;  // OWNERSHIP: borrowed
    int fd_;           // server descriptor, kClosed when closed
};

}  // namespace sqlixx

#endif  // SQLIXX_SBLOB_H_
