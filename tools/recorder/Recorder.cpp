// Makes a smooth video of the app on a PC whose screen can only be read slowly.
//
//   recorder PART VIDEO.mkv DATA_FOLDER [EVERY]
//
// PART is 1 (from the first start to quitting) or 2 (the next start). DATA_FOLDER is used in place of the user's own data,
// and part 2 needs the one of part 1. With EVERY only each so many-th picture is taken, for a quick rehearsal.
// tools/recorder/record.sh runs both parts, with a temporary database.
//
// It works like stop-motion: the app does a small step, the recorder takes a picture of a part of the screen, and so on. The
// pictures are played later at 25 a second, however long each one took. It moves the real mouse, so the PC cannot be used
// meanwhile. Whatever the app itself times, such as the refresh of the server status, looks faster in the video.
#include <Bitmap.h>
#include <Button.h>
#include <CheckBox.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Screen.h>
#include <SplitView.h>
#include <ToolTip.h>
#include <WindowScreen.h>

#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>
#include <unistd.h>
#include <vector>

#include "app/AppServices.h"
#include "app/MainWindow.h"
#include "app/SpyhopApp.h"
#include "app/about/SplashView.h"
#include "app/designer/TableDesignerView.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/EditTable.h"
#include "app/grid/ResultGrid.h"
#include "app/support/TabPanel.h"
#include "app/workspace/NavigatorView.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "core/about/SplashMotion.h"

using namespace spyhop;

namespace {

constexpr int kFramesPerSecond = 25;
constexpr bigtime_t kFrameTime = 1000000 / kFramesPerSecond;

// The recorded part in the middle of the screen, and the app's window in it
constexpr int kWidth = 1200;
constexpr int kHeight = 800;
constexpr float kWindowWidth = 1150;
constexpr float kWindowHeight = 730;

// Nothing may keep the mouse for longer than this, in seconds
constexpr unsigned kTimeLimit = 900;

// The time in the video, in microseconds
std::atomic<bigtime_t> sVideoTime = 1000000;

// Only each so many-th picture is taken
int sEvery = 1;


bigtime_t
VideoTime()
{
	return sVideoTime;
}


[[noreturn]] void
Fail(const std::string& reason)
{
	std::fprintf(stderr, "The recording stopped: %s\n", reason.c_str());
	std::fflush(nullptr);
	std::_Exit(1);
}


// A window by its title, or null when it does not open within five seconds
BWindow*
FindWindow(const std::string& title)
{
	for (int attempt = 0; attempt < 250; attempt++) {
		for (int32 i = 0; i < be_app->CountWindows(); i++) {
			BWindow* window = be_app->WindowAt(i);
			if (window == nullptr || window->LockWithTimeout(50000) != B_OK)
				continue;
			const bool isFound = title == window->Title() && !window->IsHidden();
			if (isFound)
				window->SetPulseRate(0);
			window->Unlock();
			if (isFound)
				return window;
		}
		snooze(20000);
	}
	return nullptr;
}


// A plain area behind the app, so nothing of the user's desktop is in the video
class Backdrop : public BWindow {
public:
	explicit Backdrop(BRect frame)
		:
		BWindow(frame, "backdrop", B_NO_BORDER_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL,
			B_AVOID_FOCUS | B_NOT_RESIZABLE | B_NOT_MOVABLE)
	{
		BView* view = new BView(Bounds(), "colour", B_FOLLOW_ALL, B_WILL_DRAW);
		view->SetViewColor(51, 102, 152);
		AddChild(view);
	}
};


// #pragma mark - Recorder


// Tool tips appear after a time that has nothing to do with the time in the video, so there are none
void
RemoveToolTips(BView* view)
{
	for (; view != nullptr; view = view->NextSibling()) {
		view->SetToolTip(static_cast<BToolTip*>(nullptr));
		RemoveToolTips(view->ChildAt(0));
	}
}


class Recorder {
public:
	Recorder(const std::string& path, BRect area)
		:
		fArea(area),
		fPicture(BRect(0, 0, kWidth - 1, kHeight - 1), B_RGB32),
		fMouse(area.right - 260, area.bottom - 230)
	{
		// The pictures are kept without any loss
		const std::string command = "ffmpeg -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgr0 -s "
			+ std::to_string(kWidth) + "x" + std::to_string(kHeight) + " -r " + std::to_string(kFramesPerSecond)
			+ " -i - -c:v ffv1 '" + path + "'";
		fVideo = popen(command.c_str(), "w");
		if (fVideo == nullptr || fPicture.InitCheck() != B_OK)
			Fail("the video cannot be written");
		PlaceMouse();
	}

