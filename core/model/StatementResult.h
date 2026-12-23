#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/model/ResultSet.h"

namespace spyhop {

using Seconds = std::chrono::duration<double>;


// The outcome of one SQL statement
struct StatementResult {
	std::string sql;
	Seconds duration{ 0 };

	// Time until the server started answering, which is about how long it worked on the statement. Empty when the statement
	// failed before that. The rest of the duration went into receiving the rows.
	std::optional<Seconds> executeTime;

	// Rows changed by INSERT, UPDATE or DELETE; -1 for statements that do not report it
	int64_t rowsAffected = -1;
	uint64_t lastInsertId = 0;

	std::vector<std::shared_ptr<ResultSet>> resultSets;

	std::optional<std::string> errorMessage;
	unsigned int errorNumber = 0;
	bool wasCancelled = false;

	bool Succeeded() const { return !errorMessage; }

	std::optional<Seconds>
	FetchTime() const
	{
		return executeTime ? std::optional<Seconds>(duration - *executeTime) : std::nullopt;
	}
};

} // namespace spyhop
