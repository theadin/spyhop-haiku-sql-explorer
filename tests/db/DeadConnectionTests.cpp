// Connections that die without a sign, like behind a router that forgets them after a while. Nothing may wait forever.
#include <doctest/doctest.h>

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/db/DbError.h"
#include "core/db/DbSession.h"
#include "core/db/QueryExecutor.h"
#include "tests/db/SilentRelay.h"
#include "tests/db/TestServer.h"

using namespace spyhop;

namespace {

// A session through a relay of its own
struct RelayedSession {
	static ConnectionProfile
	Target(SslMode mode)
	{
		ConnectionProfile profile = TestServer::FromEnvironment().profile;
		profile.sslMode = mode;
		return profile;
	}

	explicit RelayedSession(SslMode mode)
		:
		relay(Target(mode)),
		db(std::make_unique<DbSession>(relay.Profile(), TestServer::FromEnvironment().password))
	{
	}

	SilentRelay relay;
	std::unique_ptr<DbSession> db;
};


struct Outcome {
	std::string name;
	double seconds = 0;
	std::string error;
	bool isConnectionLost = false;
	int rowCount = 0;
};


double
SecondsSince(std::chrono::steady_clock::time_point start)
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}


// Runs the same case without and with encryption (when the server has it) at the same time
std::vector<Outcome>
ForEachMode(const std::function<Outcome(RelayedSession&)>& run)
{
	std::vector<std::pair<std::string, SslMode>> modes = { { "plain", SslMode::None } };
	if (TestServer::FromEnvironment().hasTls)
		modes.push_back({ "encrypted", SslMode::Required });
	std::vector<std::future<Outcome>> running;
	for (const auto& [name, mode] : modes) {
		running.push_back(std::async(std::launch::async, [&run, name = name, mode = mode] {
			RelayedSession session(mode);
			Outcome outcome = run(session);
			outcome.name = name;

			// Closing a dead connection must not wait either
			const auto start = std::chrono::steady_clock::now();
			session.db.reset();
			if (SecondsSince(start) > 4)
				outcome.error += " (closing took " + std::to_string(SecondsSince(start)) + " s)";
			return outcome;
		}));
	}
	std::vector<Outcome> outcomes;
	for (std::future<Outcome>& result : running) {
		outcomes.push_back(result.get());
		MESSAGE(outcomes.back().name << ": " << outcomes.back().seconds << " s, " << outcomes.back().rowCount << " rows, "
			<< outcomes.back().error);
	}
	return outcomes;
}


// Runs a statement, makes the connection silent after a moment, and presses Stop a second later
Outcome
RunAndStop(RelayedSession& session, const std::string& sql, bool isNetworkGone)
{
	std::thread user([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(700));
		if (isNetworkGone)
			session.relay.SilenceAll();
		else
			session.relay.SilenceOld();
		std::this_thread::sleep_for(std::chrono::seconds(1));
		session.db->RequestStop();
	});
	const auto start = std::chrono::steady_clock::now();
	const StatementResult result = QueryExecutor::Execute(*session.db, sql, 0, nullptr);
	Outcome outcome;
	outcome.seconds = SecondsSince(start);
	user.join();
	outcome.error = result.errorMessage.value_or("");
	outcome.isConnectionLost = DbError("", result.errorNumber).IsConnectionLost();
	outcome.rowCount = result.resultSets.empty() ? 0 : result.resultSets[0]->RowCount();
	return outcome;
}


// 10^digits rows
std::string
ManyRows(int digits)
{
	const std::string tenRows = "(SELECT 0 AS n UNION ALL SELECT 1 UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 "
		"UNION ALL SELECT 5 UNION ALL SELECT 6 UNION ALL SELECT 7 UNION ALL SELECT 8 UNION ALL SELECT 9)";
	std::string sql = "SELECT d0.n, 'some text to give the row a realistic size' AS filler FROM " + tenRows + " AS d0";
	for (int digit = 1; digit < digits; digit++)
		sql += " CROSS JOIN " + tenRows + " AS d" + std::to_string(digit);
	return sql;
}

} // namespace


