#include "core/navigator/NavigatorTree.h"

#include <algorithm>
#include <set>

#include "core/text/Ascii.h"

namespace spyhop {

NavigatorTree::NavigatorTree(LoadHandler load)
	:
	fLoad(std::move(load))
{
}


void
NavigatorTree::SetSchemas(const std::vector<SchemaInfo>& schemas)
{
	// Remember what was open
	std::set<std::string> openSchemas;
	for (const auto& schema : fSchemas) {
		if (schema->isExpanded)
			openSchemas.insert(schema->name);
	}

	fSchemas.clear();
	fNodes.clear();
	for (const SchemaInfo& schema : schemas) {
		NavigatorNode* node = Add(nullptr, Kind::Schema, schema.name, schema.name);
		if (schema.IsSystem())
			node->detail = "system";
		if (openSchemas.contains(schema.name))
			SetExpanded(*node, true);
	}
}


void
NavigatorTree::SetChildren(uint64_t id, const std::vector<Child>& children)
{
	NavigatorNode* node = Find(id);
	if (node == nullptr)
		return;
	RemoveChildren(*node);
	node->state = NavigatorNode::State::Loaded;
	node->error.clear();
	for (const Child& child : children) {
		NavigatorNode* added = Add(node, child.kind, child.name, node->schema);
		added->detail = child.detail;
		added->isPrimaryKey = child.isPrimaryKey;
	}
}


void
NavigatorTree::SetFailed(uint64_t id, const std::string& error)
{
	if (NavigatorNode* node = Find(id)) {
		RemoveChildren(*node);
		node->state = NavigatorNode::State::Failed;
		node->error = error;
	}
}


void
NavigatorTree::SetExpanded(NavigatorNode& node, bool isExpanded)
{
	if (!node.CanExpand())
		return;
	node.isExpanded = isExpanded;

	// Opening it again is also the way to try again after an error
	if (isExpanded && (node.state == NavigatorNode::State::NotLoaded || node.state == NavigatorNode::State::Failed))
		Load(node);
}


void
NavigatorTree::Reload(NavigatorNode& node)
{
	// The folders of a schema are always the same, only their content changes
	if (node.kind == Kind::Schema) {
		for (const auto& folder : node.children)
			Reload(*folder);
		return;
	}

	if (node.state == NavigatorNode::State::NotLoaded)
		return;
	RemoveChildren(node);
	node.state = NavigatorNode::State::NotLoaded;
	if (node.isExpanded || (fFilter.IsActive() && node.IsFolder()))
		Load(node);
}


void
NavigatorTree::ReloadFolder(const std::string& schema, Kind folder)
{
	for (const auto& schemaNode : fSchemas) {
		if (!Ascii::EqualsIgnoreCase(schemaNode->name, schema))
			continue;
		for (const auto& child : schemaNode->children) {
			if (child->kind == folder)
				Reload(*child);
		}
	}
}


void
NavigatorTree::SetFilter(const NameFilter& filter)
{
	fFilter = filter;
	for (const auto& schema : fSchemas) {
		for (const auto& folder : schema->children) {
			if (filter.IsActive()) {
				OpenForFilter(*folder);
			} else if (folder->wasExpandedBeforeFilter) {
				folder->isExpanded = *folder->wasExpandedBeforeFilter;
				folder->wasExpandedBeforeFilter.reset();
			}
		}
	}
}


void
NavigatorTree::SetActiveSchema(const std::optional<std::string>& schema)
{
	fActiveSchema = schema;
}


std::vector<NavigatorTree::Row>
NavigatorTree::Rows() const
{
	std::vector<Row> rows;
	for (const auto& schema : fSchemas)
		AddRows(*schema, 0, rows);
	return rows;
}


NavigatorNode*
NavigatorTree::Find(uint64_t id) const
{
	const auto found = fNodes.find(id);
	return found != fNodes.end() ? found->second : nullptr;
}


NavigatorNode*
NavigatorTree::Add(NavigatorNode* parent, Kind kind, const std::string& name, const std::string& schema)
{
	auto node = std::make_unique<NavigatorNode>();
	NavigatorNode* added = node.get();
	added->id = ++fLastId;
	added->kind = kind;
	added->name = name;
	added->schema = schema;
	added->parent = parent;
	fNodes[added->id] = added;
	(parent != nullptr ? parent->children : fSchemas).push_back(std::move(node));
	return added;
}


void
NavigatorTree::Load(NavigatorNode& node)
{
	if (node.kind != Kind::Schema) {
		node.state = NavigatorNode::State::Loading;
		fLoad(node);
		return;
	}

	// The folders of a schema need no question to the server
	static constexpr std::pair<Kind, const char*> kFolders[] = {
		{ Kind::TablesFolder, "Tables" }, { Kind::ViewsFolder, "Views" }, { Kind::ProceduresFolder, "Stored procedures" },
		{ Kind::FunctionsFolder, "Functions" }, { Kind::TriggersFolder, "Triggers" }, { Kind::EventsFolder, "Events" }
	};
	node.state = NavigatorNode::State::Loaded;
	for (const auto& [kind, name] : kFolders) {
		NavigatorNode* folder = Add(&node, kind, name, node.name);
		if (fFilter.IsActive())
			OpenForFilter(*folder);
	}
}


void
NavigatorTree::RemoveChildren(NavigatorNode& node)
{
	for (const auto& child : node.children)
		Forget(*child);
	node.children.clear();
}


void
NavigatorTree::Forget(const NavigatorNode& node)
{
	fNodes.erase(node.id);
	for (const auto& child : node.children)
		Forget(*child);
}


void
NavigatorTree::OpenForFilter(NavigatorNode& folder)
{
	// Only once for each filter, so a folder the user closes stays closed while they go on typing
	if (!folder.wasExpandedBeforeFilter) {
		folder.wasExpandedBeforeFilter = folder.isExpanded;
		folder.isExpanded = true;
	}
	if (folder.state == NavigatorNode::State::NotLoaded || folder.state == NavigatorNode::State::Failed)
		Load(folder);
}


bool
NavigatorTree::IsShown(const NavigatorNode& node) const
{
	if (!fFilter.IsActive())
		return true;
	if (node.IsObject())
		return fFilter.Matches(node.name);

	// A folder without a match is hidden, but never an error
	return !node.IsFolder() || node.state == NavigatorNode::State::Failed || CountMatches(node) > 0;
}


int
NavigatorTree::CountMatches(const NavigatorNode& folder) const
{
	return static_cast<int>(std::count_if(folder.children.begin(), folder.children.end(),
		[this](const auto& child) { return fFilter.Matches(child->name); }));
}


std::string
NavigatorTree::DetailOf(const NavigatorNode& node) const
{
	// The number of items in a folder, once it is known
	if (node.IsFolder()) {
		return node.state == NavigatorNode::State::Loaded
			? NameFilter::DescribeItemCount(CountMatches(node), static_cast<int>(node.children.size())) : std::string();
	}

	// The number of matches in a schema, once all of its folders are read
	if (node.kind == Kind::Schema && fFilter.IsActive() && node.state == NavigatorNode::State::Loaded) {
		int matches = 0;
		for (const auto& folder : node.children) {
			if (folder->state == NavigatorNode::State::NotLoaded || folder->state == NavigatorNode::State::Loading)
				return "searching…";
			matches += CountMatches(*folder);
		}
		return NameFilter::DescribeMatchCount(matches);
	}
	return node.detail;
}


void
NavigatorTree::AddRows(const NavigatorNode& node, int level, std::vector<Row>& rows) const
{
	if (!IsShown(node))
		return;

	Row row;
	row.node = Find(node.id);
	row.level = level;
	row.text = node.name;
	row.detail = DetailOf(node);
	row.isBold = node.kind == Kind::Schema && fActiveSchema && Ascii::EqualsIgnoreCase(node.name, *fActiveSchema);
	rows.push_back(std::move(row));
	if (!node.isExpanded)
		return;

	// A message in place of the children that are not there
	if (node.state == NavigatorNode::State::Loading)
		rows.push_back({ nullptr, level + 1, "Loading…", "", false, false });
	else if (node.state == NavigatorNode::State::Failed)
		rows.push_back({ nullptr, level + 1, node.error, "", true, false });
	for (const auto& child : node.children)
		AddRows(*child, level + 1, rows);
}

} // namespace spyhop
