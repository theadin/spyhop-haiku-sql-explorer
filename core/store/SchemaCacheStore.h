#pragma once

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/Metadata.h"

namespace spyhop {

// What is written to a connection's schema cache file: the names of the tables, views and columns of the schemas that
// were opened, so autocomplete works at once the next time. Only names are kept, no data.
struct SchemaSnapshot {
	// Which layout of the file was written; a file with another number is ignored
	int formatVersion = 1;

	// The server and user the names were read with (see SchemaCacheStore::ServerKeyOf)
	std::string serverKey;

	// The schemas that exist on the server
	std::vector<std::string> schemaNames;

	// The loaded schemas by name
	std::map<std::string, SchemaObjects> schemas;
};


// Keeps the schema names of each connection as JSON in "schemacache", one file per connection. Safe to use from several
// threads.
class SchemaCacheStore {
public:
	// Raise this when the layout of SchemaSnapshot changes; older files are then ignored
	static constexpr int kCurrentFormatVersion = 1;

	explicit SchemaCacheStore(const std::filesystem::path& dataDirectory);

	// Identifies a server and user, in lower case. A saved file is only used when its key is the same, so a connection
	// that was edited to point at another server does not show the old server's names.
	static std::string ServerKeyOf(std::string_view userName, std::string_view host, int port);

	// The saved names. Empty when there is no file, it is damaged, it has another format version, or it was saved for
	// another server or user.
	std::optional<SchemaSnapshot> Load(std::string_view connectionId, std::string_view serverKey) const;

	// False when the file could not be written
	bool Save(std::string_view connectionId, const SchemaSnapshot& snapshot);

	// Forgets the saved names of a connection (used when the connection is deleted)
	void Delete(std::string_view connectionId);

private:
	std::filesystem::path PathFor(std::string_view connectionId) const;

	std::filesystem::path fDirectory;
	std::mutex fWriteMutex;
};

} // namespace spyhop
