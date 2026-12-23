#pragma once

#include <optional>
#include <string>
#include <vector>

#include "app/support/ModalWindow.h"
#include "core/store/SnippetLibrary.h"

class BTextControl;

namespace spyhop {

class SqlEditor;

// The name, the tag and the SQL of a snippet
class SnippetWindow : public ModalWindow {
public:
	// The snippet with the changes, or empty when the user cancelled. The tags are offered for the tag box.
	static std::optional<Snippet> Edit(BWindow* owner, const std::string& title, const Snippet& snippet,
		const std::vector<std::string>& tags);

	void MessageReceived(BMessage* message) override;

private:
	SnippetWindow(const std::string& title, const Snippet& snippet, const std::vector<std::string>& tags);

	void Accept();

	Snippet fSnippet;
	BTextControl* fName;
	BTextControl* fTag;
	SqlEditor* fContent;
};

} // namespace spyhop
