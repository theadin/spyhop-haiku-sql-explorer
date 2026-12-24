#include "core/dump/DumpExporter.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <map>
#include <ostream>
#include <set>
#include <system_error>

#include "core/db/DbError.h"
#include "core/db/MetadataService.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlLiteral.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// The SQL mode of the script: a backslash is special in a text, and a 0 in an AUTO_INCREMENT column stays 0
constexpr const char* kScriptMode = "NO_AUTO_VALUE_ON_ZERO";

// An INSERT ends here even when it has fewer rows than allowed, so the server accepts its length
constexpr size_t kMaxInsertLength = 1024 * 1024;

constexpr uint64_t kRowsPerReport = 1000;


// The mode without the parts that some servers do not know. NO_AUTO_CREATE_USER is only about GRANT; MariaDB has it by
// default, and MySQL 8 refuses it.
std::string
PortableMode(const std::string& mode)
{
	std::string portable;
	size_t start = 0;
	while (start <= mode.size()) {
		const size_t end = std::min(mode.find(',', start), mode.size());
		const std::string part = mode.substr(start, end - start);
		if (!part.empty() && part != "NO_AUTO_CREATE_USER")
			portable += (portable.empty() ? "" : ",") + part;
		start = end + 1;
	}
	return portable;
}


// A delimiter that the text does not contain
std::string
DelimiterFor(const std::string& text)
{
	std::string delimiter = ";;";
	while (text.find(delimiter) != std::string::npos)
		delimiter += delimiter.size() % 2 == 0 ? '$' : ';';
	return delimiter;
}

} // namespace


DumpExporter::DumpExporter(QuerySource& source, StatementConnection& connection)
	:
	fSource(source),
	fConnection(connection)
{
}


std::vector<DumpObject>
DumpExporter::ReadObjects(QuerySource& source)
{
	const QueryTable table = source.Query(
		"SELECT TABLE_SCHEMA, TABLE_NAME, TABLE_TYPE "
		"FROM information_schema.TABLES "
		"WHERE TABLE_SCHEMA NOT IN ('information_schema', 'mysql', 'performance_schema', 'sys') "
		"ORDER BY TABLE_SCHEMA, TABLE_NAME");
	std::vector<DumpObject> objects;
	for (int row = 0; row < table.RowCount(); row++) {
		const std::string type = table.Text(row, "TABLE_TYPE");
		if (SchemaInfo{ table.Text(row, "TABLE_SCHEMA"), {}, {} }.IsSystem())
			continue;
		objects.push_back({ table.Text(row, "TABLE_SCHEMA"), table.Text(row, "TABLE_NAME"),
			Ascii::ContainsIgnoreCase(type, "VIEW") ? DumpObject::Kind::View
				: Ascii::EqualsIgnoreCase(type, "SEQUENCE") ? DumpObject::Kind::Sequence : DumpObject::Kind::Table });
	}
	return objects;
}


// #pragma mark - The script


