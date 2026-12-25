// Error reporting and handle lifetimes: no server required.
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "sqlixx/sqlixx.h"

namespace sqlixx {
namespace {

TEST(Status, HasLibraryNames) {
    EXPECT_STREQ(StatusName(Status::kIoError), "SQLI_IO_ERROR");
    EXPECT_STRNE(StatusDescription(Status::kAuthFailed), "");
}

TEST(Status, LooksUpInformixMessages) {
    EXPECT_FALSE(ErrorMessage(-206).empty());
}

TEST(ColumnType, HasNames) {
    EXPECT_EQ(ColumnTypeName(ColumnType::kVarChar), "VARCHAR");
    EXPECT_EQ(ColumnTypeName(static_cast<ColumnType>(77)), "UNKNOWN(77)");
}

TEST(Connection, ReportsAnUnreachableServer) {
    ConnectParams params;
    params.server = "ol_nowhere";
    params.hostname = "127.0.0.1";
    params.service = "1";  // nothing listens on port 1
    params.database = "sysmaster";
    params.username = "nobody";
    params.password = "nothing";
    try {
        Connection::Open(params);
        FAIL() << "expected an error";
    } catch (const Error& error) {
        EXPECT_NE(error.status(), Status::kOk);
        EXPECT_NE(std::string(error.what()).find("connect"), std::string::npos);
    }
}

TEST(Connection, RejectsUseBeforeConnecting) {
    Connection connection;
    EXPECT_THROW(connection.Query("SELECT 1 FROM systables"), Error);
}

TEST(Connection, RejectsSqlWithNulCharacters) {
    Connection connection;
    try {
        connection.Query(std::string_view("SELECT\0 1", 9));
        FAIL() << "expected an error";
    } catch (const Error& error) {
        EXPECT_EQ(error.status(), Status::kInvalidArgument);
    }
}

TEST(Connection, MovedFromHandleThrows) {
    Connection a;
    Connection b = std::move(a);
    EXPECT_THROW(a.Query("SELECT 1 FROM systables"), Error);  // NOLINT(bugprone-use-after-move)
}

TEST(Sqlhosts, ParsesAFile) {
    const auto path = std::filesystem::temp_directory_path() / "sqlixx_test_sqlhosts";
    {
        std::ofstream file(path);
        file << "# comment\n"
             << "ol_one  onsoctcp  db1.example  9088\n"
             << "ol_two  onsocssl  db2.example  9089  k=1\n";
    }
    const auto entries = ParseSqlhosts(path);
    std::filesystem::remove(path);
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].server_name, "ol_one");
    EXPECT_EQ(entries[0].protocol, "onsoctcp");
    EXPECT_EQ(entries[0].hostname, "db1.example");
    EXPECT_EQ(entries[0].service, "9088");
    EXPECT_EQ(entries[1].options, "k=1");
}

TEST(Error, CarriesStatusAndInfo) {
    ErrorInfo info;
    info.sqlcode = -206;
    Error error(Status::kError, "query: table not found", info);
    EXPECT_EQ(error.status(), Status::kError);
    EXPECT_EQ(error.sqlcode(), -206);
    EXPECT_EQ(error.info().status, Status::kError);
}

}  // namespace
}  // namespace sqlixx
