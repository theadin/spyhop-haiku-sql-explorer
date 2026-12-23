// Ported from QueryRunProgressTests.cs in the C# app. New here: the result set, which stores the server's own text.
#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/db/ExpectedRows.h"
#include "core/db/QueryProgressText.h"
#include "core/db/QueryRunMonitor.h"
#include "core/model/ResultSet.h"

using namespace spyhop;
using Kind = RowExpectation::Kind;
using Phase = QueryRunSnapshot::Phase;

namespace {

std::shared_ptr<ResultSet>
NewSet(int columnCount = 1)
{
	return std::make_shared<ResultSet>(std::vector<ResultColumn>(columnCount, { "id", "INT", ValueKind::Number }));
}


bool
Contains(const std::string& text, const std::string& wanted)
{
	return text.find(wanted) != std::string::npos;
}


// Ten seconds of receiving rows
QueryRunSnapshot
Receiving(int64_t rows, RowExpectation expectation)
{
	return { Phase::ReceivingRows, Seconds(10), Seconds(0), rows, 1000, rows, expectation };
}

} // namespace


// ---- The result set ----

TEST_CASE("Result set: values come back exactly")
{
	ResultSet set({ { "a", "TEXT" }, { "b", "BLOB", ValueKind::Binary }, { "c", "TEXT" } });
	const std::string binary("\0\x01\0", 3);
	set.AddRow({ "text", binary, std::nullopt });
	set.AddRow({ std::nullopt, "", "größe" });
	set.AddRow({ "", std::nullopt, "" });

	REQUIRE(set.RowCount() == 3);
	CHECK(set.Cell(0, 0) == CellValue("text"));
	CHECK(set.Cell(0, 1) == CellValue(binary));
	CHECK(set.Cell(0, 2) == std::nullopt);
	CHECK(set.Cell(1, 0) == std::nullopt);
	CHECK(set.Cell(1, 1) == CellValue(""));
	CHECK(set.Cell(1, 2) == CellValue("größe"));
	CHECK(set.Cell(2, 0) == CellValue(""));
	CHECK(set.Cell(2, 2) == CellValue(""));
	CHECK(set.ByteCount() == 4 + 3 + 7);

	CHECK_THROWS(set.AddRow({ "too few" }));
	CHECK_THROWS(set.Cell(3, 0));
	CHECK(set.RowCount() == 3);
}

TEST_CASE("Result set: large values, and values that were read stay valid")
{
	ResultSet set({ { "a", "LONGTEXT" } });
	set.AddRow({ "first" });
	const CellValue first = set.Cell(0, 0);
	const std::string large(3 * 1024 * 1024, 'x');
	set.AddRow({ large });
	for (int i = 0; i < 100000; i++)
		set.AddRow({ std::to_string(i) });

	CHECK(first == CellValue("first"));
	CHECK(set.Cell(1, 0) == CellValue(large));
	CHECK(set.Cell(2, 0) == CellValue("0"));
	CHECK(set.Cell(100001, 0) == CellValue("99999"));
}

TEST_CASE("Result set: rows can be read while others arrive")
{
	ResultSet set({ { "a", "INT", ValueKind::Number } });
	std::thread writer([&] {
		for (int i = 0; i < 50000; i++)
			set.AddRow({ std::to_string(i) });
	});

	// The newest row is always complete
	bool isRight = true;
	for (int count = 0; count < 50000;) {
		count = set.RowCount();
		if (count > 0)
			isRight = isRight && set.Cell(count - 1, 0) == CellValue(std::to_string(count - 1));
	}
	writer.join();
	CHECK(isRight);
}

// ---- The monitor ----