uint64_t
DumpExporter::Write(std::ostream& stream, const DumpOptions& options, const std::string& timeText)
{
	fProgress = {};
	fProgress.objectCount = options.objects.size();
	fCurrentSchema.clear();
	try {
		const std::string version = MetadataService(fSource).GetServerVersion();
		PrepareSession(options.isSnapshot);

		// The settings of the script. They are put back at its end.
		stream << "-- Spyhop - SQL Explorer dump\n-- Server version: " << version << "\n-- Generated: " << timeText << "\n\n"
			<< "SET NAMES utf8mb4;\n"
			<< "SET @OLD_FOREIGN_KEY_CHECKS=@@FOREIGN_KEY_CHECKS, FOREIGN_KEY_CHECKS=0;\n"
			<< "SET @OLD_UNIQUE_CHECKS=@@UNIQUE_CHECKS, UNIQUE_CHECKS=0;\n"
			<< "SET @OLD_SQL_MODE=@@SQL_MODE, SQL_MODE='" << kScriptMode << "';\n"
			<< "SET @OLD_TIME_ZONE=@@TIME_ZONE, TIME_ZONE='+00:00';\n\n";

		// The schemas, in the order they were chosen
		std::vector<std::string> schemas;
		for (const DumpObject& object : options.objects) {
			if (std::find(schemas.begin(), schemas.end(), object.schema) == schemas.end())
				schemas.push_back(object.schema);
		}
		for (const std::string& schema : schemas)
			WriteSchema(stream, schema);

		// Sequences first, because a table can take its default from one; then the tables
		for (const DumpObject::Kind kind : { DumpObject::Kind::Sequence, DumpObject::Kind::Table }) {
			for (const DumpObject& object : options.objects) {
				if (object.kind != kind)
					continue;
				CheckStop();
				fProgress.objectName = object.schema + "." + object.name;
				Report();
				UseSchema(stream, object.schema);
				if (kind == DumpObject::Kind::Sequence)
					WriteSequence(stream, object, options);
				else
					WriteTable(stream, object, options);
				fProgress.objectsDone++;
			}
		}

		// Procedures and functions, which views can use
		if (options.withRoutines) {
			for (const std::string& schema : schemas) {
				for (const RoutineInfo& routine : MetadataService(fSource).GetRoutines(schema)) {
					UseSchema(stream, schema);
					WriteCode(stream, routine.isFunction ? "FUNCTION" : "PROCEDURE", schema, routine.name, options.withDrop);
				}
			}
		}

		// The views of all schemas, because they can use each other
		std::vector<DumpObject> views;
		for (const DumpObject& object : options.objects) {
			if (object.kind == DumpObject::Kind::View)
				views.push_back(object);
		}
		for (const DumpObject& view : options.withStructure ? OrderViews(views) : std::vector<DumpObject>()) {
			CheckStop();
			fProgress.objectName = view.schema + "." + view.name;
			Report();
			UseSchema(stream, view.schema);
			WriteView(stream, view, options.withDrop);
			fProgress.objectsDone++;
		}

		// Triggers at the end, so they do not run for the rows above. Several for the same event run in the order they are made.
		for (const std::string& schema : options.withRoutines ? schemas : std::vector<std::string>()) {
			const QueryTable triggers = fSource.Query(
				"SELECT * FROM information_schema.TRIGGERS WHERE TRIGGER_SCHEMA = ? "
				"ORDER BY EVENT_OBJECT_TABLE, ACTION_TIMING, EVENT_MANIPULATION, ACTION_ORDER, CREATED, TRIGGER_NAME", { schema });
			for (int row = 0; row < triggers.RowCount(); row++) {
				const std::string table = triggers.Text(row, "EVENT_OBJECT_TABLE");
				const bool isChosen = std::any_of(options.objects.begin(), options.objects.end(), [&](const DumpObject& object) {
					return object.schema == schema && Ascii::EqualsIgnoreCase(object.name, table);
				});
				if (!isChosen)
					continue;
				UseSchema(stream, schema);
				WriteCode(stream, "TRIGGER", schema, triggers.Text(row, "TRIGGER_NAME"), options.withDrop);
			}
			for (const EventInfo& event : MetadataService(fSource).GetEvents(schema)) {
				UseSchema(stream, schema);
				WriteCode(stream, "EVENT", schema, event.name, options.withDrop);
			}
		}

		stream << "SET TIME_ZONE=@OLD_TIME_ZONE;\nSET SQL_MODE=@OLD_SQL_MODE;\nSET UNIQUE_CHECKS=@OLD_UNIQUE_CHECKS;\n"
			<< "SET FOREIGN_KEY_CHECKS=@OLD_FOREIGN_KEY_CHECKS;\n\n-- Dump completed\n";
		fProgress.objectsDone = fProgress.objectCount;
		Report();
	} catch (const DbError&) {
		// Stop interrupts the statement that is running
		CheckStop();
		throw;
	}
	return fProgress.rowCount;
}


uint64_t
DumpExporter::WriteFile(const std::filesystem::path& path, const DumpOptions& options, const std::string& timeText)
{
	std::filesystem::path partPath = path;
	partPath += ".part";
	errno = 0;
	std::ofstream file(partPath, std::ios::binary | std::ios::trunc);
	if (!file)
		throw std::runtime_error("The file could not be created: " + std::string(std::strerror(errno)));

	// A full disk ends the work at once and not at the next table
	file.exceptions(std::ios::badbit | std::ios::failbit);
	try {
		const uint64_t rowCount = Write(file, options, timeText);
		file.close();
		std::filesystem::rename(partPath, path);
		return rowCount;
	} catch (const std::exception& error) {
		const int number = errno;
		const bool isFileError = dynamic_cast<const std::ios::failure*>(&error) != nullptr;
		file.exceptions(std::ios::goodbit);
		file.close();
		std::error_code ignored;
		std::filesystem::remove(partPath, ignored);
		if (isFileError) {
			throw std::runtime_error("The file could not be written"
				+ (number != 0 ? ": " + std::string(std::strerror(number)) : std::string(".")));
		}
		throw;
	}
}


// #pragma mark - The parts


