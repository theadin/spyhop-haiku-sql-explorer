#pragma once

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/model/Metadata.h"
#include "core/text/Ascii.h"

namespace spyhop {

class SchemaCacheStore;


// The server queries the cache needs. MetadataService is the real source; the tests use a fake. Every function throws an
// exception derived from std::exception when the server cannot answer.
class SchemaMetadataSource {
public:
	virtual ~SchemaMetadataSource() = default;

	virtual std::vector<SchemaInfo> GetSchemas() = 0;
	virtual std::vector<TableInfo> GetTables(const std::string& schema) = 0;
	virtual std::vector<TableColumnName> GetAllColumnNames(const std::string& schema) = 0;
	virtual std::vector<ForeignKeyLink> GetForeignKeyLinks(const std::string& schema) = 0;
};


// Copy of the schema, table and column names in memory, so the editor never waits for the server while the user types.
//
// Threads: the functions that ask the server (LoadSchemaNames, LoadSchema, Refresh) block, so they are called on the
// metadata worker's thread only. Everything else is quick and can be called from any thread. When autocomplete needs a
// schema that is not loaded, RequestSchema calls the load request handler, which passes the name to the worker.
//
// With a SchemaCacheStore the names are also kept in a file. LoadFromDisk fills the cache from it when a connection is
// opened, and those names are used until the server's answer replaces them. After a change the change handler is called;
// the app then waits a moment, so a burst of loads is written once, and calls SaveNow.
class SchemaCompletionCache {
public:
	using LoadRequestHandler = std::function<void(const std::string& schema)>;
	using ChangeHandler = std::function<void()>;

	// The store may be null for no file. A file that was saved with another server key is ignored.
	explicit SchemaCompletionCache(SchemaMetadataSource& source, SchemaCacheStore* store = nullptr,
		std::string connectionId = "", std::string serverKey = "");

	// Set both before the cache is used by more than one thread
	void SetLoadRequestHandler(LoadRequestHandler handler);
	void SetChangeHandler(ChangeHandler handler);

	// ---- Any thread ----

	std::vector<std::string> SchemaNames() const;

	// The cached objects of a schema, or null when it is not loaded yet
	std::shared_ptr<const SchemaObjects> TryGetSchema(const std::string& schema) const;

	// Asks for a schema to be loaded in the background. Does nothing when it was already loaded from the server, is being
	// loaded or was already asked for, so it can be called on every key press.
	void RequestSchema(const std::string& schema);

	// Puts ready-made objects into the cache (used by tests, so no server is needed)
	void SetSchema(const std::string& schema, SchemaObjects objects);

	// Fills the cache from this connection's file. It only adds what is missing and never replaces newer data.
	void LoadFromDisk();

	// Writes the file now if something changed since it was last written
	void SaveNow();

	// ---- Metadata worker only ----

	// Loads the list of schema names. Schemas that no longer exist on the server leave the cache. Throws when the server
	// cannot answer.
	void LoadSchemaNames();

	// Loads a schema unless it was already loaded from the server. Names from the file do not count as loaded. A failure
	// is not reported: it only means fewer suggestions, and the next request tries again.
	void LoadSchema(const std::string& schema);

	// Asks the server again, after something was created, changed or dropped. The old data stays usable meanwhile.
	// With a schema: that one is requested again, if it is cached. Without: the names are read, and every cached schema is
	// requested again. Throws when the names cannot be read.
	void Refresh(const std::optional<std::string>& schema = std::nullopt);

private:
	using NameSet = std::set<std::string, Ascii::LessIgnoreCase>;
	using SchemaMap = std::map<std::string, std::shared_ptr<const SchemaObjects>, Ascii::LessIgnoreCase>;

	std::vector<ForeignKeyLink> LoadForeignKeys(const std::string& schema);
	void MarkChanged();

	SchemaMetadataSource& fSource;
	SchemaCacheStore* fStore;
	const std::string fConnectionId;
	const std::string fServerKey;
	LoadRequestHandler fLoadRequestHandler;
	ChangeHandler fChangeHandler;

	// Guards the fields below. It is never held while the server is asked, a file is written or a handler is called.
	mutable std::mutex fMutex;
	std::vector<std::string> fSchemaNames;
	SchemaMap fSchemas;

	// Schemas that were asked for but whose load has not started, and schemas that are being loaded
	NameSet fRequested;
	NameSet fLoading;

	// Schemas whose data came from the server in this session, not from the file
	NameSet fFresh;

	// Counts the refreshes. A load that started before a refresh may have read data from before a change, so its result is
	// used but not trusted.
	int fGeneration = 0;
	bool fHasUnsavedChanges = false;

	// Held while the file is written, so two saves cannot write out of order
	std::mutex fSaveMutex;
};

} // namespace spyhop
