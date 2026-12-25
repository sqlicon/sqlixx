// Error reporting, Result semantics and parameter validation: no server required.
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "sqlixx/sqlixx.h"
#include "test_util.h"

namespace sqlixx {
namespace {

ConnectParams ValidParams() {
    ConnectParams params;
    params.server = "ol_nowhere";
    params.hostname = "127.0.0.1";
    params.service = "1";  // nothing listens on port 1
    params.database = "sysmaster";
    params.username = "nobody";
    params.password = "nothing";
    return params;
}

TEST(Result, HoldsAValueOrAnError) {
    const Result<int> value = 7;
    ASSERT_TRUE(value.ok());
    EXPECT_EQ(*value, 7);

    const Result<int> failure = Error(StatusCode::kTimeout, "wait: timed out");
    ASSERT_FALSE(failure.ok());
    EXPECT_EQ(failure.error().code(), StatusCode::kTimeout);
    EXPECT_EQ(failure.error().message(), "wait: timed out");
}

TEST(Result, MovesMoveOnlyValues) {
    Result<std::unique_ptr<int>> owned = std::make_unique<int>(3);
    std::unique_ptr<int> taken = std::move(owned).value();
    EXPECT_EQ(*taken, 3);
}

TEST(Status, DefaultsToSuccess) {
    EXPECT_TRUE(OkStatus().ok());
    const Status failure = Error(StatusCode::kIoError, "read: broken pipe");
    EXPECT_FALSE(failure.ok());
    EXPECT_EQ(failure.error().code(), StatusCode::kIoError);
}

TEST(ResultDeathTest, AccessingTheWrongAlternativeTerminates) {
    const Result<int> failure = Error(StatusCode::kError, "failed");
    EXPECT_DEATH((void)failure.value(), "precondition violated");
    EXPECT_DEATH((void)OkStatus().error(), "precondition violated");
}

TEST(StatusCode, HasLibraryNames) {
    EXPECT_STREQ(StatusCodeName(StatusCode::kIoError), "SQLI_IO_ERROR");
    EXPECT_STRNE(StatusCodeDescription(StatusCode::kAuthFailed), "");
}

TEST(Error, LooksUpInformixMessages) {
    EXPECT_FALSE(LookupErrorMessage(-206).empty());
    EXPECT_TRUE(LookupErrorMessage(-999999).empty());
}

TEST(Error, CarriesDiagnostics) {
    Diagnostics diagnostics;
    diagnostics.sqlcode = -206;
    diagnostics.isamcode = -111;
    const Error error(StatusCode::kError, "query: table not found", diagnostics);
    EXPECT_EQ(error.code(), StatusCode::kError);
    EXPECT_EQ(error.sqlcode(), -206);
    EXPECT_EQ(error.isamcode(), -111);
}

TEST(ColumnType, HasNames) {
    EXPECT_EQ(ColumnTypeName(ColumnType::kVarChar), "VARCHAR");
    EXPECT_EQ(ColumnTypeName(static_cast<ColumnType>(77)), "UNKNOWN(77)");
}

TEST(Connection, ValidatesParametersBeforeConnecting) {
    ConnectParams params = ValidParams();
    params.hostname.clear();
    EXPECT_ERROR_CODE(Connection::Open(params), StatusCode::kInvalidArgument);

    params = ValidParams();
    params.service = "informix";  // service names are not resolved
    EXPECT_ERROR_CODE(Connection::Open(params), StatusCode::kInvalidArgument);

    params.service = "65536";
    EXPECT_ERROR_CODE(Connection::Open(params), StatusCode::kInvalidArgument);

    params = ValidParams();
    params.database.clear();
    EXPECT_ERROR_CODE(Connection::Open(params), StatusCode::kInvalidArgument);

    params = ValidParams();
    params.username.clear();
    EXPECT_ERROR_CODE(Connection::Open(params), StatusCode::kInvalidArgument);

    params = ValidParams();
    params.password = std::string("se\0cret", 7);
    EXPECT_ERROR_CODE(Connection::Open(params), StatusCode::kInvalidArgument);
}

TEST(Connection, ReportsAnUnreachableServer) {
    const Result<Connection> db = Connection::Open(ValidParams());
    ASSERT_FALSE(db.ok());
    EXPECT_NE(db.error().code(), StatusCode::kOk);
    EXPECT_NE(db.error().message().find("connect"), std::string::npos);
}

TEST(Connection, ErrorMessagesNeverContainThePassword) {
    ConnectParams params = ValidParams();
    params.password = "sqlixx-secret-marker";
    const Result<Connection> db = Connection::Open(params);
    ASSERT_FALSE(db.ok());
    EXPECT_EQ(db.error().message().find(params.password), std::string::npos);
}

TEST(Connection, RejectsUrisWithNulCharacters) {
    EXPECT_ERROR_CODE(Connection::OpenUri(std::string_view("informix\0x", 10), "u", "p"),
                      StatusCode::kInvalidArgument);
}

TEST(Pool, ValidatesItsSize) {
    EXPECT_ERROR_CODE(Pool::Create(ValidParams(), 0), StatusCode::kInvalidArgument);
    ConnectParams params = ValidParams();
    params.service.clear();
    EXPECT_ERROR_CODE(Pool::Create(params, 1), StatusCode::kInvalidArgument);
}

TEST(CancelOperation, IsCreatedOrUnsupported) {
    const Result<CancelOperation> operation = CancelOperation::Create();
    if (!operation.ok()) {
        EXPECT_EQ(operation.error().code(), StatusCode::kUnsupported);
        return;
    }
    // The snapshot describes a finished execution.
    EXPECT_ERROR_CODE(operation->Snapshot(), StatusCode::kInvalidState);
}

class Sqlhosts : public ::testing::Test {
 protected:
    void TearDown() override { std::filesystem::remove(path_); }

    const std::filesystem::path path_ =
        std::filesystem::temp_directory_path() / "sqlixx_test_sqlhosts";
};

TEST_F(Sqlhosts, ParsesAFile) {
    {
        std::ofstream file(path_);
        file << "# comment\n"
             << "ol_one  onsoctcp  db1.example  9088\n"
             << "ol_two  onsocssl  db2.example  9089  k=1\n";
    }
    ASSERT_OK_AND_ASSIGN(const std::vector<SqlhostsEntry> entries, ParseSqlhosts(path_));
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].server_name, "ol_one");
    EXPECT_EQ(entries[0].protocol, "onsoctcp");
    EXPECT_EQ(entries[0].hostname, "db1.example");
    EXPECT_EQ(entries[0].service, "9088");
    EXPECT_EQ(entries[1].options, "k=1");
}

TEST_F(Sqlhosts, ReportsAMissingFile) {
    EXPECT_ERROR_CODE(ParseSqlhosts(path_ / "missing"), StatusCode::kIoError);
}

}  // namespace
}  // namespace sqlixx
