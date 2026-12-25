// Plain value types shared by the sqlixx API.
#ifndef SQLIXX_TYPES_H_
#define SQLIXX_TYPES_H_

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "sqlixx/result.h"

namespace sqlixx {

// Informix column types (values of sqli_column_type).
enum class ColumnType : int {
    kChar = 0,
    kSmallInt = 1,
    kInt = 2,
    kFloat = 3,
    kSmallFloat = 4,
    kDecimal = 5,
    kSerial = 6,
    kDate = 7,
    kMoney = 8,
    kNull = 9,
    kDateTime = 10,
    kByte = 11,
    kText = 12,
    kVarChar = 13,
    kInterval = 14,
    kNChar = 15,
    kNVarChar = 16,
    kInt8 = 17,
    kSerial8 = 18,
    kSet = 19,
    kMultiset = 20,
    kList = 21,
    kRow = 22,
    kLVarChar = 40,
    kBool = 41,
    kDBoolean = 45,
    kBigInt = 52,
    kBigSerial = 53,
    kClob = 101,
    kBlob = 102,
};

// Name of a column type ("VARCHAR"), "UNKNOWN(<n>)" otherwise.
[[nodiscard]] std::string ColumnTypeName(ColumnType type);

enum class CursorType { kForwardOnly = 1003, kScrollInsensitive = 1004 };
enum class Holdability { kHoldOverCommit = 1, kCloseAtCommit = 2 };

enum class Isolation {
    kCommittedRead = 0,
    kRepeatableRead = 1,
    kSerializable = 3,
    kCursorStability = 4,
};

struct QueryOptions {
    CursorType cursor_type = CursorType::kForwardOnly;
    Holdability holdability = Holdability::kCloseAtCommit;
};

// Connection settings. Open() requires hostname, service (a TCP port), database and username.
struct ConnectParams {
    std::string server;    // INFORMIXSERVER, e.g. "ol_informix"
    std::string hostname;  // host name or IP
    std::string service;   // TCP port, e.g. "9088"
    std::string database;
    std::string username;
    std::string password;
    std::string client_locale = "en_US.utf8";  // Informix spelling; "en_US.UTF-8" is rejected
    std::string db_locale;                     // empty: server default
    bool ssl_enable = false;
    bool ssl_verify_peer = false;
    std::string ssl_ca_file;
};

// One line of an Informix sqlhosts file.
struct SqlhostsEntry {
    std::string server_name;
    std::string protocol;  // "onsoctcp", "onsocssl", ...
    std::string hostname;
    std::string service;
    std::string options;
};

// Parses an sqlhosts file. A given path must name a file (kIoError otherwise). Without a path
// $INFORMIXDIR/etc/sqlhosts or /etc/sqlhosts is read, and a missing default file yields no
// entries.
[[nodiscard]] Result<std::vector<SqlhostsEntry>> ParseSqlhosts(
    const std::optional<std::filesystem::path>& path = std::nullopt);

struct RetryAdvice {
    bool should_retry = false;
    std::chrono::milliseconds delay{0};
};

}  // namespace sqlixx

#endif  // SQLIXX_TYPES_H_
