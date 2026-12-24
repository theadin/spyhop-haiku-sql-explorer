#pragma once

#include <FilePanel.h>

#include <mutex>

#include "app/admin/AdminPage.h"
#include "app/dump/ScriptJob.h"

class BStatusBar;
class BTextControl;

namespace spyhop {

// What the export and the import page have in common: a file, a button that starts the work and one that stops it, and how far
// the work is
class JobPage : public AdminPage {
public:
	~JobPage() override;

	bool IsRunning() const { return fJob != nullptr; }
	void Stop();

	void SetPath(const std::string& path);
	std::string Path() const;

	// What the page says about the work
	std::string Status() const { return fStatus; }

	std::string RunningWork() const override;
	void AskToClose(std::function<void()> close) override;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

protected:
	JobPage(const std::string& title, const std::shared_ptr<ServerConnection>& connection, file_panel_mode panelMode,
		const char* startLabel);

	// Checks what the user chose, asks, and calls StartJob
	virtual void Start() = 0;

	// Called when IsRunning has changed
	virtual void RunningChanged() {}

	// The name that the file panel suggests
	virtual std::string SuggestedName() const { return ""; }

	// The work runs on another thread and must not use the page, except for ShowProgress. done is called afterwards.
	void StartJob(const std::string& action, const std::optional<std::string>& schema, std::function<void(DbSession&)> work,
		std::function<void(const std::optional<std::string>& error)> done);

	// For done: the user pressed Stop, so an error is no surprise. It can also have happened while connecting.
	bool WasStopped() const { return fWasStopped; }

	// What the work calls to show how far it is, from its own thread. It is cheap: only the last one in a while is shown.
	std::function<void(float fraction, const std::string& text)> ProgressReporter();

	void ShowStatus(const std::string& text, std::optional<float> fraction = std::nullopt);
	void ChooseFile();

	// The rows at the bottom of the page: the file, and the buttons with the progress
	BView* FileRow() const { return fFileRow; }
	BView* JobRow() const { return fJobRow; }

	// True when the user already agreed to replace the file
	bool fMayReplace = false;

private:
	struct Progress {
		std::mutex mutex;
		float fraction = 0;
		std::string text;
		bool isChanged = false;
	};

	const file_panel_mode fPanelMode;
	std::unique_ptr<BFilePanel> fPanel;
	std::shared_ptr<ScriptJob> fJob;
	std::shared_ptr<Progress> fProgress;
	std::unique_ptr<BMessageRunner> fProgressTimer;
	std::string fStatus;
	bool fWasStopped = false;

	BView* fFileRow;
	BView* fJobRow;
	BTextControl* fPath;
	BButton* fChooseButton;
	BButton* fStartButton;
	BButton* fStopButton;
	BStatusBar* fStatusBar;
};

} // namespace spyhop