	// ---- What the user of the video does ----

	void
	Wait(double seconds)
	{
		Record(seconds, [](double) {});
	}

	// Faster in the middle, as a hand does it
	void
	MoveTo(BPoint target, double seconds)
	{
		const BPoint start = fMouse;
		Record(seconds, [&](double progress) {
			const double way = progress * progress * (3 - 2 * progress);
			fMouse.x = std::round(start.x + (target.x - start.x) * way);
			fMouse.y = std::round(start.y + (target.y - start.y) * way);
			PlaceMouse();
		});
	}

	// Presses a button that the mouse is on
	void
	Press(BWindow* window, BButton* button)
	{
		const auto setPressed = [&](int32 value) {
			if (!window->Lock())
				Fail("a window is gone");
			button->SetValue(value);
			window->Unlock();
		};
		setPressed(B_CONTROL_ON);
		Wait(0.16);
		setPressed(B_CONTROL_OFF);
		if (window->Lock()) {
			button->Invoke();
			window->Unlock();
		}

		// The app gets real time to react
		snooze(300000);
	}

	// The same picture for a while. Much faster than Wait, for times in which nothing moves.
	void
	Hold(double seconds)
	{
		snooze(150000);
		fStepCount = 0;
		TakePicture();
		const int count = static_cast<int>(std::lround(seconds * kFramesPerSecond));
		for (int i = 1; i < count; i++) {
			if (fStepCount++ % sEvery == 0)
				WritePicture();
		}
	}

	// A click on a view that draws its own content, at a place on the screen
	void
	Click(BWindow* window, BView* view, BPoint where, int32 buttons = B_PRIMARY_MOUSE_BUTTON, int32 clicks = 1)
	{
		for (int32 click = 1; click <= clicks; click++) {
			BMessage down(B_MOUSE_DOWN);
			down.AddInt64("when", system_time());
			down.AddPoint("screen_where", where);
			down.AddInt32("buttons", buttons);
			down.AddInt32("clicks", click);
			window->PostMessage(&down, view);
			BMessage up(B_MOUSE_UP);
			up.AddInt64("when", system_time());
			up.AddPoint("screen_where", where);
			up.AddInt32("buttons", 0);
			window->PostMessage(&up, view);
		}
		snooze(150000);
	}

	// Types into the view that has the focus
	void
	Type(BWindow* window, const std::string& text, double secondsPerKey = 0.08)
	{
		for (const char key : text) {
			if (!window->Lock())
				Fail("a window is gone");
			BView* view = window->CurrentFocus();
			window->Unlock();
			if (view == nullptr)
				Fail("nothing has the focus for typing");
			const char bytes[] = { key, '\0' };
			BMessage message(B_KEY_DOWN);
			message.AddInt64("when", system_time());
			message.AddInt32("modifiers", 0);
			message.AddInt32("key", 0);
			message.AddInt32("raw_char", key);
			message.AddInt8("byte", key);
			message.AddString("bytes", bytes);
			window->PostMessage(&message, view);
			snooze(30000);
			Wait(secondsPerKey);
		}
	}

	int FrameCount() const { return fFrameCount; }

	void
	Finish()
	{
		if (pclose(fVideo) != 0)
			Fail("ffmpeg reported an error");
	}

private:
	void
	Record(double seconds, const std::function<void(double progress)>& step)
	{
		const int count = std::max(1, static_cast<int>(std::lround(seconds * kFramesPerSecond)));
		for (int i = 1; i <= count; i++) {
			step(static_cast<double>(i) / count);
			TakePicture();
		}
	}

	void
	PlaceMouse()
	{
		set_mouse_position(static_cast<int32>(fMouse.x), static_cast<int32>(fMouse.y));

		// The input server moves it a moment later
		for (int attempt = 0; attempt < 50; attempt++) {
			BPoint where;
			uint32 buttons;
			get_mouse(&where, &buttons);
			if (where == fMouse)
				return;
			snooze(4000);
		}
	}