TEST_CASE("Dead connection: the test before a statement gives up after ten seconds")
{
	const std::vector<Outcome> outcomes = ForEachMode([](RelayedSession& session) {
		Outcome outcome;
		if (!session.db->Ping())
			outcome.error = "the first ping failed";
		session.relay.SilenceOld();
		const auto start = std::chrono::steady_clock::now();
		outcome.isConnectionLost = !session.db->Ping();
		outcome.seconds = SecondsSince(start);

		// The second one knows it already
		const auto again = std::chrono::steady_clock::now();
		if (session.db->Ping() || SecondsSince(again) > 1)
			outcome.error += " the second ping did not fail at once";
		return outcome;
	});
	for (const Outcome& outcome : outcomes) {
		CAPTURE(outcome.name);
		CHECK(outcome.isConnectionLost);
		CHECK(outcome.error == "");
		CHECK(outcome.seconds > 9);
		CHECK(outcome.seconds < 13);
	}
}

TEST_CASE("Dead connection: the app's own queries have a limit, and a slow answer within it is fine")
{
	const std::vector<Outcome> outcomes = ForEachMode([](RelayedSession& session) {
		Outcome outcome;
		session.db->SetAnswerLimit(std::chrono::seconds(4));
		session.db->Query("SELECT SLEEP(2)");
		session.relay.SilenceOld();
		const auto start = std::chrono::steady_clock::now();
		try {
			session.db->Query("SELECT 1");
		} catch (const NoAnswerError& error) {
			outcome.error = error.what();
			outcome.isConnectionLost = error.IsConnectionLost();
		}
		outcome.seconds = SecondsSince(start);
		return outcome;
	});
	for (const Outcome& outcome : outcomes) {
		CAPTURE(outcome.name);
		CHECK(outcome.isConnectionLost);
		CHECK(outcome.error == "The server did not answer any more, so the connection was closed.");
		CHECK(outcome.seconds > 3);
		CHECK(outcome.seconds < 7);
	}
}

TEST_CASE("Dead connection: a long statement has no limit")
{
	for (const Outcome& outcome : ForEachMode([](RelayedSession& session) {
			// Longer than the limit of a ping
			const auto start = std::chrono::steady_clock::now();
			const StatementResult result = QueryExecutor::Execute(*session.db, "SELECT SLEEP(14)", 0, nullptr);
			return Outcome{ "", SecondsSince(start), result.errorMessage.value_or(""), !session.db->Ping(),
				result.resultSets.at(0)->RowCount() };
		})) {
		CAPTURE(outcome.name);
		CHECK(outcome.error == "");
		CHECK(outcome.rowCount == 1);
		CHECK(outcome.seconds >= 13);
		CHECK_FALSE(outcome.isConnectionLost);
	}
}

TEST_CASE("Dead connection: Stop ends the wait when the network is gone")
{
	for (const Outcome& outcome : ForEachMode([](RelayedSession& session) {
			return RunAndStop(session, "SELECT SLEEP(60)", true);
		})) {
		CAPTURE(outcome.name);
		CHECK(outcome.isConnectionLost);

		// The second connection is given five seconds
		CHECK(outcome.seconds < 15);
	}
}

TEST_CASE("Dead connection: Stop ends the wait when only this connection is dead")
{
	for (const Outcome& outcome : ForEachMode([](RelayedSession& session) {
			return RunAndStop(session, "SELECT SLEEP(60)", false);
		})) {
		CAPTURE(outcome.name);
		CHECK(outcome.isConnectionLost);

		// The server has stopped the statement, but its answer never comes
		CHECK(outcome.seconds > 25);
		CHECK(outcome.seconds < 40);
	}
}

TEST_CASE("Dead connection: Stop keeps the rows that arrived")
{
	for (const Outcome& outcome : ForEachMode([](RelayedSession& session) {
			return RunAndStop(session, ManyRows(7), true);
		})) {
		CAPTURE(outcome.name);
		CHECK(outcome.isConnectionLost);
		CHECK(outcome.rowCount > 0);
		CHECK(outcome.rowCount < 10000000);
		CHECK(outcome.seconds < 20);
	}
}

TEST_CASE("Dead connection: Stop also ends sending a large statement")
{
	for (const Outcome& outcome : ForEachMode([](RelayedSession& session) {
			// Silent before it starts, so the statement gets stuck on its way
			session.relay.SilenceAll();
			return RunAndStop(session, "SELECT LENGTH('" + std::string(8000000, 'x') + "')", true);
		})) {
		CAPTURE(outcome.name);
		CHECK(outcome.isConnectionLost);
		CHECK(outcome.seconds < 15);
	}
}
