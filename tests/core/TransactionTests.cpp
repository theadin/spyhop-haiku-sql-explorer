#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/edit/TransactionState.h"
#include "core/sql/TransactionStatement.h"

using namespace spyhop;
using Note = TransactionState::Note;
using TransactionStatement::Effect;

namespace {

void
CheckEffect(Effect expected, const std::vector<std::string>& statements)
{
	for (const std::string& sql : statements) {
		CAPTURE(sql);
		CHECK((TransactionStatement::Classify(sql) == expected));
	}
}


TransactionState
ManualWithOneInsert()
{
	TransactionState state(false);
	state.StatementSucceeded("INSERT INTO t VALUES (1)");
	return state;
}

} // namespace


TEST_CASE("Transaction statements: what they do")
{
	CheckEffect(Effect::Begin, { "START TRANSACTION", "start transaction read only", "BEGIN", "begin work",
		"-- open it\nBEGIN", "/* open it */ START TRANSACTION" });
	CheckEffect(Effect::Commit, { "COMMIT", "commit work", "COMMIT AND CHAIN", "COMMIT AND NO CHAIN NO RELEASE" });
	CheckEffect(Effect::Rollback, { "ROLLBACK", "rollback work", "ROLLBACK AND CHAIN" });
	CheckEffect(Effect::Savepoint, { "ROLLBACK TO SAVEPOINT s1", "ROLLBACK WORK TO s1", "SAVEPOINT s1",
		"RELEASE SAVEPOINT s1" });
	CheckEffect(Effect::ImplicitCommit, { "CREATE TABLE t (id INT)", "ALTER TABLE t ADD c INT", "DROP TABLE t",
		"RENAME TABLE a TO b", "TRUNCATE TABLE t", "create index ix on t (id)" });
	CheckEffect(Effect::SetsAutocommit, { "SET autocommit = 0", "SET AUTOCOMMIT=1", "SET @@session.autocommit = ON",
		"SET SESSION autocommit = OFF", "SET names utf8mb4, autocommit = 0" });
	CheckEffect(Effect::Other, { "BEGIN NOT ATOMIC SELECT 1; END", "CREATE TEMPORARY TABLE t (id INT)",
		"DROP TEMPORARY TABLE IF EXISTS t", "SELECT 1", "INSERT INTO t VALUES (1)", "SET @x = 1", "", "-- only a comment" });

	CHECK(TransactionStatement::ChainsNewTransaction("COMMIT AND CHAIN"));
	CHECK(TransactionStatement::ChainsNewTransaction("ROLLBACK WORK AND CHAIN RELEASE"));
	CHECK_FALSE(TransactionStatement::ChainsNewTransaction("COMMIT AND NO CHAIN"));
	CHECK_FALSE(TransactionStatement::ChainsNewTransaction("COMMIT"));

	for (const char* sql : { "SELECT * FROM t", "WITH x AS (SELECT 1) SELECT * FROM x", "SHOW TABLES", "EXPLAIN SELECT 1",
			"DESCRIBE t", "USE shop", "SET @x = 1", "" }) {
		CAPTURE(sql);
		CHECK_FALSE(TransactionStatement::MayChangeData(sql));
	}
	for (const char* sql : { "INSERT INTO t VALUES (1)", "UPDATE t SET a = 1", "DELETE FROM t", "CALL do_work()",
			"/*!40000 ALTER TABLE t DISABLE KEYS */" }) {
		CAPTURE(sql);
		CHECK(TransactionStatement::MayChangeData(sql));
	}
}


TEST_CASE("Transaction state: nothing waits in auto-commit mode, and everything in manual mode")
{
	TransactionState automatic;
	automatic.StatementSucceeded("INSERT INTO t VALUES (1)");
	CHECK_FALSE(automatic.IsActive());
	CHECK_FALSE(automatic.HasPending());

	TransactionState manual(false);
	manual.StatementSucceeded("  INSERT INTO t VALUES (1)  ", 1);
	manual.StatementSucceeded("SELECT * FROM t");
	manual.StatementSucceeded("UPDATE t SET a = 2", 5);
	CHECK(manual.PendingCount() == 2);
	CHECK(manual.Pending()[0].sql == "INSERT INTO t VALUES (1)");
	CHECK(manual.Pending()[1].rowsAffected == 5);
	manual.Ended();
	CHECK_FALSE(manual.HasPending());
	CHECK(manual.IsActive());
}