TEST_CASE("Query monitor: from waiting to receiving to finished")
{
	Seconds elapsed{ 0 };
	QueryRunMonitor monitor([&] { return elapsed; });
	CHECK(monitor.Snapshot().phase == Phase::WaitingForServer);
	CHECK_FALSE(monitor.Snapshot().executeTime.has_value());

	// The server answers after 2 seconds
	elapsed = Seconds(2);
	monitor.MarkServerAnswered();
	const auto set = NewSet();
	monitor.BeginResultSet(set);
	set->AddRow({ "1" });
	set->AddRow({ "22" });
	elapsed = Seconds(5);

	const QueryRunSnapshot receiving = monitor.Snapshot();
	CHECK(receiving.phase == Phase::ReceivingRows);
	CHECK(receiving.executeTime == Seconds(2));
	CHECK(receiving.elapsed == Seconds(5));
	CHECK(receiving.rowsReceived == 2);
	CHECK(receiving.bytesReceived == 3);

	monitor.MarkFinished();
	CHECK(monitor.Snapshot().phase == Phase::Finished);
}

TEST_CASE("Query monitor: a second result set counts its own rows")
{
	QueryRunMonitor monitor;
	const auto first = NewSet();
	monitor.BeginResultSet(first);
	first->AddRow({ "1" });
	first->AddRow({ "2" });
	const auto second = NewSet();
	monitor.BeginResultSet(second);
	second->AddRow({ "3" });

	CHECK(monitor.Snapshot().rowsReceived == 3);
	CHECK(monitor.Snapshot().currentSetRows == 1);
	REQUIRE(monitor.StartedResultSets().size() == 2);
	CHECK(monitor.StartedResultSets()[0] == first);
}

// ---- The expected number of rows ----

TEST_CASE("Expected rows: a plain SELECT from one table reads the whole table")
{
	const auto qualified = ExpectedRows::FindWholeTable("SELECT * FROM `iotx`.`log_ai_api_calls` ORDER BY id desc;");
	REQUIRE(qualified.has_value());
	CHECK(qualified->schema == "iotx");
	CHECK(qualified->table == "log_ai_api_calls");

	for (const char* sql : { "SELECT * FROM orders", "select o.id, o.`name` from orders AS o limit 10" }) {
		CAPTURE(sql);
		const auto plain = ExpectedRows::FindWholeTable(sql);
		REQUIRE(plain.has_value());
		CHECK_FALSE(plain->schema.has_value());
		CHECK(plain->table == "orders");
	}
}

TEST_CASE("Expected rows: other statements say nothing about a table")
{
	const char* const statements[] = {
		"SELECT * FROM orders WHERE status = 'open'",
		"SELECT * FROM orders o JOIN customers c ON c.id = o.customer_id",
		"SELECT status, COUNT(*) FROM orders GROUP BY status",
		"SELECT DISTINCT status FROM orders",
		"UPDATE orders SET status = 'x'",
		"SHOW TABLES",
		"SELECT COUNT(*) FROM orders",
		"SELECT * FROM orders, customers",
		"SELECT * FROM (SELECT 1) AS x",
		"SELECT id FROM orders UNION SELECT id FROM customers",
		"SELECT id FROM orders ORDER BY id UNION SELECT id FROM customers",
		"SELECT * INTO @a FROM orders",
		"SELECT 1",
		"SELECT",
		"",
	};
	for (const char* sql : statements) {
		CAPTURE(sql);
		CHECK_FALSE(ExpectedRows::FindWholeTable(sql).has_value());
	}
}

TEST_CASE("Expected rows: the row limit, a LIMIT and the table's row count together")
{
	using ExpectedRows::Calculate;
	const char* const all = "SELECT * FROM t";
	const char* const some = "SELECT * FROM t WHERE x = 1";

	// A row limit far below the table's size will be reached
	CHECK(Calculate(all, 1000, 500000) == RowExpectation{ 1000, Kind::Expected });

	// No limit: the table's estimated size
	CHECK(Calculate(all, 0, 48000) == RowExpectation{ 48000, Kind::About });

	// A limit close to or above the table's size: still an estimate, the smaller of the two
	CHECK(Calculate(all, 1000, 1200) == RowExpectation{ 1000, Kind::About });
	CHECK(Calculate(all, 1000, 300) == RowExpectation{ 300, Kind::About });

	// No table size: only a ceiling
	CHECK(Calculate(some, 1000, std::nullopt) == RowExpectation{ 1000, Kind::UpTo });

	// The statement's own LIMIT wins, and its offset is taken off the table's size
	CHECK(Calculate("SELECT * FROM t WHERE x = 1 LIMIT 50", 1000, std::nullopt) == RowExpectation{ 50, Kind::UpTo });
	CHECK(Calculate("SELECT * FROM t LIMIT 100, 50", 0, 120) == RowExpectation{ 20, Kind::About });

	// Nothing known
	CHECK_FALSE(Calculate(some, 0, std::nullopt).has_value());
	CHECK_FALSE(Calculate("SELECT * FROM t LIMIT @n", 1000, std::nullopt).has_value());
}

