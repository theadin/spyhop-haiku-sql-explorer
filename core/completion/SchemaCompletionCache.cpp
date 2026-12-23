#include "core/completion/SchemaCompletionCache.h"

#include <exception>
#include <utility>

#include "core/store/SchemaCacheStore.h"

namespace spyhop {

SchemaCompletionCache::SchemaCompletionCache(SchemaMetadataSource& source, SchemaCacheStore* store, std::string connectionId,
	std::string serverKey)
	:
	fSource(source),
	fStore(store),
	fConnectionId(std::move(connectionId)),
	fServerKey(std::move(serverKey))
{
}


void
SchemaCompletionCache::SetLoadRequestHandler(LoadRequestHandler handler)
{
	fLoadRequestHandler = std::move(handler);
}


void
SchemaCompletionCache::SetChangeHandler(ChangeHandler handler)
{
	fChangeHandler = std::move(handler);
}


// ---- Any thread ----


std::vector<std::string>
SchemaCompletionCache::SchemaNames() const
{
	const std::lock_guard lock(fMutex);
	return fSchemaNames;
}


std::shared_ptr<const SchemaObjects>
SchemaCompletionCache::TryGetSchema(const std::string& schema) const
{
	const std::lock_guard lock(fMutex);
	const auto found = fSchemas.find(schema);
	return found == fSchemas.end() ? nullptr : found->second;
}


void
SchemaCompletionCache::RequestSchema(const std::string& schema)
{
	if (!fLoadRequestHandler)
		return;
	{
		const std::lock_guard lock(fMutex);
		if (fFresh.contains(schema) || fLoading.contains(schema) || !fRequested.insert(schema).second)
			return;
	}
	fLoadRequestHandler(schema);
}


void
SchemaCompletionCache::SetSchema(const std::string& schema, SchemaObjects objects)
{
	{
		const std::lock_guard lock(fMutex);
		fSchemas[schema] = std::make_shared<const SchemaObjects>(std::move(objects));
		fFresh.insert(schema);
	}
	MarkChanged();
}


void
SchemaCompletionCache::LoadFromDisk()
{
	if (fStore == nullptr)
		return;
	std::optional<SchemaSnapshot> snapshot = fStore->Load(fConnectionId, fServerKey);
	if (!snapshot)
		return;

	// Whatever the server has delivered meanwhile is newer and stays
	const std::lock_guard lock(fMutex);
	if (fSchemaNames.empty())
		fSchemaNames = std::move(snapshot->schemaNames);
	for (auto& [name, objects] : snapshot->schemas)
		fSchemas.try_emplace(name, std::make_shared<const SchemaObjects>(std::move(objects)));
}


void
SchemaCompletionCache::SaveNow()
{
	if (fStore == nullptr)
		return;
	const std::lock_guard saveLock(fSaveMutex);

	// Collect everything that is cached. Schemas that were not opened in this session stay in the file, and a schema whose
	// columns are still being read is left out (the next save has it).
	SchemaSnapshot snapshot;
	{
		const std::lock_guard lock(fMutex);
		if (!fHasUnsavedChanges)
			return;
		fHasUnsavedChanges = false;

		snapshot.formatVersion = SchemaCacheStore::kCurrentFormatVersion;
		snapshot.serverKey = fServerKey;
		snapshot.schemaNames = fSchemaNames;
		for (const auto& [name, objects] : fSchemas) {
			if (objects->isComplete)
				snapshot.schemas[name] = *objects;
		}
	}

	// A file that cannot be written only costs a slower start next time. The next save tries again.
	if (!fStore->Save(fConnectionId, snapshot)) {
		const std::lock_guard lock(fMutex);
		fHasUnsavedChanges = true;
	}
}


// ---- Metadata worker only ----


void
SchemaCompletionCache::LoadSchemaNames()
{
	std::vector<std::string> names;
	for (SchemaInfo& schema : fSource.GetSchemas())
		names.push_back(std::move(schema.name));

	{
		const std::lock_guard lock(fMutex);

		// Forget schemas that were dropped, so they also leave the file. An empty answer is not trusted, because it would
		// throw away everything.
		if (!names.empty()) {
			const NameSet existing(names.begin(), names.end());
			std::erase_if(fSchemas, [&](const auto& entry) { return !existing.contains(entry.first); });
			std::erase_if(fFresh, [&](const std::string& name) { return !existing.contains(name); });
		}
		fSchemaNames = std::move(names);
	}
	MarkChanged();
}


void
SchemaCompletionCache::LoadSchema(const std::string& schema)
{
	int generation = 0;
	{
		const std::lock_guard lock(fMutex);
		fRequested.erase(schema);
		if (fFresh.contains(schema) || !fLoading.insert(schema).second)
			return;
		generation = fGeneration;
	}

	std::shared_ptr<const SchemaObjects> firstCopy;
	bool isLoaded = false;
	try {
		// The table list is ready long before the columns, so it is published at once. Not when the schema already has data
		// (from the file): that data has columns, which this copy would take away.
		SchemaObjects objects;
		for (TableInfo& table : fSource.GetTables(schema)) {
			if (table.isView)
				objects.viewNames.insert(table.name);
			objects.tableNames.push_back(std::move(table.name));
		}
		objects.isComplete = false;
		{
			const std::lock_guard lock(fMutex);
			auto copy = std::make_shared<const SchemaObjects>(objects);
			if (fSchemas.try_emplace(schema, copy).second)
				firstCopy = std::move(copy);
		}

		for (TableColumnName& column : fSource.GetAllColumnNames(schema))
			objects.columnsByTable[column.tableName].push_back(std::move(column.columnName));
		objects.foreignKeys = LoadForeignKeys(schema);
		objects.isComplete = true;

		// The complete data replaces the first copy or the data from the file. From now on the schema is not loaded again,
		// unless a refresh came in meanwhile.
		const std::lock_guard lock(fMutex);
		fSchemas[schema] = std::make_shared<const SchemaObjects>(std::move(objects));
		if (generation == fGeneration)
			fFresh.insert(schema);
		isLoaded = true;
	} catch (const std::exception&) {
		// The copy with only the table names is removed again, if it is still the stored one, so the next request tries
		// again. Data that came from the file is kept.
		const std::lock_guard lock(fMutex);
		const auto stored = fSchemas.find(schema);
		if (firstCopy && stored != fSchemas.end() && stored->second == firstCopy)
			fSchemas.erase(stored);
	}

	{
		const std::lock_guard lock(fMutex);
		fLoading.erase(schema);
	}
	if (isLoaded)
		MarkChanged();
}


void
SchemaCompletionCache::Refresh(const std::optional<std::string>& schema)
{
	std::vector<std::string> toLoad;
	{
		// Whatever is loading right now may have read data from before the change
		const std::lock_guard lock(fMutex);
		fGeneration++;
		if (schema) {
			fFresh.erase(*schema);
			if (fSchemas.contains(*schema))
				toLoad.push_back(*schema);
		} else
			fFresh.clear();
	}

	// Everything: the names first, because that drops the schemas that no longer exist
	if (!schema) {
		LoadSchemaNames();
		const std::lock_guard lock(fMutex);
		for (const auto& entry : fSchemas)
			toLoad.push_back(entry.first);
	}

	for (const std::string& name : toLoad)
		RequestSchema(name);
}


// The foreign keys have their own guard: when that query fails, table and column names still work
std::vector<ForeignKeyLink>
SchemaCompletionCache::LoadForeignKeys(const std::string& schema)
{
	try {
		return fSource.GetForeignKeyLinks(schema);
	} catch (const std::exception&) {
		return {};
	}
}


void
SchemaCompletionCache::MarkChanged()
{
	if (fStore == nullptr)
		return;
	{
		const std::lock_guard lock(fMutex);
		fHasUnsavedChanges = true;
	}
	if (fChangeHandler)
		fChangeHandler();
}

} // namespace spyhop
