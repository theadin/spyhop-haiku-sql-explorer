#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

#include "core/db/QueryExecutor.h"
#include "core/db/QueryTable.h"

namespace spyhop {

struct ImportProgress {
	// 0 to 1: how much of the file is done
	double fraction = 0;
	uint64_t statementCount = 0;
	size_t errorCount = 0;
};


struct ImportResult {
	enum class End {
		// The whole file was read
		Finished,
		// The first error ended it, or the connection was lost
		StoppedByError,
		StoppedByUser
	};

	End end = End::Finished;

	// Statements that worked
	uint64_t statementCount = 0;

	// All of them are counted, and the first ones are kept with the beginning of their statement
	size_t errorCount = 0;
	std::vector<std::string> errors;

	// Changes that the script did not commit, so they are lost
	int uncommittedCount = 0;
};


// Runs an SQL script from a file. It is read in pieces, so its size does not matter.
namespace ScriptImporter {

inline constexpr size_t kMaxKeptErrors = 200;

// Gives each statement to a function, which throws when the statement fails. A DbError of a lost connection always ends the
// script. Throws std::runtime_error for a file that is not a script.
ImportResult Run(std::istream& stream, const std::function<void(const std::string& sql)>& execute, bool stopOnError,
	const std::function<bool()>& isStopRequested, const std::function<void(const ImportProgress&)>& onProgress = nullptr);

// Runs the statements of a file on a session, which is used for nothing else
ImportResult RunFile(const std::filesystem::path& path, StatementConnection& connection, QuerySource& source, bool stopOnError,
	const std::function<void(const ImportProgress&)>& onProgress = nullptr);

} // namespace ScriptImporter

} // namespace spyhop
