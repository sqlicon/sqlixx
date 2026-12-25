// Smart large objects (BLOB / CLOB).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct sqli_sblob;
struct sqli_sblob_read_cursor;
struct sqli_conn;

namespace sqlixx {

class Session;

enum class SblobType { kBlob = 0, kClob = 1 };

// Open modes (SQLI_LO_*).
enum class LoMode : int { kAppend = 1, kWriteOnly = 2, kReadOnly = 4, kReadWrite = 8 };

struct SblobOptions {
    std::optional<std::string> sbspace;  // empty: column / server default
    std::optional<std::int64_t> estimated_bytes;
    std::optional<std::int64_t> maximum_bytes;
    std::optional<std::int32_t> extent_kib;
    std::uint32_t create_flags = 0;
    LoMode open_mode = LoMode::kWriteOnly;
};

// A Smart-LOB created on the server for upload, to be bound as an INSERT/UPDATE parameter.
// Move-only; borrows the connection.
//
// The destructor closes the open descriptor but never deletes server data: call Release()
// to free an object that was not stored in a row.
//
//   auto lob = sqlixx::Sblob::Create(db, sqlixx::SblobType::kBlob);
//   lob.Write(bytes);
//   lob.Close();
//   db.Prepare("INSERT INTO docs (body) VALUES (?)").Execute(lob);
class Sblob {
 public:
    static Sblob Create(Session& session, SblobType type, const SblobOptions& options = {});
    Sblob(Sblob&& other) noexcept;
    Sblob& operator=(Sblob&& other) noexcept;
    Sblob(const Sblob&) = delete;
    Sblob& operator=(const Sblob&) = delete;
    ~Sblob();

    void Write(std::span<const std::uint8_t> data);
    // Pulls data from `source` until it returns 0 bytes; returns the bytes written.
    std::uint64_t WriteStream(const std::function<std::size_t(std::span<std::uint8_t>)>& source);
    // Closes the upload descriptor; the object stays bindable.
    void Close();
    // Frees an unreferenced server object.
    void Release();

    bool is_open() const;
    SblobType type() const;

    sqli_sblob* native() const noexcept { return lob_; }

 private:
    Sblob(sqli_sblob* adopted, sqli_conn* conn) noexcept : lob_(adopted), conn_(conn) {}
    void Reset() noexcept;

    sqli_sblob* lob_;  // OWNERSHIP: owned client handle
    sqli_conn* conn_;  // OWNERSHIP: borrowed
};

// An independent read cursor over a created Smart-LOB. Move-only; closes on destruction.
//
// Known libsqli issue (20a9b27): a read that leaves data behind stalls until the I/O timeout,
// so read with a buffer at least as large as the remaining data. ReadAll() reads 1 MiB per
// call.
class SblobReader {
 public:
    SblobReader(Session& session, const Sblob& source);
    SblobReader(SblobReader&& other) noexcept;
    SblobReader& operator=(SblobReader&& other) noexcept;
    SblobReader(const SblobReader&) = delete;
    SblobReader& operator=(const SblobReader&) = delete;
    ~SblobReader();

    // Returns the bytes read; 0 at the end.
    std::size_t Read(std::span<std::uint8_t> buffer);
    // Moves by a signed offset relative to the current position, then reads.
    std::size_t ReadSeek(std::int64_t relative_offset, std::span<std::uint8_t> buffer);
    // Reads everything from the current position (see the known issue above).
    std::vector<std::uint8_t> ReadAll();
    void Close();

 private:
    void Reset() noexcept;

    sqli_sblob_read_cursor* reader_;  // OWNERSHIP: owned
};

// A low-level Smart-LOB descriptor opened from a locator or an open query. Move-only;
// closes on destruction.
class LoDescriptor {
 public:
    static LoDescriptor Open(Session& session, const std::string& locator_hex, LoMode mode);
    static LoDescriptor OpenClob(Session& session, const std::string& locator_hex, LoMode mode);
    static LoDescriptor OpenQuery(Session& session, const std::string& open_sql);
    LoDescriptor(LoDescriptor&& other) noexcept;
    LoDescriptor& operator=(LoDescriptor&& other) noexcept;
    LoDescriptor(const LoDescriptor&) = delete;
    LoDescriptor& operator=(const LoDescriptor&) = delete;
    ~LoDescriptor();

    std::size_t Read(std::span<std::uint8_t> buffer);
    // Absolute offset.
    std::size_t ReadAt(std::int64_t offset, std::span<std::uint8_t> buffer);
    std::size_t Write(std::span<const std::uint8_t> data);
    void Close();

    int fd() const noexcept { return fd_; }

 private:
    LoDescriptor(sqli_conn* conn, int fd) noexcept : conn_(conn), fd_(fd) {}
    void Reset() noexcept;

    sqli_conn* conn_;  // OWNERSHIP: borrowed
    int fd_;           // -1 when closed
};

}  // namespace sqlixx
