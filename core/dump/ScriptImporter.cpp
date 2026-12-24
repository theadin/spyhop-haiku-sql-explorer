#include "core/dump/ScriptImporter.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <istream>
#include <stdexcept>

#include "core/db/DbError.h"
#include "core/edit/TransactionState.h"
#include "core/sql/SqlStatementSplitter.h"
#include "core/sql/TransactionStatement.h"
#include "core/text/Ascii.h"

namespace spyhop::ScriptImporter {

namespace {

constexpr size_t kChunkSize = 64 * 1024;
constexpr size_t kMaxErrorStatementLength = 160;

// Enough of a statement to see what it does to the transaction
constexpr size_t kStatementStartLength = 4096;

// "Query was empty". A statement in a comment such as /*!80000 ... */ is empty for a server that it is not meant for.
constexpr unsigned int kEmptyQuery = 1065;


// The beginning of a statement on one line
std::string
Shorten(std::string_view sql)
{
	size_t length = std::min(sql.size(), kMaxErrorStatementLength);
	while (length < sql.size() && length > 0 && (static_cast<unsigned char>(sql[length]) & 0xc0) == 0x80)
		length--;
	std::string line(sql.substr(0, length));
	std::replace_if(line.begin(), line.end(), Ascii::IsSpace, ' ');
	return length < sql.size() ? line + "…" : line;
}


// Removes the mark at the start of a UTF-8 file, and refuses files that hold something else
void
CheckStart(std::string& text)
{
	if (text.starts_with("\xef\xbb\xbf"))
		text.erase(0, 3);
	else if (text.starts_with("\xff\xfe") || text.starts_with("\xfe\xff"))
		throw std::runtime_error("The file is in UTF-16. Save it as UTF-8 first.");
	else if (text.starts_with("\x1f\x8b") || text.starts_with("PK\x03\x04"))
		throw std::runtime_error("The file is compressed. Unpack it first.");
}

} // namespace


ImportResult
Run(std::istream& stream, const std::function<void(const std::string&)>& execute, bool stopOnError,
	const std::function<bool()>& isStopRequested, const std::function<void(const ImportProgress&)>& onProgress)
{
	// The length, when the stream has one
	stream.seekg(0, std::ios::end);
	const std::streamoff size = stream ? static_cast<std::streamoff>(stream.tellg()) : 0;
	stream.clear();
	stream.seekg(0);
	stream.clear();

	ImportResult result;
	std::string pending;
	std::string delimiter(SqlStatementSplitter::kDefaultDelimiter);

	// Where the pending text starts in the file
	uint64_t position = 0;
	bool isStart = true;

	// Runs statements in order. False when the script ends here.
	const auto runStatements = [&](const std::vector<SqlStatement>& statements) {
		for (const SqlStatement& statement : statements) {
			if (isStopRequested()) {
				result.end = ImportResult::End::StoppedByUser;
				return false;
			}
			try {
				execute(statement.text);
				result.statementCount++;
			} catch (const std::exception& error) {
				// Stop interrupts the statement, which is not an error of the script
				if (isStopRequested()) {
					result.end = ImportResult::End::StoppedByUser;
					return false;
				}
				result.errorCount++;
				if (result.errors.size() < kMaxKeptErrors)
					result.errors.push_back(std::string(error.what()) + " — " + Shorten(statement.text));

				// Without the session its variables, its schema and its transaction are gone, so nothing after it would be right
				const DbError* dbError = dynamic_cast<const DbError*>(&error);
				if (stopOnError || (dbError != nullptr && dbError->IsConnectionLost())) {
					result.end = ImportResult::End::StoppedByError;
					return false;
				}
			}
			if (onProgress) {
				const double done = static_cast<double>(position + statement.fullEnd);
				onProgress({ size > 0 ? std::clamp(done / static_cast<double>(size), 0.0, 1.0) : 0, result.statementCount,
					result.errorCount });
			}
		}
		return true;
	};

	while (true) {
		// A long statement is read in larger and larger pieces, so it is not searched again too often
		const size_t oldLength = pending.size();
		const size_t wanted = std::max(kChunkSize, oldLength);
		pending.resize(oldLength + wanted);
		stream.read(pending.data() + oldLength, static_cast<std::streamsize>(wanted));
		const size_t count = static_cast<size_t>(stream.gcount());
		pending.resize(oldLength + count);
		if (stream.bad())
			throw std::runtime_error("The file could not be read.");
		if (isStart)
			CheckStart(pending);
		isStart = false;
		if (isStopRequested()) {
			result.end = ImportResult::End::StoppedByUser;
			return result;
		}

		// At the end the last statement may have no delimiter
		const bool isEnd = count < wanted;
		if (isEnd)
			pending += "\n" + delimiter;
		const SqlScanResult scan = SqlStatementSplitter::ScanChunk(pending, delimiter);
		if (!runStatements(scan.statements))
			break;
		if (isEnd) {
			// What is left was never closed: a text or a comment. It is only the added delimiter after a DELIMITER line.
			const std::string_view rest = Ascii::Trim(std::string_view(pending).substr(scan.consumedLength));
			if (!rest.empty() && rest != delimiter) {
				result.errorCount++;
				result.errors.push_back("The file ends in the middle of a statement — " + Shorten(rest));
				result.end = ImportResult::End::StoppedByError;
			}
			break;
		}
		pending.erase(0, scan.consumedLength);
		position += scan.consumedLength;
		delimiter = scan.delimiterAtConsumed;
	}
	if (onProgress && result.end == ImportResult::End::Finished)
		onProgress({ 1, result.statementCount, result.errorCount });
	return result;
}


ImportResult
RunFile(const std::filesystem::path& path, StatementConnection& connection, QuerySource& source, bool stopOnError,
	const std::function<void(const ImportProgress&)>& onProgress)
{
	errno = 0;
	std::ifstream file(path, std::ios::binary);
	if (!file)
		throw std::runtime_error("The file could not be opened: " + std::string(std::strerror(errno)));

	TransactionState transaction;
	const auto execute = [&](const std::string& sql) {
		// The rows of a SELECT or CALL are of no use here
		try {
			connection.Start(sql);
			std::vector<CellValue> values;
			do {
				while (!connection.Columns().empty() && connection.ReadRow(values)) {
				}
			} while (connection.NextResult());
			connection.Finish(false);
		} catch (const DbError& error) {
			connection.Finish(false);
			if (error.Number() == kEmptyQuery)
				return;
			transaction.StatementFailed(error.Number());
			throw;
		}

		// What is not committed when the script ends is lost with the session
		const std::string start = sql.substr(0, kStatementStartLength);
		transaction.StatementSucceeded(start);
		if (TransactionStatement::Classify(start) == TransactionStatement::Effect::SetsAutocommit)
			transaction.SetAutoCommit(source.Query("SELECT @@autocommit AS MODE").Number(0, "MODE") != 0);
	};
	ImportResult result = Run(file, execute, stopOnError, [&] { return connection.IsStopRequested(); }, onProgress);
	result.uncommittedCount = transaction.PendingCount();
	return result;
}

} // namespace spyhop::ScriptImporter
