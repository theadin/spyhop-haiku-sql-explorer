#pragma once

#include <GroupView.h>
#include <MessageRunner.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/connection/ServerConnection.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/WorkspaceDocument.h"
#include "core/admin/AdminSql.h"

class BButton;
class BCheckBox;
class BMenuField;
class BPopUpMenu;
class BStringView;

namespace spyhop {

class LoadingPanel;

// What the administration pages have in common: a bar with a Refresh button, reading from the server, a line for errors,
// and changes that the user reviews first
class AdminPage : public BGroupView, public WorkspaceDocument {
public:
	// Something was run, for the Output tab. Passwords are hidden in it.
	std::function<void(const OutputView::Entry& entry)> onOutput;

	// Reads the page again. While an answer is on its way, this happens after it.
	void Reload();

	// True while the server is asked
	bool IsBusy() const { return fPendingCount > 0; }

	// Covers the content until everything was read once. After that the page is read again without covering it.
	LoadingPanel* Loading() const { return fLoading; }

	// The error of the last question, or empty
	const std::string& Error() const { return fError; }

	std::string Title() const override { return fTitle; }
	std::string ToolTipText() const override { return fTitle; }
	void AskToClose(std::function<void()> close) override { close(); }

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

protected:
	enum class Refresh {
		// Only with the button
		OnRequest,
		// Also by itself, at a rate the user can choose
		Automatic
	};

	AdminPage(const std::string& title, const std::shared_ptr<ServerConnection>& connection, Refresh refresh);

	// Asks the server for the content
	virtual void Load() = 0;

	// What is said meanwhile, the first time
	virtual std::string LoadingText() const { return "Loading…"; }

	// Asks the server. The page is only told when there is an answer; an error is shown in the line at the bottom.
	template<typename Answer>
	void
	Ask(std::function<Answer(QuerySource& source)> question, std::function<void(Answer)> done)
	{
		fPendingCount++;
		fConnection->Ask<Answer>(fTasks,
			[connection = fConnection, question = std::move(question)](MetadataService&) { return question(connection->Source()); },
			[this, done = std::move(done)](Answer answer) {
				ShowError("");
				done(std::move(answer));
				Answered();
			},
			[this](const std::string& error) {
				ShowError(error);
				Answered();
			});
	}

	// Shows statements, and runs them when the user agrees. The function is called afterwards, also when a statement failed
	// and the user was told; it gets false when nothing was changed.
	void ReviewAndRun(const std::string& title, const std::string& explanation, const std::vector<AdminStatement>& statements,
		const std::string& action, std::function<void(bool isChanged)> done);

	void Log(const std::string& shownSql, const std::optional<std::string>& error, bigtime_t start);
	void ShowError(const std::string& error);

	// The controls of the page go at the left of the bar, and its content goes in the middle
	BGroupView* Bar() const { return fBar; }
	BGroupView* Content() const { return fContent; }
	const std::shared_ptr<ServerConnection>& Connection() const { return fConnection; }
	const std::shared_ptr<TaskQueue>& Tasks() const { return fTasks; }

private:
	void Answered();
	void StartTimer();

	const std::string fTitle;
	const std::shared_ptr<ServerConnection> fConnection;
	std::shared_ptr<TaskQueue> fTasks;
	int fPendingCount = 0;
	bool fMustReload = false;
	std::string fError;

	int fRefreshSeconds;
	std::unique_ptr<BMessageRunner> fTimer;

	BGroupView* fBar;
	BGroupView* fContent;
	LoadingPanel* fLoading;
	BStringView* fErrorView;
	BButton* fRefreshButton;

	// Null on a page without automatic refresh
	BCheckBox* fAutoRefresh = nullptr;
	BPopUpMenu* fRateMenu = nullptr;
};


enum class AdminPageKind {
	Status,
	Processes,
	Users,
	Variables,
	Export,
	Import
};

AdminPage* CreateAdminPage(AdminPageKind kind, const std::shared_ptr<ServerConnection>& connection);
std::string TitleOf(AdminPageKind kind);

} // namespace spyhop
