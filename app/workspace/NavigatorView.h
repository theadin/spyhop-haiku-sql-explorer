#pragma once

#include <GroupView.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/navigator/NavigatorTree.h"

class BTextControl;

namespace spyhop {

class ServerConnection;
class TaskQueue;
class TreeCanvas;

// The tree of schemas, tables and other objects at the left, with a filter box above it
class NavigatorView : public BGroupView {
public:
	NavigatorView(const std::shared_ptr<ServerConnection>& connection, const std::shared_ptr<TaskQueue>& tasks);

	// ---- What the owner reacts to ----

	// A double click or the Enter key on a table, view, routine, trigger or event
	std::function<void(const NavigatorNode& node)> onInvoked;

	// The right mouse button; null beside the entries
	std::function<void(const NavigatorNode* node, BPoint screenWhere)> onContextMenu;

	// ---- Commands ----

	// Reads the schemas from the server
	void Reload();

	NavigatorTree& Tree() { return fTree; }

	// Shows changes that were made through Tree()
	void UpdateRows();

	const NavigatorNode* Selected() const;
	void Select(const NavigatorNode* node);

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	friend class TreeCanvas;

	void Load(const NavigatorNode& node);

	const std::shared_ptr<ServerConnection> fConnection;
	const std::shared_ptr<TaskQueue> fTasks;
	NavigatorTree fTree;
	std::vector<NavigatorTree::Row> fRows;
	// Why the schemas could not be read
	std::string fError;

	BTextControl* fFilter;
	TreeCanvas* fCanvas;
};

} // namespace spyhop