	void
	TakePicture()
	{
		// The orca moves on by one frame
		sVideoTime += kFrameTime;
		for (int32 i = 0; i < be_app->CountWindows(); i++) {
			BWindow* window = be_app->WindowAt(i);
			if (window == nullptr || window->LockWithTimeout(50000) != B_OK)
				continue;
			RemoveToolTips(window->ChildAt(0));
			BView* splash = window->FindView("splash");
			if (splash != nullptr && !splash->IsHidden()) {
				splash->Invalidate();
				window->UpdateIfNeeded();
				window->Sync();
			}
			window->Unlock();
		}

		if (fStepCount++ % sEvery != 0)
			return;
		if (BScreen().ReadBitmap(&fPicture, true, &fArea) != B_OK)
			Fail("the screen cannot be read");
		WritePicture();
	}

	void
	WritePicture()
	{

		// Without the bytes at the end of a line that belong to no pixel
		const char* line = static_cast<const char*>(fPicture.Bits());
		for (int y = 0; y < kHeight; y++, line += fPicture.BytesPerRow()) {
			if (std::fwrite(line, 4, kWidth, fVideo) != static_cast<size_t>(kWidth))
				Fail("ffmpeg does not take the pictures");
		}
		fFrameCount++;
	}

	BRect fArea;
	BBitmap fPicture;
	BPoint fMouse;
	std::FILE* fVideo;
	int fStepCount = 0;
	int fFrameCount = 0;
};


// #pragma mark - Finding things in the windows


BPoint
MiddleOf(BRect frame)
{
	return BPoint(std::round((frame.left + frame.right) / 2), std::round((frame.top + frame.bottom) / 2));
}


// Does something with a window locked, and gives the answer
template<typename Action>
auto
With(BWindow* window, const Action& action)
{
	if (!window->Lock())
		Fail("a window is gone");
	auto answer = action();
	window->Unlock();
	return answer;
}


// Waits until something is true, up to 20 seconds
void
WaitFor(BWindow* window, const char* what, const std::function<bool()>& isDone)
{
	for (int attempt = 0; attempt < 800; attempt++) {
		if (With(window, isDone))
			return;
		snooze(25000);
	}
	Fail(std::string("this did not happen: ") + what);
}


BWindow*
NeedWindow(const std::string& title)
{
	BWindow* window = FindWindow(title);
	if (window == nullptr)
		Fail("the window \"" + title + "\" did not open");
	snooze(300000);
	return window;
}


// Moves to a button of a view or window and presses it
template<typename Owner>
void
PressButton(Recorder& recorder, BWindow* window, Owner* owner, const char* name, double seconds = 0.7)
{
	BButton* button = nullptr;
	WaitFor(window, name, [&] {
		button = dynamic_cast<BButton*>(owner->FindView(name));
		return button != nullptr && button->IsEnabled();
	});
	recorder.MoveTo(MiddleOf(With(window, [&] { return button->ConvertToScreen(button->Bounds()); })), seconds);
	recorder.Wait(0.12);
	recorder.Press(window, button);
}


// #pragma mark - Menus


// Moves to an entry of a menu that is opening, and chooses it
void
ChooseEntry(Recorder& recorder, BMenu* menu, const std::string& label)
{
	BRect entry;
	for (int attempt = 0; attempt < 100 && !entry.IsValid(); attempt++) {
		snooze(20000);
		if (menu->LockLooperWithTimeout(50000) != B_OK)
			continue;
		if (menu->Window() != nullptr && !menu->Window()->IsHidden()) {
			for (int32 i = 0; i < menu->CountItems(); i++) {
				if (label == menu->ItemAt(i)->Label())
					entry = menu->ConvertToScreen(menu->ItemAt(i)->Frame());
			}
		}
		menu->UnlockLooper();
	}
	if (!entry.IsValid())
		Fail("the menu with \"" + label + "\" did not open");
	recorder.Wait(0.2);
	recorder.MoveTo(BPoint(std::round(entry.left + 60), std::round(entry.top + entry.Height() / 2)), 0.5);
	recorder.Wait(0.25);

	// Return chooses the entry under the mouse. The menu's own thread has to do it, because the menu then leaves its window.
	BMessage key(B_KEY_DOWN);
	key.AddString("bytes", "\n");
	BMessenger(menu).SendMessage(&key);
	snooze(400000);
}


void
ChooseFromMenuBar(Recorder& recorder, BWindow* window, const std::string& menuLabel, const std::string& label)
{
	BMenuBar* bar = window->KeyMenuBar();
	BMenuItem* title = nullptr;
	const BPoint onTitle = With(window, [&] {
		for (int32 i = 0; i < bar->CountItems(); i++) {
			if (menuLabel == bar->ItemAt(i)->Label())
				title = bar->ItemAt(i);
		}
		return title == nullptr ? BPoint() : MiddleOf(bar->ConvertToScreen(title->Frame()));
	});
	if (title == nullptr)
		Fail("there is no menu " + menuLabel);
	recorder.MoveTo(onTitle, 0.8);
	recorder.Wait(0.15);

	// As a press of the mouse button does. The menu then stays open and follows the mouse.
	With(window, [&] {
		bar->MouseDown(bar->ConvertFromScreen(onTitle));
		return true;
	});
	ChooseEntry(recorder, title->Submenu(), label);
}


BPopUpMenu*
FindPopUpMenu(BView* view)
{
	for (; view != nullptr; view = view->NextSibling()) {
		if (BPopUpMenu* menu = dynamic_cast<BPopUpMenu*>(view))
			return menu;
		if (BPopUpMenu* menu = FindPopUpMenu(view->ChildAt(0)))
			return menu;
	}
	return nullptr;
}


// The context menu that is open. Haiku leaves the windows of menus out of the app's windows, but they are loopers.
BPopUpMenu*
OpenPopUpMenu()
{
	for (int attempt = 0; attempt < 100; attempt++) {
		for (int32 i = 0; i < be_app->CountLoopers(); i++) {
			BWindow* window = dynamic_cast<BWindow*>(be_app->LooperAt(i));
			if (window == nullptr || window->LockWithTimeout(20000) != B_OK)
				continue;
			BPopUpMenu* menu = window->IsHidden() ? nullptr : FindPopUpMenu(window->ChildAt(0));

			// The menu of a menu field in a normal window is in a window only while it is open
			const bool isOpen = menu != nullptr && menu->CountItems() > 0;
			window->Unlock();
			if (isOpen)
				return menu;
		}
		snooze(20000);
	}
	Fail("the context menu did not open");
}


// #pragma mark - The navigator


// Where an entry of the tree is on the screen: its arrow or its name
BPoint
PlaceInTree(BWindow* window, NavigatorView* navigator, NavigatorNode::Kind kind, const std::string& name, bool isArrow)
{
	BPoint place;
	WaitFor(window, "the entry of the navigator", [&] {
		// The same measurements as in TreeCanvas
		font_height height;
		be_plain_font->GetHeight(&height);
		const float rowHeight = std::ceil(height.ascent) + std::ceil(height.descent) + 5;
		const std::vector<NavigatorTree::Row> rows = navigator->Tree().Rows();
		for (size_t i = 0; i < rows.size(); i++) {
			if (rows[i].node == nullptr || rows[i].node->kind != kind || (!name.empty() && rows[i].node->name != name))
				continue;
			const float left = rows[i].level * 16;
			place = navigator->FindView("tree")->ConvertToScreen(
				BPoint(left + (isArrow ? 8 : 44), i * rowHeight + rowHeight / 2));
			place = BPoint(std::round(place.x), std::round(place.y));
			return true;
		}
		return false;
	});
	return place;
}


void
OpenInTree(Recorder& recorder, BWindow* window, NavigatorView* navigator, NavigatorNode::Kind kind, const std::string& name)
{
	const BPoint arrow = PlaceInTree(window, navigator, kind, name, true);
	recorder.MoveTo(arrow, 0.6);
	recorder.Wait(0.1);
	recorder.Click(window, navigator->FindView("tree"), arrow);
	recorder.Wait(0.4);
}


// #pragma mark - The tour


WorkspaceView*
ConnectWithPassword(Recorder& recorder, MainWindow* window)
{
	// The password comes from the script and is only good for the temporary database
	BWindow* dialog = NeedWindow("Password");
	recorder.Wait(0.4);
	recorder.Type(dialog, std::getenv("SPYHOP_RECORDER_PASSWORD"), 0.08);
	PressButton(recorder, dialog, dialog, "ok");
	WorkspaceView* workspace = nullptr;
	WaitFor(window, "the connection opens", [&] {
		workspace = window->CurrentWorkspace();
		return workspace != nullptr && workspace->CurrentTab() != nullptr && !workspace->Navigator()->Tree().Rows().empty();
	});

	// The caret must not blink at the wrong speed. The results get more room, as if the bars between the areas were dragged.
	With(window, [&] {
		workspace->CurrentTab()->Editor()->SendMessage(SCI_SETCARETPERIOD, 0);
		const auto divide = [](BView* view, float upper, float lower) {
			if (BSplitView* split = dynamic_cast<BSplitView*>(view->Parent())) {
				split->SetItemWeight(0, upper, false);
				split->SetItemWeight(1, lower, true);
			}
		};
		divide(workspace->Tabs(), 5, 1);
		divide(workspace->CurrentTab()->Results(), 1, 2.6);
		return true;
	});
	return workspace;
}


void
ShowAbout(Recorder& recorder, MainWindow* window)
{
	ChooseFromMenuBar(recorder, window, "Help", "About Spyhop");
	BWindow* about = NeedWindow("About Spyhop");

	// Two leaps, and then OK
	recorder.Wait(2 * SplashMotion::kCycleSeconds);
	PressButton(recorder, about, about, "ok");
	recorder.Wait(0.4);
}


// Types a query with the help of the suggestions, and runs it
ResultView*
RunQuery(Recorder& recorder, MainWindow* window, SqlTabView* tab)
{
	SqlEditor* editor = tab->Editor();
	recorder.MoveTo(With(window, [&] { return editor->ConvertToScreen(BPoint(330, 60)); }), 0.7);
	With(window, [&] {
		editor->MakeFocus();
		return true;
	});
	recorder.Type(window, "SELECT * FROM prod");
	WaitFor(window, "the suggestions open", [&] { return editor->IsCompletionShown(); });
	recorder.Wait(0.8);
	With(window, [&] {
		editor->AcceptCompletion(0);
		return true;
	});
	recorder.Wait(0.4);
	recorder.Type(window, " ORDER BY name;");
	recorder.Wait(0.3);
	PressButton(recorder, window, tab, "all");

	// The rows can be edited once the app knows their table
	ResultView* result = nullptr;
	WaitFor(window, "the rows arrive", [&] {
		result = dynamic_cast<ResultView*>(tab->Results()->SelectedContent());
		return !tab->IsBusy() && result != nullptr && result->EditInfo().starts_with("Editing");
	});
	recorder.Hold(1.8);
	return result;
}


// Changes the price in one row, looks at the SQL and applies it
void
EditPrice(Recorder& recorder, MainWindow* window, SqlTabView* tab, ResultView* result)
{
	ResultGrid* grid = result->Grid();
	int row = -1;
	int column = -1;
	const BPoint cell = With(window, [&] {
		for (int i = 0; i < grid->CountColumns(); i++) {
			if (grid->Column(i).name == "price")
				column = i;
		}
		for (int i = 0; i < 5; i++) {
			if (grid->DisplayText(i, 1) == "Coffee grinder")
				row = i;
		}
		if (row < 0 || column < 0 || !grid->BeginEdit(row, column))
			return BPoint();

		// The text box shows where the cell is. It is closed before anybody sees it.
		const BPoint place = MiddleOf(grid->Editor()->ConvertToScreen(grid->Editor()->Bounds()));
		grid->EndEdit(false);
		grid->Selection().Clear();
		return place;
	});
	if (row < 0 || column < 0)
		Fail("the price cannot be edited");
	recorder.MoveTo(cell, 0.8);
	recorder.Wait(0.15);
	recorder.Click(window, grid->Canvas(), cell, B_PRIMARY_MOUSE_BUTTON, 2);
	WaitFor(window, "the cell opens", [&] { return grid->IsEditing(); });
	recorder.Wait(0.4);
	recorder.Type(window, "79.90\n", 0.12);
	recorder.Wait(0.5);

	// The review of the SQL
	PressButton(recorder, window, result, "apply");
	BWindow* review = NeedWindow("Apply Changes");
	recorder.Hold(2.6);
	PressButton(recorder, review, review, "Apply");

	// The app reads the rows again and shows them in a new view
	WaitFor(window, "the change is saved", [&] {
		ResultView* newResult = dynamic_cast<ResultView*>(tab->Results()->SelectedContent());
		return !tab->IsBusy() && newResult != nullptr && newResult != result && newResult->EditInfo().starts_with("Editing");
	});
	recorder.Hold(1.3);
}


// Opens the designer from the navigator's menu and adds a column
void
ChangeTable(Recorder& recorder, MainWindow* window, WorkspaceView* workspace)
{
	using Kind = NavigatorNode::Kind;
	NavigatorView* navigator = workspace->Navigator();
	const BPoint table = PlaceInTree(window, navigator, Kind::Table, "products", false);
	recorder.MoveTo(table, 0.9);
	recorder.Wait(0.1);
	recorder.Click(window, navigator->FindView("tree"), table, B_SECONDARY_MOUSE_BUTTON);
	ChooseEntry(recorder, OpenPopUpMenu(), "Alter table…");

	TableDesignerView* designer = nullptr;
	WaitFor(window, "the designer opens", [&] {
		designer = dynamic_cast<TableDesignerView*>(workspace->Tabs()->SelectedContent());
		return designer != nullptr && !designer->IsBusy() && designer->Columns()->RowCount() > 0;
	});
	recorder.Hold(1.5);

	// The new column goes behind the selected one
	const BPoint lastColumn = With(window, [&] {
		font_height height;
		be_plain_font->GetHeight(&height);
		const float rowHeight = std::ceil(height.ascent) + std::ceil(height.descent) + 9;
		const BPoint place = designer->Columns()->FindView("cells")->ConvertToScreen(
			BPoint(90, (designer->Columns()->RowCount() - 0.5f) * rowHeight));
		return BPoint(std::round(place.x), std::round(place.y));
	});
	recorder.MoveTo(lastColumn, 0.6);
	recorder.Click(window, designer->Columns()->FindView("cells"), lastColumn);
	recorder.Wait(0.2);
	PressButton(recorder, window, designer, "Add column");
	WaitFor(window, "the name can be typed", [&] { return designer->Columns()->IsEditing(); });
	recorder.Type(window, "discount\tdecimal(4,2)\n");
	recorder.Wait(0.4);

	PressButton(recorder, window, designer, "apply");
	BWindow* review = NeedWindow("Alter Table");
	recorder.Hold(2.4);
	PressButton(recorder, review, review, "Apply");
	WaitFor(window, "the table is changed", [&] { return !designer->IsBusy() && !designer->HasChanges(); });
	recorder.Hold(1.3);
}


void
Quit(Recorder& recorder, MainWindow* window)
{
	ChooseFromMenuBar(recorder, window, "File", "Quit");
	BWindow* question = NeedWindow("Quit");
	recorder.Hold(0.8);

	// Both check boxes, so everything comes back
	for (const char* name : { "Re-open the open connections the next time", "Re-open their results too" }) {
		BCheckBox* box = nullptr;
		WaitFor(question, name, [&] {
			box = dynamic_cast<BCheckBox*>(question->FindView(name));
			return box != nullptr && box->IsEnabled();
		});
		const BPoint place = With(question, [&] { return box->ConvertToScreen(BPoint(8, box->Bounds().Height() / 2)); });
		recorder.MoveTo(BPoint(std::round(place.x), std::round(place.y)), 0.6);
		With(question, [&] {
			box->SetValue(B_CONTROL_ON);
			box->Invoke();
			return true;
		});
		snooze(100000);
		recorder.Wait(0.3);
	}
	PressButton(recorder, question, question, "accept");

	// The window goes, and the results are written before that
	for (int attempt = 0; attempt < 200; attempt++) {
		bool isOpen = false;
		for (int32 i = 0; i < be_app->CountWindows(); i++)
			isOpen |= be_app->WindowAt(i) == window;
		if (!isOpen)
			return;
		snooze(50000);
	}
	Fail("the app did not close its window");
}


void
RecordFirstPart(Recorder& recorder, MainWindow* window)
{
	recorder.Hold(0.8);
	ShowAbout(recorder, window);

	// Open the connection
	PressButton(recorder, window, window, "open");
	WorkspaceView* workspace = ConnectWithPassword(recorder, window);
	recorder.Wait(0.5);
	OpenInTree(recorder, window, workspace->Navigator(), NavigatorNode::Kind::Schema, "shop");
	OpenInTree(recorder, window, workspace->Navigator(), NavigatorNode::Kind::TablesFolder, "");

	SqlTabView* tab = With(window, [&] { return workspace->CurrentTab(); });
	ResultView* result = RunQuery(recorder, window, tab);
	EditPrice(recorder, window, tab, result);
	ChangeTable(recorder, window, workspace);

	// The charts move while the page is open
	ChooseFromMenuBar(recorder, window, "Server", "Server status");
	recorder.Wait(5);
	Quit(recorder, window);
	recorder.Hold(0.7);
}


void
RecordSecondPart(Recorder& recorder, MainWindow* window)
{
	// The app asks for the password by itself
	WorkspaceView* workspace = ConnectWithPassword(recorder, window);
	WaitFor(window, "the results come back", [&] {
		return !workspace->SqlTabs().empty() && workspace->SqlTabs().front()->Results()->CountTabs() > 0;
	});
	recorder.Hold(3);
}


// #pragma mark - The program


constexpr uint32 kMessageOpenWindow = 'open';


class RecorderApp : public SpyhopApp {
public:
	RecorderApp(int part, const std::string& path)
		:
		fPart(part),
		fPath(path)
	{
	}

