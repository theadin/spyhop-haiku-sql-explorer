#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/model/Metadata.h"
#include "core/model/NameFilter.h"

namespace spyhop {

// One entry of the schema tree
struct NavigatorNode {
	enum class Kind {
		Schema,
		TablesFolder,
		ViewsFolder,
		ProceduresFolder,
		FunctionsFolder,
		TriggersFolder,
		EventsFolder,
		Table,
		View,
		Procedure,
		Function,
		Trigger,
		Event,
		Column
	};

	enum class State {
		NotLoaded,
		Loading,
		Loaded,
		Failed
	};

	// Never used again, so an answer that comes too late cannot reach another node
	uint64_t id = 0;
	Kind kind = Kind::Schema;
	std::string name;
	// The schema it belongs to
	std::string schema;
	// Shown dimmed behind the name: a column's type, a table's engine
	std::string detail;
	bool isPrimaryKey = false;

	NavigatorNode* parent = nullptr;
	std::vector<std::unique_ptr<NavigatorNode>> children;
	State state = State::NotLoaded;
	// Why the children could not be read
	std::string error;
	bool isExpanded = false;
	// How a folder was before the filter opened it; empty when the filter did not touch it
	std::optional<bool> wasExpandedBeforeFilter;

	bool IsFolder() const { return kind >= Kind::TablesFolder && kind <= Kind::EventsFolder; }

	// A table, view, routine, trigger or event: what the filter compares with
	bool IsObject() const { return kind >= Kind::Table && kind <= Kind::Event; }

	bool CanExpand() const { return kind <= Kind::EventsFolder || kind == Kind::Table || kind == Kind::View; }
};


// The tree of schemas, folders, objects and columns next to the SQL tabs. Children are read when a node is opened for the
// first time, so a server with thousands of tables opens quickly. It knows nothing about the screen or the server: the
// owner loads what the load handler asks for and gives the answer back.
class NavigatorTree {
public:
	using Kind = NavigatorNode::Kind;

	// What is known about a child when it is loaded
	struct Child {
		Kind kind;
		std::string name;
		std::string detail;
		bool isPrimaryKey = false;
	};

	// A line of the tree on the screen
	struct Row {
		// Null for a message ("Loading…" or an error)
		NavigatorNode* node = nullptr;
		int level = 0;
		std::string text;
		// Shown dimmed behind the text: a detail, a folder's number of items, or a schema's number of matches
		std::string detail;
		bool isError = false;
		// The schema of the active SQL tab
		bool isBold = false;
	};

	// Asks for the children of a folder, table or view. The answer goes to SetChildren or SetFailed with the node's id.
	using LoadHandler = std::function<void(const NavigatorNode& node)>;
	explicit NavigatorTree(LoadHandler load);

	// Replaces the whole tree. Schemas that were open are opened again.
	void SetSchemas(const std::vector<SchemaInfo>& schemas);

	void SetChildren(uint64_t id, const std::vector<Child>& children);
	void SetFailed(uint64_t id, const std::string& error);

	void SetExpanded(NavigatorNode& node, bool isExpanded);

	// Reads the content of a node again. A schema reads all of its open folders again.
	void Reload(NavigatorNode& node);

	// The same for one folder of a schema, after something was created or dropped. Does nothing when it was never opened.
	void ReloadFolder(const std::string& schema, Kind folder);

	// Hides the objects whose name does not match. The folders of every opened schema are read and opened for it; clearing
	// the filter closes them again.
	void SetFilter(const NameFilter& filter);
	const NameFilter& Filter() const { return fFilter; }

	void SetActiveSchema(const std::optional<std::string>& schema);

	// The lines to show, from top to bottom
	std::vector<Row> Rows() const;

	NavigatorNode* Find(uint64_t id) const;

private:
	NavigatorNode* Add(NavigatorNode* parent, Kind kind, const std::string& name, const std::string& schema);
	void Load(NavigatorNode& node);
	void RemoveChildren(NavigatorNode& node);
	void Forget(const NavigatorNode& node);
	void OpenForFilter(NavigatorNode& folder);
	bool IsShown(const NavigatorNode& node) const;
	int CountMatches(const NavigatorNode& folder) const;
	std::string DetailOf(const NavigatorNode& node) const;
	void AddRows(const NavigatorNode& node, int level, std::vector<Row>& rows) const;

	const LoadHandler fLoad;
	std::vector<std::unique_ptr<NavigatorNode>> fSchemas;
	std::map<uint64_t, NavigatorNode*> fNodes;
	uint64_t fLastId = 0;
	NameFilter fFilter;
	std::optional<std::string> fActiveSchema;
};

} // namespace spyhop
