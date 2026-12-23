#pragma once

#include <Window.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "app/support/ModalWindow.h"

namespace spyhop {

// Shows SQL that the app wants to run, and runs nothing itself. Everything the app changes on a server goes through this
// window first.
class ReviewWindow : public ModalWindow {
public:
	// True when the user pressed the button with the action. shownSql must have no passwords in it.
	static bool Confirm(BWindow* owner, const std::string& title, const std::string& explanation,
		const std::string& shownSql, const std::string& action);

	// The same, but the user may change the script. Gives the script to run, or nothing.
	static std::optional<std::string> Edit(BWindow* owner, const std::string& title, const std::string& explanation,
		const std::string& sql, const std::string& action);

	// Shows SQL with several buttons and gives the number of the pressed one, from the left. The first one is for closing.
	static int Choose(BWindow* owner, const std::string& title, const std::string& explanation,
		const std::string& shownSql, const std::vector<std::string>& buttons);

	// For the tests: gives the number of the button instead of showing the window, and may change the script. Null shows
	// the window again.
	using Responder = std::function<int(const std::string& title, std::string& sql)>;
	static void SetResponder(Responder responder);

	void MessageReceived(BMessage* message) override;

private:
	ReviewWindow(const std::string& title, const std::string& explanation, const std::string& shownSql,
		const std::vector<std::string>& buttons, bool isEditable);

	static int Present(BWindow* owner, const std::string& title, const std::string& explanation, std::string& sql,
		const std::vector<std::string>& buttons, bool isEditable);

	int fAnswer = 0;
};


// Shows a CREATE statement, which can be selected and copied. The user closes it when they like.
class SqlTextWindow : public BWindow {
public:
	SqlTextWindow(BWindow* owner, const std::string& title, const std::string& sql);

	void MessageReceived(BMessage* message) override;

private:
	const std::string fSql;
};

} // namespace spyhop