TEST_CASE("Transaction state: statements that begin and end a transaction")
{
	// By hand, in auto-commit mode
	TransactionState state;
	state.StatementSucceeded("START TRANSACTION");
	state.StatementSucceeded("INSERT INTO t VALUES (1)");
	CHECK(state.IsExplicit());
	CHECK(state.PendingCount() == 1);
	state.StatementSucceeded("COMMIT AND CHAIN");
	CHECK(state.IsExplicit());
	CHECK_FALSE(state.HasPending());
	state.StatementSucceeded("ROLLBACK");
	CHECK_FALSE(state.IsActive());

	// What commits by itself is reported, when something was waiting
	TransactionState manual = ManualWithOneInsert();
	CHECK((manual.StatementSucceeded("CREATE TEMPORARY TABLE tmp (id INT)") == Note::None));
	CHECK(manual.PendingCount() == 2);
	CHECK((manual.StatementSucceeded("CREATE TABLE u (id INT)") == Note::ImplicitlyCommitted));
	CHECK(manual.Pending().empty());
	CHECK((manual.StatementSucceeded("DROP TABLE u") == Note::None));
	manual = ManualWithOneInsert();
	CHECK((manual.StatementSucceeded("START TRANSACTION") == Note::ImplicitlyCommitted));
	manual = ManualWithOneInsert();
	CHECK((manual.StatementSucceeded("ROLLBACK") == Note::None));
	CHECK_FALSE(manual.HasPending());

	// So does turning auto-commit on
	manual = ManualWithOneInsert();
	manual.SetAutoCommit(true);
	CHECK_FALSE(manual.HasPending());
	CHECK_FALSE(manual.IsActive());
}


TEST_CASE("Transaction state: deadlocks, other errors and lost sessions")
{
	TransactionState state = ManualWithOneInsert();
	CHECK((state.StatementFailed(1205) == Note::None));
	CHECK((state.StatementFailed(1062) == Note::None));
	CHECK(state.HasPending());
	CHECK((state.StatementFailed(1213) == Note::RolledBackByDeadlock));
	CHECK_FALSE(state.HasPending());

	state = ManualWithOneInsert();
	CHECK(state.SessionLost());
	CHECK_FALSE(state.HasPending());
	CHECK_FALSE(state.IsAutoCommit());
	CHECK_FALSE(state.SessionLost());

	TransactionState byHand;
	byHand.StatementSucceeded("START TRANSACTION");
	CHECK(byHand.SessionLost());
	CHECK_FALSE(byHand.IsExplicit());
}


TEST_CASE("Transaction state: what is kept of many and long statements, and how it is shown")
{
	TransactionState state(false);
	for (size_t i = 0; i < TransactionState::kMaxKeptStatements + 5; i++)
		state.StatementSucceeded("INSERT INTO t VALUES (" + std::to_string(i) + ")");
	CHECK(state.PendingCount() == TransactionState::kMaxKeptStatements + 5);
	CHECK(state.Pending().size() == TransactionState::kMaxKeptStatements);

	const auto noon = [](std::chrono::system_clock::time_point) { return std::string("12:00:00"); };
	CHECK(FormatPending(state, noon).ends_with("\n-- … and 5 more statement(s) (not shown)\n"));

	TransactionState edited(false);
	edited.StatementSucceeded("DELETE FROM t;", 1200);
	StatementResult grid;
	grid.sql = "UPDATE t SET a = 1 WHERE id = 1";
	grid.rowsAffected = 1;
	edited.EditsApplied({ grid });
	CHECK(FormatPending(edited, noon) == "-- 1.  12:00:00  (1,200 rows affected)\nDELETE FROM t;\n\n"
		"-- 2.  12:00:00  grid edit  (1 row affected)\nUPDATE t SET a = 1 WHERE id = 1;\n");

	edited.StatementSucceeded("INSERT INTO t VALUES ('" + std::string(TransactionState::kMaxKeptLength, 'x') + "')");
	CHECK(edited.Pending().back().sql.size() == TransactionState::kMaxKeptLength + std::string("…").size());

	// In auto-commit mode edits are committed at once
	TransactionState automatic;
	automatic.EditsApplied({ grid });
	CHECK_FALSE(automatic.HasPending());
}
