#include "app/support/Question.h"

#include <Alert.h>

#include <algorithm>

namespace spyhop::Question {

namespace {

Responder gResponder;


int
Show(const std::string& title, const std::string& text, const std::vector<std::string>& buttons, alert_type type)
{
	if (gResponder)
		return gResponder(title, text, buttons);

	// The alert deletes itself. Escape presses the first button, which is the one that changes nothing.
	BAlert* alert = new BAlert(title.c_str(), text.c_str(), buttons[0].c_str(),
		buttons.size() > 1 ? buttons[1].c_str() : nullptr, buttons.size() > 2 ? buttons[2].c_str() : nullptr,
		B_WIDTH_AS_USUAL, type);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->SetShortcut(0, B_ESCAPE);
	return std::max<int>(alert->Go(), 0);
}

} // namespace


void
Inform(const std::string& title, const std::string& text)
{
	Show(title, text, { "OK" }, B_INFO_ALERT);
}


void
Warn(const std::string& title, const std::string& text)
{
	Show(title, text, { "OK" }, B_WARNING_ALERT);
}


int
Ask(const std::string& title, const std::string& text, const std::vector<std::string>& buttons)
{
	return Show(title, text, buttons, B_IDEA_ALERT);
}


bool
Confirm(const std::string& title, const std::string& text, const std::string& action)
{
	return Show(title, text, { "Cancel", action }, B_WARNING_ALERT) == 1;
}


void
SetResponder(Responder responder)
{
	gResponder = std::move(responder);
}

} // namespace spyhop::Question
