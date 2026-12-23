#include "core/store/SchemaCacheStore.h"

#include <chrono>
#include <system_error>

#include "core/store/JsonFile.h"
#include "core/text/Ascii.h"
#include "core/text/UtcTime.h"

namespace spyhop {

using nlohmann::json;

namespace {

// The field names are those of the C# app's file

json
ToJson(const ForeignKeyLink& link)
{
	return {
		{ "Table", link.table },
		{ "ConstraintName", link.constraintName },
		{ "Columns", link.columns },
		{ "ReferencedSchema", link.referencedSchema },
		{ "ReferencedTable", link.referencedTable },
		{ "ReferencedColumns", link.referencedColumns },
	};
}


ForeignKeyLink
ToForeignKeyLink(const json& entry)
{
	ForeignKeyLink link;
	entry.at("Table").get_to(link.table);
	entry.at("ConstraintName").get_to(link.constraintName);
	entry.at("Columns").get_to(link.columns);
	entry.at("ReferencedSchema").get_to(link.referencedSchema);
	entry.at("ReferencedTable").get_to(link.referencedTable);
	entry.at("ReferencedColumns").get_to(link.referencedColumns);
	return link;
}


json
ToJson(const SchemaObjects& objects)
{
	json foreignKeys = json::array();
	for (const ForeignKeyLink& link : objects.foreignKeys)
		foreignKeys.push_back(ToJson(link));

	json columns = json::object();
	for (const auto& [table, names] : objects.columnsByTable)
		columns[table] = names;

	return {
		{ "Tables", objects.tableNames },
		{ "Views", objects.viewNames },
		{ "Columns", std::move(columns) },
		{ "ForeignKeys", std::move(foreignKeys) },
	};
}


SchemaObjects
ToSchemaObjects(const json& entry)
{
	SchemaObjects objects;
	entry.at("Tables").get_to(objects.tableNames);
	for (const json& view : entry.at("Views"))
		objects.viewNames.insert(view.get<std::string>());
	for (const auto& [table, names] : entry.at("Columns").items())
		objects.columnsByTable[table] = names.get<std::vector<std::string>>();
	for (const json& link : entry.at("ForeignKeys"))
		objects.foreignKeys.push_back(ToForeignKeyLink(link));
	return objects;
}

} // namespace


SchemaCacheStore::SchemaCacheStore(const std::filesystem::path& dataDirectory)
	:
	fDirectory(dataDirectory / "schemacache")
{
}


std::string
SchemaCacheStore::ServerKeyOf(std::string_view userName, std::string_view host, int port)
{
	return Ascii::ToLower(std::string(userName) + "@" + std::string(host) + ":" + std::to_string(port));
}


std::optional<SchemaSnapshot>
SchemaCacheStore::Load(std::string_view connectionId, std::string_view serverKey) const
{
	const std::optional<json> content = JsonFile::Read(PathFor(connectionId));
	if (!content)
		return std::nullopt;

	// A file that does not have the expected fields must never stop a connection from opening
	try {
		SchemaSnapshot snapshot;
		content->at("FormatVersion").get_to(snapshot.formatVersion);
		content->at("ServerKey").get_to(snapshot.serverKey);
		if (snapshot.formatVersion != kCurrentFormatVersion || snapshot.serverKey != serverKey)
			return std::nullopt;

		content->at("SchemaNames").get_to(snapshot.schemaNames);
		for (const auto& [name, entry] : content->at("Schemas").items())
			snapshot.schemas[name] = ToSchemaObjects(entry);
		return snapshot;
	} catch (const json::exception&) {
		return std::nullopt;
	}
}


bool
SchemaCacheStore::Save(std::string_view connectionId, const SchemaSnapshot& snapshot)
{
	json schemas = json::object();
	for (const auto& [name, objects] : snapshot.schemas)
		schemas[name] = ToJson(objects);

	const json content = {
		{ "FormatVersion", snapshot.formatVersion },
		{ "ServerKey", snapshot.serverKey },
		{ "SavedUtc", UtcTime::ToText(std::chrono::system_clock::now()) },
		{ "SchemaNames", snapshot.schemaNames },
		{ "Schemas", std::move(schemas) },
	};

	// Compact: a large server can have many thousands of names, and nobody reads this file by hand
	const std::lock_guard lock(fWriteMutex);
	return JsonFile::Write(PathFor(connectionId), content, false);
}


void
SchemaCacheStore::Delete(std::string_view connectionId)
{
	const std::lock_guard lock(fWriteMutex);
	std::error_code ignored;
	std::filesystem::remove(PathFor(connectionId), ignored);
}


std::filesystem::path
SchemaCacheStore::PathFor(std::string_view connectionId) const
{
	return fDirectory / JsonFile::NameForId(connectionId);
}

} // namespace spyhop
