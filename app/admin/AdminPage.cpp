#include "app/admin/AdminPage.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <Window.h>

#include <algorithm>

#include "app/AppServices.h"
#include "app/admin/ProcessesPage.h"
#include "app/admin/StatusPage.h"
#include "app/admin/UsersPage.h"
#include "app/admin/VariablesPage.h"
#include "app/dump/ExportPage.h"
#include "app/dump/ImportPage.h"
#include "app/support/Colours.h"
#include "app/support/LoadingPanel.h"
#include "app/support/Question.h"
#include "app/support/ViewTools.h"
#include "app/workspace/SqlTextWindow.h"
#include "core/admin/StatusHistory.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageRefresh = 'aref';
constexpr uint32 kMessageTick = 'atck';
constexpr uint32 kMessageTimerChanged = 'atch';

} // namespace


AdminPage::AdminPage(const std::string& title, const std::shared_ptr<ServerConnection>& connection, Refresh refresh)
	:
	BGroupView(title.c_str(), B_VERTICAL, 4),
	fTitle(title),
	fConnection(connection),
	fRefreshSeconds(AppServices::Get().settings.refreshSeconds),
	fBar(new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING)),
	fContent(new BGroupView(B_VERTICAL, 6)),
	fLoading(new LoadingPanel(fContent)),
	fErrorView(new BStringView("error", "")),
	fRefreshButton(new BButton("refresh", "Refresh", new BMessage(kMessageRefresh)))
{
	fErrorView->SetTruncation(B_TRUNCATE_END);
	fErrorView->SetExplicitMinSize(BSize(20, B_SIZE_UNSET));
	fErrorView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fErrorView->SetHighColor(Colours::Error());

	// The automatic refresh has a place of its own at the right, before the button
	BGroupView* automatic = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
		.SetInsets(6)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(fBar, 10)
			.AddGlue(0.1f)
			.Add(automatic, 0)
			.Add(fRefreshButton)
		.End()
		.Add(fLoading, 10)
		.Add(fErrorView);
	SetShown(fErrorView, false);

	// The rate
	if (refresh == Refresh::Automatic) {
		fAutoRefresh = new BCheckBox("auto refresh", "Auto-refresh every", new BMessage(kMessageTimerChanged));
		fAutoRefresh->SetValue(B_CONTROL_ON);
		fRateMenu = new BPopUpMenu("");
		for (const int seconds : RefreshInterval::Choices(fRefreshSeconds)) {
			BMessage* message = new BMessage(kMessageTimerChanged);
			message->AddInt32("seconds", seconds);
			BMenuItem* item = new BMenuItem((std::to_string(seconds) + " s").c_str(), message);
			item->SetMarked(seconds == fRefreshSeconds);
			fRateMenu->AddItem(item);
		}
		BMenuField* rate = new BMenuField("rate", nullptr, fRateMenu);
		rate->SetToolTip("For this tab only");
		rate->SetExplicitMaxSize(rate->PreferredSize());
		automatic->AddChild(fAutoRefresh);
		automatic->AddChild(rate);
	}
}


void
AdminPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fTasks != nullptr)
		return;
	fTasks = std::make_shared<TaskQueue>(BMessenger(this));
	fRefreshButton->SetTarget(this);
	if (fAutoRefresh != nullptr) {
		fAutoRefresh->SetTarget(this);
		fRateMenu->SetTargetForItems(this);
		StartTimer();
	}
	fLoading->Begin(LoadingText());
	Load();
}


void
AdminPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case TaskQueue::kMessageRunTasks:
			fTasks->RunAll();
			break;
		case kMessageRefresh:
			Reload();
			break;
		case kMessageTick:
			// A slow server is not asked again before it has answered
			if (!IsBusy())
				Load();
			break;
		case kMessageTimerChanged:
			message->FindInt32("seconds", &fRefreshSeconds);
			StartTimer();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
AdminPage::StartTimer()
{
	fTimer.reset();
	if (fAutoRefresh->Value() != B_CONTROL_ON)
		return;
	const BMessage tick(kMessageTick);
	fTimer = std::make_unique<BMessageRunner>(BMessenger(this), &tick, fRefreshSeconds * 1000000LL);
}


void
AdminPage::Reload()
{
	if (IsBusy())
		fMustReload = true;
	else
		Load();
}


void
AdminPage::Answered()
{
	fPendingCount--;
	if (IsBusy())
		return;
	fLoading->End();
	if (!fMustReload)
		return;
	fMustReload = false;
	Load();
}


void
AdminPage::ShowError(const std::string& error)
{
	if (error == fError)
		return;
	fError = error;
	fErrorView->SetText(OneLine(error, 1000).c_str());
	fErrorView->SetToolTip(error.c_str());
	SetShown(fErrorView, !error.empty());
}


void
AdminPage::Log(const std::string& shownSql, const std::optional<std::string>& error, bigtime_t start)
{
	if (onOutput)
		onOutput({ shownSql, error.value_or("Done."), Seconds((system_time() - start) / 1000000.0), error.has_value() });
}


void
AdminPage::ReviewAndRun(const std::string& title, const std::string& explanation,
	const std::vector<AdminStatement>& statements, const std::string& action, std::function<void(bool)> done)
{
	std::string shown;
	std::vector<std::string> toRun = { AdminSql::kUseBackslashes };
	for (const AdminStatement& statement : statements) {
		shown += (shown.empty() ? "" : "\n") + statement.shownSql + ";";
		toRun.push_back(statement.sql);
	}
	if (!ReviewWindow::Confirm(Window(), title, explanation, shown, action))
		return;

	fPendingCount++;
	fConnection->RunChanges(fTasks, toRun, [this, title, statements, done = std::move(done), start = system_time()](size_t count,
			const std::optional<std::string>& error) {
		// The first statement is not one of the user's
		const size_t doneCount = count > 0 ? count - 1 : 0;
		for (size_t i = 0; i < doneCount; i++)
			Log(statements[i].shownSql, std::nullopt, start);
		if (error) {
			Log(statements[std::min(doneCount, statements.size() - 1)].shownSql, error, start);
			Question::Warn(title, *error + (doneCount == 0 ? "" : "\n\n" + std::to_string(doneCount) + " of "
				+ std::to_string(statements.size()) + " statements had been run."));
		}
		done(doneCount > 0);
		Answered();
	});
}


// #pragma mark - The kinds of pages


std::string
TitleOf(AdminPageKind kind)
{
	switch (kind) {
		case AdminPageKind::Status: return "Server status";
		case AdminPageKind::Processes: return "Client connections";
		case AdminPageKind::Users: return "Users and privileges";
		case AdminPageKind::Variables: return "System variables";
		case AdminPageKind::Export: return "Data export";
		case AdminPageKind::Import: return "Data import";
	}
	return "";
}


AdminPage*
CreateAdminPage(AdminPageKind kind, const std::shared_ptr<ServerConnection>& connection)
{
	switch (kind) {
		case AdminPageKind::Status: return new StatusPage(connection);
		case AdminPageKind::Processes: return new ProcessesPage(connection);
		case AdminPageKind::Users: return new UsersPage(connection);
		case AdminPageKind::Variables: return new VariablesPage(connection);
		case AdminPageKind::Export: return new ExportPage(connection);
		case AdminPageKind::Import: return new ImportPage(connection);
	}
	return nullptr;
}

} // namespace spyhop