// ---- The status line ----

TEST_CASE("Progress line: while the server works")
{
	const QueryRunSnapshot snapshot{ Phase::WaitingForServer, Seconds(3), std::nullopt, 0, 0, 0, std::nullopt };
	const QueryProgress progress = QueryProgressText::Format(snapshot);
	CHECK(progress.text == "Waiting for the server…  •  00:03 elapsed");
	CHECK_FALSE(progress.percent.has_value());
	CHECK(QueryProgressText::Format(snapshot, 2, 5).text.starts_with("Statement 2 of 5  •  Waiting for the server…"));
}

TEST_CASE("Progress line: count, size, speed, time and time left while rows arrive")
{
	// 250 of 1,000 rows and 5 MB in the 10 seconds since the server answered
	QueryRunSnapshot snapshot{ Phase::ReceivingRows, Seconds(11), Seconds(1), 250, 5 * 1024 * 1024, 250,
		RowExpectation{ 1000, Kind::Expected } };
	const QueryProgress progress = QueryProgressText::Format(snapshot);
	CHECK(progress.text
		== "Receiving rows…  250 of 1,000  •  5.0 MB  •  25 rows/s, 512 KB/s  •  00:11 elapsed  •  about 00:30 left");
	CHECK(progress.percent == 25);

	snapshot.phase = Phase::Finished;
	snapshot.expectation.reset();
	CHECK(QueryProgressText::Format(snapshot).text
		== "Received 250 row(s)  •  5.0 MB  •  25 rows/s, 512 KB/s  •  00:11 elapsed");
}

TEST_CASE("Progress line: how sure the total is shows in the words")
{
	// An estimate never shows the bar as full
	const QueryProgress about = QueryProgressText::Format(Receiving(1000, { 1000, Kind::About }));
	CHECK(Contains(about.text, "of about 1,000"));
	CHECK(about.percent == 99);

	// A ceiling gives a bar but no time left
	const QueryProgress upTo = QueryProgressText::Format(Receiving(100, { 1000, Kind::UpTo }));
	CHECK(Contains(upTo.text, "of up to 1,000"));
	CHECK_FALSE(Contains(upTo.text, "left"));
	CHECK(upTo.percent == 10);

	// An estimate that was passed is dropped
	const QueryProgress passed = QueryProgressText::Format(Receiving(1200, { 1000, Kind::About }));
	CHECK_FALSE(Contains(passed.text, " of "));
	CHECK_FALSE(Contains(passed.text, "left"));
	CHECK_FALSE(passed.percent.has_value());
}

TEST_CASE("Progress line: durations and sizes are written compactly")
{
	CHECK(QueryProgressText::FormatDuration(Seconds(7)) == "00:07");
	CHECK(QueryProgressText::FormatDuration(Seconds(725)) == "12:05");
	CHECK(QueryProgressText::FormatDuration(Seconds(3725)) == "1:02:05");
	CHECK(QueryProgressText::FormatDuration(Seconds(-1)) == "00:00");

	CHECK(QueryProgressText::FormatSize(512) == "512 B");
	CHECK(QueryProgressText::FormatSize(640 * 1024) == "640 KB");
	CHECK(QueryProgressText::FormatSize(40055603) == "38.2 MB");
	CHECK(QueryProgressText::FormatSize(1342177280) == "1.25 GB");
}