	void
	ReadyToRun() override
	{
		// The recorder has a thread of its own and says when the app's window opens
		const BRect screen = BScreen().Frame();
		const BPoint corner(std::round((screen.Width() + 1 - kWidth) / 2), std::round((screen.Height() + 1 - kHeight) / 2));
		fArea = BRect(corner.x, corner.y, corner.x + kWidth - 1, corner.y + kHeight - 1);
		(new Backdrop(fArea))->Show();
		resume_thread(spawn_thread([](void* data) -> int32 {
			static_cast<RecorderApp*>(data)->Record();
			return 0;
		}, "recorder", B_NORMAL_PRIORITY, this));
	}

	void
	MessageReceived(BMessage* message) override
	{
		if (message->what != kMessageOpenWindow) {
			SpyhopApp::MessageReceived(message);
			return;
		}

		// As SpyhopApp does, but with the size that fits into the picture
		MainWindow* window = new MainWindow();
		window->ResizeTo(kWindowWidth, kWindowHeight);
		window->MoveTo(fArea.left + (kWidth - kWindowWidth) / 2, fArea.top + (kHeight - kWindowHeight) / 2 + 12);
		window->SetPulseRate(0);
		window->Show();
		window->PostMessage(MainWindow::kMessageReopenConnections);
		fWindow = window;
	}

