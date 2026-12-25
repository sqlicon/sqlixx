#include "sqlixx/descriptor.h"

#include <utility>

#include <libsqli/sqli.h>
#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "temporal_internal.h"

namespace sqlixx {

namespace {

std::optional<std::string> Text(sqli_status status, const sqli_descriptor_bytes_t& bytes) {
    if (status != SQLI_OK || !bytes.available) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(bytes.data), bytes.length);
}

}  // namespace

Descriptor::Descriptor(const Descriptor& other) noexcept : descriptor_(other.descriptor_) {
    // Retaining a valid descriptor only fails on reference count overflow; then the copy is
    // empty rather than sharing an unaccounted reference.
    if (descriptor_ != nullptr && sqli_descriptor_retain(descriptor_) != SQLI_OK) {
        descriptor_ = nullptr;
    }
}

Descriptor::Descriptor(Descriptor&& other) noexcept
    : descriptor_(std::exchange(other.descriptor_, nullptr)) {}

Descriptor& Descriptor::operator=(Descriptor other) noexcept {
    std::swap(descriptor_, other.descriptor_);
    return *this;
}

Descriptor::~Descriptor() {
    sqli_descriptor_release(descriptor_);
}

std::size_t Descriptor::size() const {
    if (descriptor_ == nullptr) return 0;
    size_t count = 0;
    detail::Check(sqli_descriptor_get_field_count(descriptor_, &count), nullptr, "descriptor");
    return count;
}

FieldInfo Descriptor::field(std::size_t index) const {
    if (descriptor_ == nullptr) throw Error(Status::kInvalidState, "descriptor: empty");
    const sqli_descriptor_field_t* field = nullptr;
    detail::Check(
        sqli_descriptor_get_field(descriptor_, index, &field), nullptr, "descriptor field");

    FieldInfo info;
    sqli_descriptor_bytes_t bytes{};
    info.name = Text(sqli_descriptor_field_get_name(field, &bytes), bytes);
    bytes = {};
    info.type_owner = Text(sqli_descriptor_field_get_type_owner(field, &bytes), bytes);
    bytes = {};
    info.type_name = Text(sqli_descriptor_field_get_type_name(field, &bytes), bytes);

    sqli_column_type type{};
    detail::Check(sqli_descriptor_field_get_type(field, &type), nullptr, "descriptor type");
    info.type = static_cast<ColumnType>(type);
    uint32_t length = 0;
    if (sqli_descriptor_field_get_encoded_length(field, &length) == SQLI_OK) {
        info.encoded_length = length;
    }
    uint8_t value = 0;
    if (sqli_descriptor_field_get_precision(field, &value) == SQLI_OK) info.precision = value;
    if (sqli_descriptor_field_get_scale(field, &value) == SQLI_OK) info.scale = value;
    sqli_temporal_range_t range{};
    if (sqli_descriptor_field_get_temporal_range(field, &range) == SQLI_OK) {
        info.temporal_range = detail::FromNative(range);
    }
    return info;
}

}  // namespace sqlixx
