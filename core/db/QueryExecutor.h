#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/db/QueryRunMonitor.h"
#include "core/model/ResultColumn.h"
#include "core/model/StatementResult.h"

namespace spyhop {

// What the executor needs from a connection: a DbSession, or a fake in the tests. Everything but IsStopRequested is
// called on one thread only, and the functions that talk to the server throw DbError.
class StatementConnection {
public:
	virtual ~StatementConnection() = default;

	// Sends a statement and waits until the server starts answering. The first result is then the current one.
	virtual void Start(const std::string& sql) = 0;

	// The columns of the current result; none when it has no rows to read (the result of an INSERT)
	virtual const std::vector<ResultColumn>& Columns() const = 0;

	// Reads the next row of the current result. False after the last one. The values are valid until the next call.
	virtual bool ReadRow(std::vector<CellValue>& values) = 0;

	// Moves on to the next result (a CALL can have several). False after the last one.
	virtual bool NextResult() = 0;

	// Rows changed by the statement; -1 when it does not report that
	virtual int64_t RowsAffected() const = 0;
	virtual uint64_t LastInsertId() const = 0;

	// Must follow every Start, also when that failed. Skips what was not read, so the connection is ready for the next
	// statement. With "abandon" the server is first told to stop sending the rest.
	virtual void Finish(bool abandon) noexcept = 0;

	// True after the user pressed Stop
	virtual bool IsStopRequested() const = 0;
};


namespace QueryExecutor {

// Runs one statement (without its delimiter) and reads all its results. Errors are returned in the result and not thrown,
// so a script can report them and stop.
//
// At most rowLimit rows are read per result set; 0 is no limit. A statement with its own LIMIT ignores it. The monitor may
// be null; with it the rows can be shown while the rest is still arriving.
StatementResult Execute(StatementConnection& connection, const std::string& sql, int rowLimit,
	QueryRunMonitor* monitor = nullptr);

} // namespace QueryExecutor

} // namespace spyhop
