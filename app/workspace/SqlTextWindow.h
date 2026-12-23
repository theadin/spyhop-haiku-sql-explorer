#pragma once

#include <Window.h>

#include <functional>
#include <string>

#include "app/support/ModalWindow.h"

namespace spyhop {

// Shows SQL that the app wants to run, and runs nothing itself. Everything the app changes on a server goes through this
// window first.
class ReviewWindow : public ModalWindow {
public:
	// True when the user pressed the button with the action. shownSql must have no passwords in it.
	static bool Confirm(BWindow* owner, const std::string& title, const std::string& explanation,
		const std::string& shownSql, const std::string& action);

	// For the tests: answers instead of showing the window. Null shows it again.
	using Responder = std::function<bool(const std::string& title, const std::string& shownSql)>;
	static void SetResponder(Responder responder);

	void MessageReceived(BMessage* message) override;

private:
	ReviewWindow(const std::string& title, const std::string& explanation, const std::string& shownSql,
		const std::string& action);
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
