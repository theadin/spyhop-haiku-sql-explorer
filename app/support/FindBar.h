#pragma once

#include <GroupView.h>

#include <functional>
#include <string>

#include "core/text/TextSearch.h"

class BButton;
class BStringView;
class BTextControl;

namespace spyhop {

// The line in which the user types what to look for. It finds nothing itself: the results grid and the SQL editor do.
class FindBar : public BGroupView {
public:
	FindBar();

	// ---- What the owner reacts to; set them all ----

	std::function<void(const std::string& text)> onTextChanged;
	std::function<void(const TextSearch::Options& options)> onOptionsChanged;
	std::function<void(bool isForward)> onStep;

	// Escape or the Close button
	std::function<void()> onClose;

	// ---- Content; setting it calls nothing ----

	void Set(const std::string& text, const TextSearch::Options& options);
	void SetStatus(const std::string& text, bool isError);
	const std::string& Status() const { return fStatusText; }

	// Puts the caret into the text box, with all text selected
	void FocusText();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	std::string fText;
	std::string fStatusText;
	BTextControl* fTextBox;
	BButton* fCaseButton;
	BButton* fWordButton;
	BButton* fRegexButton;
	BButton* fPreviousButton;
	BButton* fNextButton;
	BButton* fCloseButton;
	BStringView* fStatus;
};

} // namespace spyhop