void
DumpExporter::PrepareSession(bool isSnapshot)
{
	// Names in backticks and texts in single quotes, and times in UTC as the script expects them. Writing the file can be
	// slow, and the server must not give up meanwhile.
	fSource.Query("SET SESSION sql_mode = ''");
	fSource.Query("SET SESSION sql_quote_show_create = 1");
	fSource.Query("SET SESSION time_zone = '+00:00'");
	fSource.Query("SET SESSION net_write_timeout = 86400");
	if (isSnapshot) {
		fSource.Query("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ");
		fSource.Query("START TRANSACTION WITH CONSISTENT SNAPSHOT");
		fSource.Query("SAVEPOINT spyhop_dump");
	}
}


void
DumpExporter::CheckStop() const
{
	if (fConnection.IsStopRequested())
		throw Stopped();
}


void
DumpExporter::Report()
{
	if (onProgress)
		onProgress(fProgress);
}


std::string
DumpExporter::CreateText(const std::string& statement, const char* column)
{
	const QueryTable table = fSource.Query(statement);
	const std::optional<std::string> text = table.RowCount() > 0 ? table.Value(0, column) : std::nullopt;

	// A script that silently leaves something out is worse than none
	if (!text || text->empty()) {
		throw std::runtime_error("The server does not show the definition (" + statement
			+ "). Your account may not have the right to see it.");
	}
	return *text;
}


void
DumpExporter::UseSchema(std::ostream& stream, const std::string& schema)
{
	if (schema == fCurrentSchema)
		return;
	fCurrentSchema = schema;
	stream << "USE " << SqlIdentifier::Quote(schema) << ";\n\n";

	// The server leaves the schema's name out of a view's text when it is the current one
	fSource.Query("USE " + SqlIdentifier::Quote(schema));
}


void
DumpExporter::WriteSchema(std::ostream& stream, const std::string& schema)
{
	constexpr std::string_view kStart = "CREATE DATABASE ";
	std::string text = CreateText("SHOW CREATE DATABASE " + SqlIdentifier::Quote(schema), "Create Database");
	if (text.starts_with(kStart))
		text.insert(kStart.size(), "IF NOT EXISTS ");
	stream << "-- Schema " << SqlIdentifier::Quote(schema) << "\n" << text << ";\n\n";
}


void
DumpExporter::WriteTable(std::ostream& stream, const DumpObject& table, const DumpOptions& options)
{
	const std::string name = SqlIdentifier::Quote(table.name);
	if (options.withStructure) {
		stream << "-- Table " << name << "\n";
		if (options.withDrop)
			stream << "DROP TABLE IF EXISTS " << name << ";\n";
		stream << CreateText("SHOW CREATE TABLE " + SqlIdentifier::Qualified(table.schema, table.name), "Create Table") << ";\n\n";
	}
	if (options.withData)
		WriteRows(stream, table, options.rowsPerInsert);

	// Lets others change the table again. The snapshot stays.
	if (options.isSnapshot)
		fSource.Query("ROLLBACK TO SAVEPOINT spyhop_dump");
}


void
DumpExporter::WriteRows(std::ostream& stream, const DumpObject& table, int rowsPerInsert)
{
	// Generated columns are computed again
	const std::vector<std::string> names = MetadataService(fSource).GetWritableColumns(table.schema, table.name);
	if (names.empty())
		return;
	const std::string name = SqlIdentifier::Quote(table.name);
	const std::string columnList = SqlIdentifier::QuoteList(names);
	const std::string start = "INSERT INTO " + name + " (" + columnList + ") VALUES\n";

	// The connection has to be made ready again also after an error
	struct Reading {
		StatementConnection& connection;
		bool isComplete = false;
		~Reading() { connection.Finish(!isComplete); }
	} reading{ fConnection };
	fConnection.Start("SELECT " + columnList + " FROM " + SqlIdentifier::Qualified(table.schema, table.name));

	std::vector<CellValue> values;
	std::string insert;
	int rowsInInsert = 0;
	bool isFirst = true;
	while (fConnection.ReadRow(values)) {
		if (rowsInInsert > 0 && (rowsInInsert >= rowsPerInsert || insert.size() >= kMaxInsertLength)) {
			stream << insert << ";\n";
			insert.clear();
			rowsInInsert = 0;
		}
		if (isFirst)
			stream << "-- Data of " << name << "\n";
		isFirst = false;
		insert += rowsInInsert == 0 ? start : ",\n";
		insert += "  (";
		for (size_t i = 0; i < values.size(); i++)
			insert += (i > 0 ? ", " : "") + SqlLiteral::Value(values[i], fConnection.Columns()[i]);
		insert += ')';
		rowsInInsert++;
		if (++fProgress.rowCount % kRowsPerReport == 0) {
			CheckStop();
			Report();
		}
	}
	if (rowsInInsert > 0)
		stream << insert << ";\n";
	if (!isFirst)
		stream << "\n";
	reading.isComplete = true;
	CheckStop();
}


