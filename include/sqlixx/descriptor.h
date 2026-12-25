// Column and parameter metadata snapshots.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "sqlixx/temporal.h"
#include "sqlixx/types.h"

struct sqli_descriptor;

namespace sqlixx {

// Metadata of one column or parameter. Text fields are raw server-encoded bytes; optional
// fields are empty when the server did not supply them.
struct FieldInfo {
    std::optional<std::string> name;
    std::optional<std::string> type_owner;  // owner of an extended type
    std::optional<std::string> type_name;   // name of an extended / named row type
    ColumnType type = ColumnType::kNull;
    std::uint32_t encoded_length = 0;
    std::optional<std::uint8_t> precision;  // DECIMAL / MONEY
    std::optional<std::uint8_t> scale;
    std::optional<TemporalRange> temporal_range;  // DATETIME / INTERVAL
};

// A reference counted, immutable metadata snapshot. Copies share the snapshot, which stays
// valid after the statement or result it came from is destroyed.
class Descriptor {
 public:
    Descriptor() noexcept = default;
    // Takes over one reference.
    explicit Descriptor(sqli_descriptor* adopted) noexcept : descriptor_(adopted) {}
    Descriptor(const Descriptor& other) noexcept;
    Descriptor(Descriptor&& other) noexcept;
    Descriptor& operator=(Descriptor other) noexcept;
    ~Descriptor();

    explicit operator bool() const noexcept { return descriptor_ != nullptr; }
    std::size_t size() const;
    FieldInfo field(std::size_t index) const;

    sqli_descriptor* native() const noexcept { return descriptor_; }

 private:
    sqli_descriptor* descriptor_ = nullptr;  // OWNERSHIP: one reference
};

}  // namespace sqlixx
