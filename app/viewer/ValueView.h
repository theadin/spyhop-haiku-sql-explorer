#pragma once

#include <GroupView.h>

#include <memory>
#include <optional>
#include <string>

#include "core/viewer/CellTextAnalysis.h"
#include "core/viewer/LineDiff.h"

class BCheckBox;

namespace spyhop {

class CodeView;
class PictureView;
class ResultGrid;
class TabPanel;
class TaskQueue;
class ViewerPage;

// The whole value of a cell in tabs. Text is the value itself; JSON, XML, CSV and Decode show what is in it, and Changes
// what the user edited. A binary value has Hex, and Image when it is a picture.
//
// The slow work runs in the background. A tab that is selected before it is done says so.
class ValueView : public BGroupView {
public:
	// A text. The Changes tab is only there when it can be edited.
	ValueView(const std::string& text, bool isEditable);

	// Bytes
	explicit ValueView(const std::string& bytes);

	std::string Text() const;
	TabPanel* Tabs() const { return fTabs; }

	// The line above the content of the selected tab: a summary, or why there is nothing to show
	const std::string& PageText() const;

	// Nothing is being worked out any more
	bool IsReady() const { return fRunningCount == 0; }

	// Puts the caret into the text
	void FocusText();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	// What was worked out for a text
	struct Findings {
		std::string text;
		CellTextAnalysis analysis;
		std::optional<LineDiff> changes;
	};

	void ShowSelectedPage();
	void Analyze(const std::string& text);
	void ShowFormatted(ViewerPage* page, const FormattedText& formatted, const std::string& otherwise);
	void ShowCsv();
	void ShowDecoded();
	void ShowChanges();
	void LoadBytes();
	void LoadPicture(ViewerPage* page, PictureView* view, const std::string& bytes, const std::string& format);

	const std::string fOriginal;
	const bool fIsBinary = false;
	const bool fIsEditable = false;
	bool fIsStarted = false;
	std::shared_ptr<TaskQueue> fTasks;
	int fRunningCount = 0;

	// The text that is being looked at now, and what was found in the last one
	std::optional<std::string> fAnalyzingText;
	std::shared_ptr<const Findings> fFindings;

	TabPanel* fTabs;
	CodeView* fTextView = nullptr;
	ViewerPage* fJsonPage = nullptr;
	ViewerPage* fXmlPage = nullptr;
	ViewerPage* fCsvPage = nullptr;
	ViewerPage* fDecodePage = nullptr;
	ViewerPage* fChangesPage = nullptr;
	ViewerPage* fHexPage = nullptr;
	ViewerPage* fImagePage = nullptr;
	BCheckBox* fHeaderBox = nullptr;
};

} // namespace spyhop