void
DumpExporter::WriteSequence(std::ostream& stream, const DumpObject& sequence, const DumpOptions& options)
{
	const std::string name = SqlIdentifier::Quote(sequence.name);
	const std::string qualified = SqlIdentifier::Qualified(sequence.schema, sequence.name);
	if (options.withStructure) {
		stream << "-- Sequence " << name << "\n";
		if (options.withDrop)
			stream << "DROP SEQUENCE IF EXISTS " << name << ";\n";
		stream << CreateText("SHOW CREATE SEQUENCE " + qualified, "Create Table") << ";\n";
	}

	// Where it goes on
	if (options.withData) {
		const QueryTable table = fSource.Query("SELECT next_not_cached_value FROM " + qualified);
		stream << "DO SETVAL(" << name << ", " << table.Text(0, "next_not_cached_value") << ", 0);\n";
	}
	stream << "\n";
}


void
DumpExporter::WriteView(std::ostream& stream, const DumpObject& view, bool withDrop)
{
	const std::string name = SqlIdentifier::Quote(view.name);
	stream << "-- View " << name << "\n";
	if (withDrop)
		stream << "DROP VIEW IF EXISTS " << name << ";\n";
	stream << CreateText("SHOW CREATE VIEW " + SqlIdentifier::Qualified(view.schema, view.name), "Create View") << ";\n\n";
}


std::vector<DumpObject>
DumpExporter::OrderViews(const std::vector<DumpObject>& views)
{
	if (views.size() < 2)
		return views;

	// The text here always has the names with their schemas
	std::map<std::string, std::string> definitions;
	std::set<std::string> schemas;
	for (const DumpObject& view : views)
		schemas.insert(view.schema);
	for (const std::string& schema : schemas) {
		const QueryTable table = fSource.Query(
			"SELECT TABLE_NAME, VIEW_DEFINITION FROM information_schema.VIEWS WHERE TABLE_SCHEMA = ?", { schema });
		for (int row = 0; row < table.RowCount(); row++)
			definitions[SqlIdentifier::Qualified(schema, table.Text(row, "TABLE_NAME"))] = table.Text(row, "VIEW_DEFINITION");
	}

	// A view is added after all views that its text names. A name that only looks like a view costs nothing, and views cannot
	// use each other in a circle.
	std::vector<DumpObject> ordered;
	std::set<std::string> visited;
	const std::function<void(const DumpObject&)> add = [&](const DumpObject& view) {
		const std::string name = SqlIdentifier::Qualified(view.schema, view.name);
		if (!visited.insert(name).second)
			return;
		const std::string& definition = definitions[name];
		for (const DumpObject& other : views) {
			if (Ascii::ContainsIgnoreCase(definition, SqlIdentifier::Qualified(other.schema, other.name)))
				add(other);
		}
		ordered.push_back(view);
	};
	for (const DumpObject& view : views)
		add(view);
	return ordered;
}


void
DumpExporter::WriteCode(std::ostream& stream, const char* keyword, const std::string& schema, const std::string& name,
	bool withDrop)
{
	CheckStop();
	fProgress.objectName = schema + "." + name;
	Report();

	const std::string_view kind(keyword);
	const std::string statement = std::string("SHOW CREATE ") + keyword + " " + SqlIdentifier::Qualified(schema, name);
	const QueryTable table = fSource.Query(statement);
	const std::string text = CreateText(statement, kind == "TRIGGER" ? "SQL Original Statement" : kind == "EVENT" ? "Create Event"
		: kind == "FUNCTION" ? "Create Function" : "Create Procedure");

	// The server stores the SQL mode of the session together with the code, and an event also its time zone
	const std::string quoted = SqlIdentifier::Quote(name);
	const std::string timeZone = kind == "EVENT" ? table.Text(0, "time_zone") : std::string();
	const std::string delimiter = DelimiterFor(text);
	stream << "-- " << keyword << " " << quoted << "\n";
	if (withDrop)
		stream << "DROP " << keyword << " IF EXISTS " << quoted << ";\n";
	stream << "SET SQL_MODE=" << SqlLiteral::Quote(PortableMode(table.Text(0, "sql_mode"))) << ";\n";
	if (!timeZone.empty())
		stream << "SET TIME_ZONE=" << SqlLiteral::Quote(timeZone) << ";\n";

	// The delimiter has a line of its own, because the code can end with a comment
	stream << "DELIMITER " << delimiter << "\n" << text << "\n" << delimiter << "\nDELIMITER ;\n";
	if (!timeZone.empty())
		stream << "SET TIME_ZONE='+00:00';\n";
	stream << "SET SQL_MODE='" << kScriptMode << "';\n\n";
}

} // namespace spyhop
