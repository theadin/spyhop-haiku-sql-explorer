#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/db/QueryExecutor.h"
#include "core/db/QueryTable.h"

namespace spyhop {

// A table, view or sequence (MariaDB) that can be exported
struct DumpObject {
	enum class Kind {
		Table,
		View,
		Sequence
	};

	std::string schema;
	std::string name;
	Kind kind = Kind::Table;
};


struct DumpOptions {
	std::vector<DumpObject> objects;

	// The CREATE statements
	bool withStructure = true;
	// The rows, as INSERT statements
	bool withData = true;
	// DROP ... IF EXISTS before each CREATE
	bool withDrop = true;
	// Procedures, functions and events of the schemas, and the triggers of the chosen tables
	bool withRoutines = false;
	// All InnoDB tables as they were at one moment, although others go on working
	bool isSnapshot = true;

	int rowsPerInsert = 500;
};


struct DumpProgress {
	// "shop.orders"
	std::string objectName;
	size_t objectsDone = 0;
	size_t objectCount = 0;
	uint64_t rowCount = 0;
};


// Writes schemas as an SQL script that both this app and the mysql program can run. Rows go straight to the file, so a table
// of any size can be exported.
//
// What the script does beyond the C# version of the app: a procedure, function, trigger or event keeps its own SQL mode, and an
// event its time zone; a view comes after the views it uses; TIMESTAMP values are written in UTC, so they stay right on a
// server in another time zone; triggers keep their order.
class DumpExporter {
public:
	// The user stopped it
	class Stopped : public std::runtime_error {
	public:
		Stopped() : std::runtime_error("The export was stopped.") {}
	};

	// Both are the same session, which is used for nothing else. Its settings are changed.
	DumpExporter(QuerySource& source, StatementConnection& connection);

	// Called often. It must not take long.
	std::function<void(const DumpProgress& progress)> onProgress;

	// What can be exported: everything outside the system schemas, ordered by schema and name
	static std::vector<DumpObject> ReadObjects(QuerySource& source);

	// Both throw DbError, Stopped, or another exception that says what is wrong, and give the number of rows
	uint64_t Write(std::ostream& stream, const DumpOptions& options, const std::string& timeText);

	// Replaces the file only when everything was written. Until then the script is in a file with ".part" at the end of its
	// name, which is removed after an error.
	uint64_t WriteFile(const std::filesystem::path& path, const DumpOptions& options, const std::string& timeText);

private:
	void PrepareSession(bool isSnapshot);
	void UseSchema(std::ostream& stream, const std::string& schema);
	void WriteSchema(std::ostream& stream, const std::string& schema);
	void WriteTable(std::ostream& stream, const DumpObject& table, const DumpOptions& options);
	void WriteSequence(std::ostream& stream, const DumpObject& sequence, const DumpOptions& options);
	void WriteView(std::ostream& stream, const DumpObject& view, bool withDrop);
	void WriteRows(std::ostream& stream, const DumpObject& table, int rowsPerInsert);
	void WriteCode(std::ostream& stream, const char* keyword, const std::string& schema, const std::string& name, bool withDrop);
	std::vector<DumpObject> OrderViews(const std::vector<DumpObject>& views);
	std::string CreateText(const std::string& statement, const char* column);
	void CheckStop() const;
	void Report();

	QuerySource& fSource;
	StatementConnection& fConnection;
	DumpProgress fProgress;

	// The schema of the last USE in the script
	std::string fCurrentSchema;
};

} // namespace spyhop
