// Tests against a live Informix server. Skipped unless SQLIXX_TEST_HOST is set:
//
//   SQLIXX_TEST_HOST, SQLIXX_TEST_PORT, SQLIXX_TEST_SERVER, SQLIXX_TEST_DB,
//   SQLIXX_TEST_USER, SQLIXX_TEST_PASSWORD, SQLIXX_TEST_CLIENT_LOCALE, SQLIXX_TEST_DB_LOCALE
//
// The tests use TEMP tables. Only the transaction test needs a logged database and a real
// table (temp tables are not logged with TEMPTAB_NOLOG); it creates a uniquely named one and
// drops it again.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "sqlixx/sqlixx.h"

namespace sqlixx {
namespace {

std::string Env(const char* name, const char* fallback = "") {
#if defined(_MSC_VER)
    char* value = nullptr;
    size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) return fallback;
    std::string result(value);
    free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? value : fallback;
#endif
}

std::optional<ConnectParams> TestParams() {
    ConnectParams params;
    params.hostname = Env("SQLIXX_TEST_HOST");
    if (params.hostname.empty()) return std::nullopt;
    params.service = Env("SQLIXX_TEST_PORT", "9088");
    params.server = Env("SQLIXX_TEST_SERVER");
    params.database = Env("SQLIXX_TEST_DB", "sysmaster");
    params.username = Env("SQLIXX_TEST_USER");
    params.password = Env("SQLIXX_TEST_PASSWORD");
    params.client_locale = Env("SQLIXX_TEST_CLIENT_LOCALE", "en_US.utf8");
    params.db_locale = Env("SQLIXX_TEST_DB_LOCALE");
    return params;
}

// First column of the first row.
template <ColumnValue T>
T Scalar(Session& db, const std::string& sql) {
    Result result = db.Query(sql);
    if (!result.Next()) throw std::runtime_error("no row: " + std::string(sql));
    return result.Value<T>(0);
}

class Live : public ::testing::Test {
 protected:
    void SetUp() override {
        params_ = TestParams();
        if (!params_) GTEST_SKIP() << "SQLIXX_TEST_HOST not set";
        db_.emplace(Connection::Open(*params_));
    }

    // True when the database has transaction logging.
    bool Logged() {
        auto result = db_->Query("SELECT is_logging FROM sysmaster:sysdatabases WHERE name = '" +
                                 params_->database + "'");
        return result.Next() && result.Value<std::int32_t>(0) != 0;
    }

