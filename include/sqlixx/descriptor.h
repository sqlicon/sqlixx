// Column and parameter metadata snapshots.
#ifndef SQLIXX_DESCRIPTOR_H_
#define SQLIXX_DESCRIPTOR_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "sqlixx/handles.h"
#include "sqlixx/result.h"
#include "sqlixx/temporal.h"
#include "sqlixx/types.h"

namespace sqlixx {

// Metadata of one column or parameter. Text fields are the raw server-encoded bytes; optional
// fields are empty when the server did not supply them.
struct FieldInfo {
    std::optional<std::string> name;
    std::optional<std::string> type_owner;  // owner of an extended type
    std::optional<std::string> type_name;   // name of an extended or named row type
    std::optional<ColumnType> type;         // empty for types libsqli does not recognize
    std::uint32_t encoded_length = 0;
    std::optional<std::uint8_t> precision;        // DECIMAL / MONEY
    std::optional<std::uint8_t> scale;            // DECIMAL / MONEY
    std::optional<TemporalRange> temporal_range;  // DATETIME / INTERVAL
};

// An immutable metadata snapshot. It stays valid after the statement or result it came from
// is destroyed. Move-only.
class Descriptor {
 public:
    // Takes over the reference returned by libsqli; `handle` must not be null.
    explicit Descriptor(detail::DescriptorHandle handle) noexcept : handle_(std::move(handle)) {}

    [[nodiscard]] Result<std::size_t> size() const;
    [[nodiscard]] Result<FieldInfo> field(std::size_t index) const;

    [[nodiscard]] sqli_descriptor* native() const noexcept { return handle_.get(); }

 private:
    detail::DescriptorHandle handle_;
};

}  // namespace sqlixx

#endif  // SQLIXX_DESCRIPTOR_H_