	// The recorder is not done when the app's window closes
	bool QuitRequested() override { return false; }

private:
	void
	Record()
	{
		snooze(500000);
		const bigtime_t start = system_time();
		Recorder recorder(fPath, fArea);
		recorder.Hold(0.6);
		PostMessage(kMessageOpenWindow);
		for (int attempt = 0; attempt < 200 && fWindow == nullptr; attempt++)
			snooze(20000);
		if (fWindow == nullptr)
			Fail("the main window did not open");
		snooze(700000);
		if (fPart == 1)
			RecordFirstPart(recorder, fWindow);
		else
			RecordSecondPart(recorder, fWindow);
		recorder.Finish();
		std::printf("Part %d: %d pictures in %.0f seconds\n", fPart, recorder.FrameCount(), (system_time() - start) / 1e6);
		if (fPart == 2) {
			std::error_code error;
			std::filesystem::remove_all(AppServices::Get().dataDirectory, error);
		}
		std::fflush(nullptr);
		std::_Exit(0);
	}

	const int fPart;
	const std::string fPath;
	BRect fArea;
	std::atomic<MainWindow*> fWindow = nullptr;
};

} // namespace


int
main(int argumentCount, char** arguments)
{
	const int part = argumentCount >= 4 ? std::atoi(arguments[1]) : 0;
	if (part < 1 || part > 2 || std::getenv("SPYHOP_RECORDER_PASSWORD") == nullptr) {
		std::fprintf(stderr, "Use tools/recorder/record.sh.\n");
		return 2;
	}
	if (argumentCount > 4)
		sEvery = std::max(1, std::atoi(arguments[4]));

	// The end, whatever happens, so the mouse is free again
	signal(SIGALRM, [](int) { std::_Exit(3); });
	alarm(kTimeLimit);

	// Never the user's own files
	setenv("SPYHOP_DATA_DIRECTORY", arguments[3], 1);
	SplashView::clock = VideoTime;

	// The connections in the list. Only the first one is opened; its database is temporary.
	if (part == 1) {
		std::vector<ConnectionProfile> profiles(2);
		profiles[0].name = "Demo shop";
		profiles[0].userName = "demo";
		profiles[0].defaultSchema = "shop";
		profiles[1].name = "Demo archive";
		profiles[1].port = 3307;
		profiles[1].userName = "demo";
		profiles[1].defaultSchema = "archive";
		AppServices::Get().connections.Save(profiles);
	}

	RecorderApp app(part, arguments[2]);
	app.Run();
	std::_Exit(1);
}
