#include "app/dump/JobPage.h"

#include <Button.h>
#include <Entry.h>
#include <LayoutBuilder.h>
#include <Path.h>
#include <StatusBar.h>
#include <TextControl.h>
#include <Window.h>

#include "app/support/Question.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageChoose = 'jcho';
constexpr uint32 kMessageChosen = 'jchd';
constexpr uint32 kMessagePathTyped = 'jpth';
constexpr uint32 kMessageStart = 'jsta';
constexpr uint32 kMessageStop = 'jsto';
constexpr uint32 kMessageProgress = 'jprg';

constexpr bigtime_t kProgressInterval = 200000;

} // namespace


JobPage::JobPage(const std::string& title, const std::shared_ptr<ServerConnection>& connection, file_panel_mode panelMode,
	const char* startLabel)
	:
	AdminPage(title, connection, Refresh::OnRequest),
	fPanelMode(panelMode),
	fPath(new BTextControl("path", "File:", "", nullptr)),
	fChooseButton(new BButton("choose", "Choose…", new BMessage(kMessageChoose))),
	fStartButton(new BButton("start", startLabel, new BMessage(kMessageStart))),
	fStopButton(new BButton("stop", "Stop", new BMessage(kMessageStop))),
	fStatusBar(new BStatusBar("progress"))
{
	fPath->SetModificationMessage(new BMessage(kMessagePathTyped));
	fStatusBar->SetMaxValue(1);
	fStatusBar->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	fStopButton->SetEnabled(false);

	fFileRow = new BGroupView(B_HORIZONTAL);
	BLayoutBuilder::Group<>(static_cast<BGroupView*>(fFileRow)->GroupLayout())
		.Add(fPath, 10)
		.Add(fChooseButton);
	fJobRow = new BGroupView(B_HORIZONTAL);
	BLayoutBuilder::Group<>(static_cast<BGroupView*>(fJobRow)->GroupLayout())
		.Add(fStatusBar, 10)
		.Add(fStopButton)
		.Add(fStartButton);
}


JobPage::~JobPage()
{
	// Nobody could stop it afterwards
	if (fJob != nullptr)
		fJob->RequestStop();
}


void
JobPage::AttachedToWindow()
{
	AdminPage::AttachedToWindow();
	for (BButton* button : { fChooseButton, fStartButton, fStopButton })
		button->SetTarget(this);
	fPath->SetTarget(this);
}


void
JobPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageChoose:
			ChooseFile();
			break;

		case kMessageChosen: {
			// A save panel gives the folder and the name, and has asked about replacing a file. An open panel gives the file.
			entry_ref ref;
			const char* name = nullptr;
			if (message->FindRef("directory", &ref) == B_OK && message->FindString("name", &name) == B_OK) {
				const BPath folder(&ref);
				SetPath(std::string(folder.Path()) + "/" + name);
				fMayReplace = true;
			} else if (message->FindRef("refs", &ref) == B_OK)
				SetPath(BPath(&ref).Path());
			break;
		}

		case kMessagePathTyped:
			fMayReplace = false;
			break;

		case kMessageStart:
			if (!IsRunning())
				Start();
			break;
		case kMessageStop:
			Stop();
			break;

		case kMessageProgress: {
			if (fProgress == nullptr)
				break;
			const std::lock_guard lock(fProgress->mutex);
			if (fProgress->isChanged)
				ShowStatus(fProgress->text, fProgress->fraction);
			fProgress->isChanged = false;
			break;
		}

		default:
			AdminPage::MessageReceived(message);
			break;
	}
}


void
JobPage::SetPath(const std::string& path)
{
	// The message about the change arrives later and must not undo what the panel asked
	fPath->SetModificationMessage(nullptr);
	fPath->SetText(path.c_str());
	fPath->SetModificationMessage(new BMessage(kMessagePathTyped));
	fMayReplace = false;
}


std::string
JobPage::Path() const
{
	return std::string(Ascii::Trim(fPath->Text()));
}


void
JobPage::ChooseFile()
{
	const BMessenger target(this);
	BMessage chosen(kMessageChosen);
	fPanel = std::make_unique<BFilePanel>(fPanelMode, const_cast<BMessenger*>(&target), nullptr, B_FILE_NODE, false, &chosen);
	if (fPanelMode == B_SAVE_PANEL)
		fPanel->SetSaveText(SuggestedName().c_str());
	fPanel->Show();
}


void
JobPage::ShowStatus(const std::string& text, std::optional<float> fraction)
{
	fStatus = text;
	fStatusBar->SetTrailingText(fraction ? (std::to_string(static_cast<int>(*fraction * 100)) + " %").c_str() : "");
	fStatusBar->SetText(text.c_str());
	if (fraction)
		fStatusBar->SetTo(*fraction);
}


std::function<void(float, const std::string&)>
JobPage::ProgressReporter()
{
	fProgress = std::make_shared<Progress>();
	return [progress = fProgress](float fraction, const std::string& text) {
		const std::lock_guard lock(progress->mutex);
		progress->fraction = fraction;
		progress->text = text;
		progress->isChanged = true;
	};
}


void
JobPage::StartJob(const std::string& action, const std::optional<std::string>& schema, std::function<void(DbSession&)> work,
	std::function<void(const std::optional<std::string>&)> done)
{
	fJob = std::make_shared<ScriptJob>();
	fWasStopped = false;
	const BMessage tick(kMessageProgress);
	fProgressTimer = std::make_unique<BMessageRunner>(BMessenger(this), &tick, kProgressInterval);
	fStartButton->SetEnabled(false);
	fStopButton->SetEnabled(true);
	fPath->SetEnabled(false);
	fChooseButton->SetEnabled(false);
	ShowStatus("Connecting…", 0);
	RunningChanged();

	fJob->Start(Connection()->Profile(), Connection()->Password(), schema, Tasks(), std::move(work),
		[this, action, done = std::move(done), start = system_time()](const std::optional<std::string>& error) {
			fJob.reset();
			fProgressTimer.reset();
			fProgress.reset();
			fStartButton->SetEnabled(true);
			fStopButton->SetEnabled(false);
			fPath->SetEnabled(true);
			fChooseButton->SetEnabled(true);
			done(error);
			if (onOutput)
				onOutput({ action, fStatus, Seconds((system_time() - start) / 1000000.0), error.has_value() });
			RunningChanged();
		});
}


void
JobPage::Stop()
{
	if (fJob == nullptr)
		return;
	fWasStopped = true;
	fStopButton->SetEnabled(false);
	ShowStatus("Stopping…");
	fJob->RequestStop();
}


std::string
JobPage::RunningWork() const
{
	return IsRunning() ? "the " + std::string(fPanelMode == B_SAVE_PANEL ? "export" : "import") + " that is running will be stopped"
		: std::string();
}


void
JobPage::AskToClose(std::function<void()> close)
{
	if (!IsRunning() || Question::Confirm(Title(), "It is still running. Stop it and close the tab?", "Stop"))
		close();
}

} // namespace spyhop