    std::optional<ConnectParams> params_;
    std::optional<Connection> db_;
};

TEST_F(Live, QueriesTheCatalog) {
    Result result = db_->Query("SELECT FIRST 3 tabid, tabname FROM systables ORDER BY tabid");
    ASSERT_EQ(result.column_count(), 2u);
    EXPECT_EQ(result.column_name(1), "tabname");
    EXPECT_EQ(result.column_type(0), ColumnType::kSerial);
    std::vector<std::string> names;
    for (const ResultRef& row : result) {
        EXPECT_GT(row.Value<std::int32_t>("tabid"), 0);
        names.push_back(row.Value<std::string>(1));
    }
    ASSERT_EQ(names.size(), 3u);
    EXPECT_EQ(names[0], "systables");
}

TEST_F(Live, ReportsServerErrorsWithSqlcode) {
    try {
        db_->Query("SELECT * FROM sqlixx_no_such_table");
        FAIL() << "expected an error";
    } catch (const Error& error) {
        EXPECT_EQ(error.sqlcode(), -206);
        EXPECT_NE(std::string(error.what()).find("-206"), std::string::npos);
    }
    // The connection stays usable.
    EXPECT_EQ(Scalar<std::int64_t>(*db_, "SELECT COUNT(*) FROM systables WHERE tabid = 1"), 1);
}

TEST_F(Live, RoundTripsAllScalarTypes) {
    db_->Execute(
        "CREATE TEMP TABLE sqlixx_types (id SERIAL, i INT, s SMALLINT, b BIGINT, f FLOAT,"
        " d DECIMAL(16,4), m MONEY(12,2), c CHAR(10), v VARCHAR(40), lv LVARCHAR(200),"
        " dt DATE, ts DATETIME YEAR TO FRACTION(3), iv INTERVAL DAY(5) TO SECOND, bo BOOLEAN)"
        " WITH NO LOG");
    Statement insert = db_->Prepare(
        "INSERT INTO sqlixx_types (i, s, b, f, d, m, c, v, lv, dt, ts, iv, bo)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    EXPECT_EQ(insert.param_count(), 13);
    const DateTime ts = DateTime::ParseIso("2026-12-25T10:30:15.250");
    const Interval iv = Interval::Parse(TemporalRange::DayToSecond(), "3 04:05:06");
    EXPECT_EQ(insert.Update(-42,
                            std::int16_t{7},
                            std::int64_t{9000000000},
                            2.5,
                            Decimal::Parse("1234.5678"),
                            Decimal::Parse("99.95"),
                            "abc",
                            std::string("Grüße"),
                            std::string(150, 'x'),
                            Date(2026, 12, 25),
                            ts,
                            iv,
                            true),
              1);
    EXPECT_TRUE(insert.result().generated_serial().has_value());
    insert.BindAll(nullptr,
                   std::optional<std::int16_t>{},
                   std::optional<std::int64_t>{},
                   std::optional<double>{},
                   Decimal::Null(),
                   Decimal::Null(),
                   nullptr,
                   nullptr,
                   nullptr,
                   std::optional<Date>{});
    insert.Bind(12, std::optional<bool>{});
    // NULL DATETIME / INTERVAL values carry no qualifier; bind them with the column's.
    insert.Bind(10, DateTime(), TemporalRange::YearToFraction(3));
    insert.Bind(11, Interval(), TemporalRange::DayToSecond(), std::uint8_t{5});
    EXPECT_EQ(insert.Update(), 1);

    Result result = db_->Query(
        "SELECT i, s, b, f, d, m, c, v, lv, dt, ts, iv, bo FROM sqlixx_types ORDER BY id");
    ASSERT_TRUE(result.Next());
    EXPECT_EQ(result.Value<std::int32_t>(0), -42);
    EXPECT_EQ(result.Value<std::int16_t>(1), 7);
    EXPECT_EQ(result.Value<std::int64_t>(2), 9000000000);
    EXPECT_DOUBLE_EQ(result.Value<double>(3), 2.5);
    EXPECT_EQ(result.Value<Decimal>(4).ToString(), "1234.5678");
    EXPECT_EQ(result.Value<Decimal>(5), Decimal::Parse("99.95"));
    EXPECT_EQ(result.Value<std::string>(6), "abc");  // trailing CHAR padding trimmed by default
    EXPECT_EQ(result.Value<std::string>(7), "Grüße");
    EXPECT_EQ(result.Value<std::string>(8), std::string(150, 'x'));
    EXPECT_EQ(result.Value<Date>(9), Date(2026, 12, 25));
    EXPECT_EQ(result.Value<DateTime>(10).ToIsoString(), ts.ToIsoString());
    EXPECT_EQ(result.Value<Timestamp>(10), (Timestamp{2026, 12, 25, 10, 30, 15, 250000}));
    EXPECT_EQ(result.Value<Interval>(11).Parts().days, 3u);
    EXPECT_EQ(result.Value<bool>(12), true);

    ASSERT_TRUE(result.Next());
    for (std::size_t column = 0; column < result.column_count(); ++column) {
        EXPECT_TRUE(result.IsNull(column)) << "column " << column;
    }
    EXPECT_FALSE(result.Get<std::int32_t>(0).has_value());
    EXPECT_FALSE(result.Get<std::string>(7).has_value());
    EXPECT_FALSE(result.Get<Decimal>(4).has_value());
    EXPECT_FALSE(result.Get<Date>(9).has_value());
    EXPECT_THROW(result.Value<std::int32_t>(0), Error);
    EXPECT_FALSE(result.Next());
}

TEST_F(Live, RejectsLossyConversions) {
    Result result = db_->Query("SELECT 2.5::DECIMAL(5,1), 'text' FROM systables WHERE tabid = 1");
    ASSERT_TRUE(result.Next());
    try {
        (void)result.Get<std::int32_t>(0);
        FAIL() << "expected an error";
    } catch (const Error& error) {
        EXPECT_EQ(error.status(), Status::kInexact);
    }
    EXPECT_THROW((void)result.Get<std::int32_t>(1), Error);
    EXPECT_DOUBLE_EQ(result.Value<double>(0), 2.5);
}

TEST_F(Live, BindsBinaryData) {
    db_->Execute("CREATE TEMP TABLE sqlixx_bytes (id INT, data BYTE) WITH NO LOG");
    const Bytes payload = {0x00, 0x01, 0xfe, 0xff, 0x00};
    db_->Prepare("INSERT INTO sqlixx_bytes VALUES (?, ?)").Execute(1, payload);
    Result result = db_->Query("SELECT data FROM sqlixx_bytes");
    ASSERT_TRUE(result.Next());
    EXPECT_EQ(result.Value<Bytes>(0), payload);
}

TEST_F(Live, ReusesPreparedStatements) {
    db_->Execute("CREATE TEMP TABLE sqlixx_reuse (id INT, name VARCHAR(20)) WITH NO LOG");
    Statement insert = db_->Prepare("INSERT INTO sqlixx_reuse VALUES (?, ?)");
    for (int i = 0; i < 5; ++i) insert.Execute(i, "row " + std::to_string(i));

    Statement select = db_->Prepare("SELECT name FROM sqlixx_reuse WHERE id >= ? ORDER BY id");
    select.Execute(3);
    std::vector<std::string> names;
    while (select.Next()) names.push_back(select.result().Value<std::string>(0));
    EXPECT_EQ(names, (std::vector<std::string>{"row 3", "row 4"}));

    select.Execute(4);
    names.clear();
    for (const ResultRef& row : select.result()) names.push_back(row.Value<std::string>(0));
    EXPECT_EQ(names, (std::vector<std::string>{"row 4"}));

    EXPECT_EQ(db_->Execute("DELETE FROM sqlixx_reuse WHERE id < 2"), 2);
}

TEST_F(Live, ExecutesStatementBatches) {
    db_->Execute("CREATE TEMP TABLE sqlixx_batch (id INT PRIMARY KEY) WITH NO LOG");
    Statement insert = db_->Prepare("INSERT INTO sqlixx_batch VALUES (?)");
    for (int id : {1, 2, 3}) {
        insert.Bind(0, id);
        insert.AddBatch();
    }
    EXPECT_EQ(insert.batch_size(), 3u);
    BatchResult batch = insert.ExecuteBatch();
    EXPECT_EQ(batch.size(), 3u);
    EXPECT_EQ(batch.success_count(), 3u);
    EXPECT_EQ(Scalar<std::int64_t>(*db_, "SELECT COUNT(*) FROM sqlixx_batch"), 3);

    BatchResult sql = db_->ExecuteBatch({"INSERT INTO sqlixx_batch VALUES (10)",
                                         "INSERT INTO sqlixx_batch VALUES (10)",
                                         "INSERT INTO sqlixx_batch VALUES (11)"});
    ASSERT_EQ(sql.size(), 3u);
    EXPECT_EQ(sql.item(0).status, Status::kOk);
    EXPECT_NE(sql.item(1).status, Status::kOk);
    EXPECT_LT(sql.item(1).sqlcode, 0);
}

TEST_F(Live, StreamsRowsAndStopsEarly) {
    int seen = 0;
    const std::int64_t rows =
        db_->QueryStream("SELECT tabid FROM systables ORDER BY tabid", [&](const ResultRef& row) {
            EXPECT_EQ(row.Value<std::int32_t>(0), ++seen);
            return seen < 3;
        });
    EXPECT_EQ(seen, 3);
    EXPECT_EQ(rows, 2);  // the third row stopped the stream before it was counted

    EXPECT_THROW(db_->QueryStream("SELECT tabid FROM systables",
                                  [](const ResultRef&) -> bool {
                                      throw std::runtime_error("from the callback");
                                  }),
                 std::runtime_error);
    // The connection survives an aborted stream.
    EXPECT_EQ(Scalar<std::int64_t>(*db_, "SELECT COUNT(*) FROM systables WHERE tabid = 1"), 1);
}

TEST_F(Live, DescribesColumnsAndParameters) {
    Statement stmt =
        db_->Prepare("SELECT tabname, created FROM systables WHERE tabid = ? AND tabname = ?");
    Descriptor columns = stmt.descriptor();
    ASSERT_EQ(columns.size(), 2u);
    EXPECT_EQ(columns.field(0).name, "tabname");
    EXPECT_EQ(columns.field(1).type, ColumnType::kDate);
    Descriptor copy = columns;  // shares the snapshot
    EXPECT_EQ(copy.size(), 2u);

    Descriptor params = stmt.DescribeParameters();
    ASSERT_EQ(params.size(), 2u);
    EXPECT_EQ(params.field(0).type, ColumnType::kSerial);
}

TEST_F(Live, ScrollsWithAScrollCursor) {
    Result result = db_->Query("SELECT tabid FROM systables WHERE tabid <= 5 ORDER BY tabid",
                               {CursorType::kScrollInsensitive, Holdability::kCloseAtCommit});
    ASSERT_TRUE(result.Last());
    EXPECT_EQ(result.Value<std::int32_t>(0), 5);
    ASSERT_TRUE(result.Absolute(2));
    EXPECT_EQ(result.Value<std::int32_t>(0), 2);
    ASSERT_TRUE(result.Previous());
    EXPECT_EQ(result.Value<std::int32_t>(0), 1);
}

TEST_F(Live, RollsBackUnlessCommitted) {
    if (!Logged()) GTEST_SKIP() << "database without transaction logging";
    // Temp tables are not logged on servers with TEMPTAB_NOLOG, so this test needs a real
    // table. It gets a unique name and is dropped again even if the test fails.
    const std::string table =
        "sqlixx_tx_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count() % 1000000000);
    db_->Execute("CREATE TABLE " + table + " (id INT)");
    struct Drop {
        Session& db;
        std::string table;
        ~Drop() {
            try {
                db.Execute("DROP TABLE " + table);
            } catch (const Error&) {
            }
        }
    } drop{*db_, table};

    {
        Transaction tx(*db_);
        db_->Execute("INSERT INTO " + table + " VALUES (1)");
        EXPECT_TRUE(db_->in_transaction());
    }  // rolled back
    EXPECT_FALSE(db_->in_transaction());
    EXPECT_EQ(Scalar<std::int64_t>(*db_, "SELECT COUNT(*) FROM " + table), 0);

    {
        Transaction tx(*db_);
        db_->Execute("INSERT INTO " + table + " VALUES (2)");
        {
            Savepoint sp(*db_, "sqlixx_sp");
            db_->Execute("INSERT INTO " + table + " VALUES (3)");
        }  // rolled back to the savepoint
        tx.Commit();
    }
    Result rows = db_->Query("SELECT id FROM " + table);
    ASSERT_TRUE(rows.Next());
    EXPECT_EQ(rows.Value<std::int32_t>(0), 2);
    EXPECT_FALSE(rows.Next());
}

TEST_F(Live, TrimsCharPaddingOnRequest) {
    db_->SetTrimTrailingSpaces(false);
    EXPECT_EQ(Scalar<std::string>(*db_, "SELECT 'ab'::CHAR(4) FROM systables WHERE tabid = 1"),
              "ab  ");
    db_->SetTrimTrailingSpaces(true);
    EXPECT_EQ(Scalar<std::string>(*db_, "SELECT 'ab'::CHAR(4) FROM systables WHERE tabid = 1"),
              "ab");
}

TEST_F(Live, PoolsConnections) {
    Pool pool(*params_, 2);
    {
        PooledConnection a = pool.Acquire();
        auto b = pool.TryAcquire();
        ASSERT_TRUE(b.has_value());
        EXPECT_FALSE(pool.TryAcquire().has_value());
        EXPECT_FALSE(pool.Acquire(std::chrono::milliseconds(50)).has_value());
        EXPECT_EQ(Scalar<std::int64_t>(a, "SELECT COUNT(*) FROM systables WHERE tabid = 1"), 1);
    }  // both returned
    PooledConnection again = pool.Acquire();
    EXPECT_EQ(Scalar<std::int32_t>(again, "SELECT tabid FROM systables WHERE tabid = 1"), 1);
}

TEST_F(Live, BuffersInsertsWithACursor) {
    if (!Logged()) GTEST_SKIP() << "insert cursors need a transaction";
    db_->Execute("CREATE TEMP TABLE sqlixx_put (id INT, code CHAR(4))");
    Transaction tx(*db_);
    {
        InsertCursor cursor = db_->OpenInsertCursor("INSERT INTO sqlixx_put VALUES (?, ?)", 256);
        int flushed = 0;
        for (int i = 0; i < 50; ++i) {
            cursor.BindAll(i, "c" + std::to_string(i % 10));
            if (!cursor.Put()) {
                flushed += static_cast<int>(cursor.Flush().submitted);
                ASSERT_TRUE(cursor.Put());
            }
        }
        flushed += static_cast<int>(cursor.Flush().submitted);
        EXPECT_EQ(flushed, 50);
    }
    tx.Commit();
    EXPECT_EQ(Scalar<std::int64_t>(*db_, "SELECT COUNT(*) FROM sqlixx_put"), 50);
}

TEST_F(Live, UploadsAndReadsSmartLobs) {
    std::optional<Sblob> lob;
    try {
        lob.emplace(Sblob::Create(*db_, SblobType::kBlob));
    } catch (const Error& error) {
        GTEST_SKIP() << "no sbspace for smart LOBs: " << error.what();
    }
    Bytes payload(50000);
    for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<std::uint8_t>(i * 7);
    lob->Write(std::span<const std::uint8_t>(payload).first(20000));
    std::size_t offset = 20000;
    const std::uint64_t streamed = lob->WriteStream([&](std::span<std::uint8_t> buffer) {
        const std::size_t n = std::min(buffer.size(), payload.size() - offset);
        std::copy_n(payload.begin() + static_cast<std::ptrdiff_t>(offset), n, buffer.begin());
        offset += n;
        return n;
    });
    EXPECT_EQ(streamed, 30000u);
    lob->Close();
    EXPECT_FALSE(lob->is_open());

    SblobReader reader(*db_, *lob);
    EXPECT_EQ(reader.ReadAll(), payload);  // one read: the buffer exceeds the LOB
    reader.Close();
    lob->Release();
}

// libsqli 20a9b27 stalls when a read leaves data behind: the server's SQ_LODATA header
// carries the remaining LOB size, not the size of the transfer, and sqli_receive_lob_read
// waits for the difference. Enable once libsqli limits the transfer to the requested length.
TEST_F(Live, DISABLED_ReadsSmartLobsInChunks) {
    Sblob lob = Sblob::Create(*db_, SblobType::kBlob);
    const Bytes payload(8192, 0x5a);
    lob.Write(payload);
    lob.Close();
    SblobReader reader(*db_, lob);
    Bytes chunk(4096);
    EXPECT_EQ(reader.Read(chunk), 4096u);
    EXPECT_EQ(reader.Read(chunk), 4096u);
    EXPECT_EQ(reader.Read(chunk), 0u);
    reader.Close();
    lob.Release();
}

TEST_F(Live, ReportsRetryAdvice) {
    EXPECT_THROW(db_->Query("SELECT * FROM sqlixx_no_such_table"), Error);
    EXPECT_EQ(db_->last_error().sqlcode, -206);
    EXPECT_FALSE(db_->last_error_retryable());
    EXPECT_FALSE(db_->RecommendRetry(1).should_retry);
}

}  // namespace
}  // namespace sqlixx
