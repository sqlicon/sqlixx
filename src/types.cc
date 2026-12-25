#include "sqlixx/types.h"

#include <cstdlib>
#include <memory>
#include <system_error>

#include <libsqli/sqli.h>

#include "internal.h"

namespace sqlixx {

std::string ColumnTypeName(ColumnType type) {
    switch (type) {
        case ColumnType::kChar:
            return "CHAR";
        case ColumnType::kSmallInt:
            return "SMALLINT";
        case ColumnType::kInt:
            return "INTEGER";
        case ColumnType::kFloat:
            return "FLOAT";
        case ColumnType::kSmallFloat:
            return "SMALLFLOAT";
        case ColumnType::kDecimal:
            return "DECIMAL";
        case ColumnType::kSerial:
            return "SERIAL";
        case ColumnType::kDate:
            return "DATE";
        case ColumnType::kMoney:
            return "MONEY";
        case ColumnType::kNull:
            return "NULL";
        case ColumnType::kDateTime:
            return "DATETIME";
        case ColumnType::kByte:
            return "BYTE";
        case ColumnType::kText:
            return "TEXT";
        case ColumnType::kVarChar:
            return "VARCHAR";
        case ColumnType::kInterval:
            return "INTERVAL";
        case ColumnType::kNChar:
            return "NCHAR";
        case ColumnType::kNVarChar:
            return "NVARCHAR";
        case ColumnType::kInt8:
            return "INT8";
        case ColumnType::kSerial8:
            return "SERIAL8";
        case ColumnType::kSet:
            return "SET";
        case ColumnType::kMultiset:
            return "MULTISET";
        case ColumnType::kList:
            return "LIST";
        case ColumnType::kRow:
            return "ROW";
        case ColumnType::kLVarChar:
            return "LVARCHAR";
        case ColumnType::kBool:
            return "BOOLEAN";
        case ColumnType::kDBoolean:
            return "DBOOLEAN";
        case ColumnType::kBigInt:
            return "BIGINT";
        case ColumnType::kBigSerial:
            return "BIGSERIAL";
        case ColumnType::kClob:
            return "CLOB";
        case ColumnType::kBlob:
            return "BLOB";
    }
    return "UNKNOWN(" + std::to_string(static_cast<int>(type)) + ")";
}

namespace {

struct FreeDeleter {
    void operator()(sqli_sqlhosts_entry* entries) const noexcept { std::free(entries); }
};

}  // namespace

Result<std::vector<SqlhostsEntry>> ParseSqlhosts(const std::optional<std::filesystem::path>& path) {
    // libsqli treats a missing file as empty, which is right for the default location only.
    if (path) {
        std::error_code error;
        if (!std::filesystem::is_regular_file(*path, error)) {
            return detail::MakeLocalError(
                StatusCode::kIoError, "parse sqlhosts", "not a file: " + path->string());
        }
    }
    // libsqli opens the file with fopen, which takes the narrow native encoding.
    const std::string file = path ? path->string() : std::string();
    sqli_sqlhosts_entry* raw = nullptr;
    int count = 0;
    Status parsed = detail::Check(sqli_parse_sqlhosts(path ? file.c_str() : nullptr, &raw, &count),
                                  nullptr,
                                  "parse sqlhosts");
    if (!parsed.ok()) return parsed.error();
    // OWNERSHIP: libsqli returns a malloc'd array that the caller frees.
    const std::unique_ptr<sqli_sqlhosts_entry, FreeDeleter> entries(raw);
    std::vector<SqlhostsEntry> result;
    result.reserve(count > 0 ? static_cast<std::size_t>(count) : 0);
    for (int i = 0; i < count; ++i) {
        const sqli_sqlhosts_entry& entry = entries.get()[i];
        result.push_back(
            {entry.server_name, entry.protocol, entry.hostname, entry.service, entry.options});
    }
    return result;
}

}  // namespace sqlixx
