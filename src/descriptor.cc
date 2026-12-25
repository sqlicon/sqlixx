#include "sqlixx/descriptor.h"

#include <utility>

#include <libsqli/sqli.h>
#include <libsqli/sqli_decimal.h>
#include <libsqli/sqli_temporal.h>

#include "internal.h"
#include "native_values.h"

namespace sqlixx {

namespace {

// Reads one optional property. SQLI_METADATA_UNAVAILABLE means "not supplied"; every other
// failure is reported.
template <class Native, class Getter>
Result<std::optional<Native>> ReadProperty(Getter getter,
                                           const sqli_descriptor_field_t* field,
                                           std::string_view property) {
    Native value{};
    const sqli_status status = getter(field, &value);
    if (status == SQLI_METADATA_UNAVAILABLE) return std::optional<Native>();
    if (status != SQLI_OK) return detail::MakeError(status, nullptr, property);
    return std::optional<Native>(value);
}

template <class Getter>
Result<std::optional<std::string>> ReadText(Getter getter,
                                            const sqli_descriptor_field_t* field,
                                            std::string_view property) {
    Result<std::optional<sqli_descriptor_bytes_t>> bytes =
        ReadProperty<sqli_descriptor_bytes_t>(getter, field, property);
    if (!bytes.ok()) return bytes.error();
    if (!bytes->has_value() || !(*bytes)->available) return std::optional<std::string>();
    const sqli_descriptor_bytes_t& raw = **bytes;
    return std::optional<std::string>(
        std::string(reinterpret_cast<const char*>(raw.data), raw.length));
}

// Moves a successful property into `target`; returns the error otherwise.
template <class T, class U>
Status Assign(Result<std::optional<U>> property, std::optional<T>& target) {
    if (!property.ok()) return property.error();
    if (property->has_value()) target = T(std::move(**property));
    return OkStatus();
}

}  // namespace

Result<std::size_t> Descriptor::size() const {
    size_t count = 0;
    Status status = detail::Check(
        sqli_descriptor_get_field_count(handle_.get(), &count), nullptr, "descriptor");
    if (!status.ok()) return status.error();
    return count;
}

Result<FieldInfo> Descriptor::field(std::size_t index) const {
    const sqli_descriptor_field_t* field = nullptr;
    Status status = detail::Check(
        sqli_descriptor_get_field(handle_.get(), index, &field), nullptr, "descriptor field");
    if (!status.ok()) return status.error();

    FieldInfo info;
    Result<std::optional<std::uint32_t>> length = ReadProperty<std::uint32_t>(
        sqli_descriptor_field_get_encoded_length, field, "descriptor length");
    if (!length.ok()) return length.error();
    info.encoded_length = length->value_or(0);

    Result<std::optional<sqli_column_type>> type =
        ReadProperty<sqli_column_type>(sqli_descriptor_field_get_type, field, "descriptor type");
    if (!type.ok()) return type.error();
    if (type->has_value()) info.type = static_cast<ColumnType>(**type);

    Result<std::optional<sqli_temporal_range_t>> range = ReadProperty<sqli_temporal_range_t>(
        sqli_descriptor_field_get_temporal_range, field, "descriptor range");
    if (!range.ok()) return range.error();
    if (range->has_value()) info.temporal_range = detail::FromNative(**range);

    for (Status s : {
             Assign(ReadText(sqli_descriptor_field_get_name, field, "descriptor name"), info.name),
             Assign(ReadText(sqli_descriptor_field_get_type_owner, field, "descriptor owner"),
                    info.type_owner),
             Assign(ReadText(sqli_descriptor_field_get_type_name, field, "descriptor type name"),
                    info.type_name),
             Assign(ReadProperty<std::uint8_t>(
                        sqli_descriptor_field_get_precision, field, "descriptor precision"),
                    info.precision),
             Assign(ReadProperty<std::uint8_t>(
                        sqli_descriptor_field_get_scale, field, "descriptor scale"),
                    info.scale),
         }) {
        if (!s.ok()) return s.error();
    }
    return info;
}

}  // namespace sqlixx
