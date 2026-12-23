#pragma once

#include <Entry.h>
#include <ScintillaView.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/completion/SqlCompletion.h"
#include "core/text/TextSearch.h"

namespace spyhop {

// The text editor for SQL: colours, line numbers, autocomplete and commenting. All offsets are byte offsets in UTF-8 text,
// the same as in the core. It must be used on the window's thread, like every view.
class SqlEditor : public BScintillaView {
public:
	explicit SqlEditor(const char* name, bool isReadOnly = false);
	~SqlEditor() override;

	// ---- What the owner reacts to; all are optional ----

	// The text was changed by the user or by one of the functions below, but not by SetSql
	std::function<void()> onModified;

	std::function<void(const std::vector<entry_ref>& files)> onFilesDropped;

	// ---- Text ----

	std::string Text();
	size_t Caret();
	size_t SelectionStart();
	size_t SelectionEnd();

	// Replaces everything and forgets what could be undone
	void SetSql(const std::string& text);

	// Can be undone. The caret goes behind the new text.
	void InsertAtCaret(const std::string& text);

	// Adds a statement at the end, on a line of its own, and selects it
	void AppendStatement(const std::string& sql);

	void Select(size_t start, size_t end);

	// ---- Commands ----

	// Comments the selected lines, or removes the comment when all of them have one
	void ToggleComment();

	// Copies the selection behind itself, or the line below itself when nothing is selected
	void DuplicateLine();

	void SetFontSize(double size);

	// Marks the statement that is running
	void Highlight(size_t start, size_t length);
	void ClearHighlight();

	// Marks what the find bar found, and selects the current one unless it is null
	void ShowMatches(const std::vector<TextSearch::Match>& matches, const TextSearch::Match* current);

	// ---- Autocomplete ----

	// Without a source nothing is suggested
	void SetCompletionSource(std::unique_ptr<SqlCompletionSource> source);

	// Opens the list on demand, whatever was typed
	void ShowCompletions();

	bool IsCompletionShown();

	// What the open list shows, from top to bottom
	const std::vector<CompletionItem>& ShownCompletions() const { return fShownItems; }

	// Inserts an entry of the open list
	void AcceptCompletion(size_t index);

	void AllAttached() override;
	void MessageReceived(BMessage* message) override;
	void NotificationReceived(SCNotification* notification) override;

private:
	class InputFilter;

	void SetColours();
	void CharacterAdded(int character);
	bool ShowGeneral(bool isOnDemand);
	bool ShowJoin();
	void ShowNamesAfterKeyword();
	void OpenList(const CompletionResult& result);
	void DropAt(BPoint where, const std::string& text);

	double fFontSize = 11;
	bool fIsSettingText = false;

	std::unique_ptr<SqlCompletionSource> fCompletion;
	std::vector<CompletionItem> fShownItems;
	size_t fCompletionStart = 0;
	CompletionResult::Kind fCompletionKind = CompletionResult::Kind::General;
	bool fWasOpenedOnDemand = false;
};

} // namespace spyhop
