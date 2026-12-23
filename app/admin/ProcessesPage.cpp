#include "app/admin/ProcessesPage.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <Window.h>

#include <algorithm>

#include "app/admin/RecordList.h"
#include "app/support/Question.h"
#include "app/workspace/SqlTextWindow.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageHideSleeping = 'phid';
constexpr uint32 kMessageKillStatement = 'pkst';
constexpr uint32 kMessageKillConnection = 'pkcn';

} // namespace


ProcessesPage::ProcessesPage(const std::shared_ptr<ServerConnection>& connection)
	:
	AdminPage(TitleOf(AdminPageKind::Processes), connection, Refresh::Automatic),
	fSummary(new BStringView("summary", "")),
	fHideSleeping(new BCheckBox("hide sleeping", "Hide sleeping", new BMessage(kMessageHideSleeping))),
	fKillStatement(new BButton("kill statement", "Stop statement…", new BMessage(kMessageKillStatement))),
	fKillConnection(new BButton("kill connection", "Close connection…", new BMessage(kMessageKillConnection))),
	fList(new RecordList("processes", { { "Id", 70, true }, { "User", 120 }, { "Host", 160 }, { "Schema", 110 },
		{ "Command", 80 }, { "Time (s)", 70, true }, { "State", 170 }, { "Statement", 500 } }))
{
	fHideSleeping->SetToolTip("Shows only the connections that are doing something");
	Bar()->AddChild(fHideSleeping);
	Bar()->AddChild(fSummary);
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(fList, 10)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fKillStatement)
			.Add(fKillConnection)
		.End();

	fList->onSelected = [this] { SelectionChanged(); };
	fList->onInvoked = [this] {
		const ServerProcess* process = Selected();
		if (process != nullptr && !process->statement.empty()) {
			(new SqlTextWindow(Window(), "Statement of connection " + std::to_string(process->id), process->statement))->Show();
		}
	};
	SelectionChanged();
}


void
ProcessesPage::AttachedToWindow()
{
	AdminPage::AttachedToWindow();
	fHideSleeping->SetTarget(this);
	fKillStatement->SetTarget(this);
	fKillConnection->SetTarget(this);
}


void
ProcessesPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageHideSleeping:
			ShowProcesses();
			break;
		case kMessageKillStatement:
			KillSelected(false);
			break;
		case kMessageKillConnection:
			KillSelected(true);
			break;
		default:
			AdminPage::MessageReceived(message);
			break;
	}
}


void
ProcessesPage::SetHideSleeping(bool isHidden)
{
	fHideSleeping->SetValue(isHidden ? B_CONTROL_ON : B_CONTROL_OFF);
	ShowProcesses();
}


std::string
ProcessesPage::Summary() const
{
	return fSummary->Text();
}


void
ProcessesPage::Load()
{
	Ask<std::vector<ServerProcess>>([](QuerySource& source) { return ServerAdmin::ReadProcesses(source); },
		[this](std::vector<ServerProcess> processes) {
			fProcesses = std::move(processes);
			ShowProcesses();
		});
}


void
ProcessesPage::ShowProcesses()
{
	const bool isSleepingHidden = fHideSleeping->Value() == B_CONTROL_ON;
	std::vector<RecordList::Record> records;
	for (const ServerProcess& process : fProcesses) {
		if (isSleepingHidden && process.IsSleeping())
			continue;
		records.push_back({ std::to_string(process.id), { std::to_string(process.id), process.user, process.host, process.schema,
			process.command, std::to_string(process.seconds), process.state, process.statement } });
	}
	fList->SetRecords(records);
	SelectionChanged();

	// All connections are counted, also the hidden ones
	const auto activeCount = std::count_if(fProcesses.begin(), fProcesses.end(),
		[](const ServerProcess& process) { return !process.IsSleeping(); });
	fSummary->SetText((NumberText::WithThousands(fProcesses.size()) + (fProcesses.size() == 1 ? " connection, " : " connections, ")
		+ NumberText::WithThousands(activeCount) + " active").c_str());
}


const ServerProcess*
ProcessesPage::Selected() const
{
	const std::optional<std::string> key = fList->SelectedKey();
	for (const ServerProcess& process : fProcesses) {
		if (key == std::to_string(process.id))
			return &process;
	}
	return nullptr;
}


void
ProcessesPage::SelectionChanged()
{
	const bool hasSelection = Selected() != nullptr;
	fKillStatement->SetEnabled(hasSelection);
	fKillConnection->SetEnabled(hasSelection);
}


void
ProcessesPage::KillSelected(bool closeConnection)
{
	if (Selected() == nullptr)
		return;

	// The list can change while the user reads the question
	const ServerProcess process = *Selected();
	const char* const title = closeConnection ? "Close Connection" : "Stop Statement";
	const std::string who = process.user + "@" + process.host + " (id " + std::to_string(process.id) + ").";
	const AdminStatement statement = AdminSql::Kill(process.id, closeConnection);
	if (!ReviewWindow::Confirm(Window(), title, closeConnection
			? "This closes the connection of " + who + " A transaction that is open there is rolled back."
			: "This stops the statement that is running on the connection of " + who,
			statement.shownSql + ";", closeConnection ? "Close connection" : "Stop statement")) {
		return;
	}

	// A server that has no connections left is where this is needed most, so no new one is opened for it
	Connection()->RunOnce(Tasks(), statement.sql,
		[this, title, shown = statement.shownSql, start = system_time()](const std::optional<std::string>& error) {
			Log(shown, error, start);
			if (error)
				Question::Warn(title, *error);
			Reload();
		});
}

} // namespace spyhop
