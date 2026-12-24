#pragma once

#include <functional>
#include <string>

namespace spyhop {

// What every tab of a workspace can do, beside being a view: the SQL tabs, the table designer and the administration pages
class WorkspaceDocument {
public:
	virtual ~WorkspaceDocument() = default;

	virtual std::string Title() const = 0;
	virtual std::string ToolTipText() const = 0;

	// Something was filled in that did not go to the server yet. SQL tabs answer in more detail.
	virtual bool HasUnappliedChanges() const { return false; }

	// What would be stopped by closing the connection, or empty: "the import that is running will be stopped"
	virtual std::string RunningWork() const { return ""; }

	// Asks what to do with work that is not saved. The function is called when the tab can be closed, which can be later.
	virtual void AskToClose(std::function<void()> close) = 0;
};

} // namespace spyhop
