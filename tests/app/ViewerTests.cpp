// Tests of looking at values, of finding cells and columns, and of the find bar of the editor, in the real windows
#include <doctest/doctest.h>

#include <Button.h>
#include <CheckBox.h>
#include <TextControl.h>

#include <cstdlib>
#include <string>
#include <thread>

#include "app/editor/CodeView.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/support/FindBar.h"
#include "app/support/TabPanel.h"
#include "app/viewer/PictureView.h"
#include "app/viewer/ValueView.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;

namespace {

// A PNG picture of 96 × 64 pixels
constexpr char kPicture[] = "89504e470d0a1a0a0000000d49484452000000600000004008020000006a56e559000000864944415478daedda310d00"
	"30084541e454448521b14ad0510d8c904bdecc70e30f716eb6aa66d3ef072040800001020408102040800001020408d036a097adaad9f4fb800001"
	"020408102040800001020408102040eb800c6616454080000102040810204080000102040890ff208399451110204080000102040810204080000102"
	"b415e803555d1a1d303e71460000000049454e44ae426082";


ResultView*
ResultAt(OpenWorkspace& open, int index)
{
	return dynamic_cast<ResultView*>(open.Tab()->Results()->ContentAt(index));
}


template<typename View>
View*
Find(BView* parent, const char* name)
{
	return dynamic_cast<View*>(parent->FindView(name));
}


// The window with a value, and its pages
struct Viewer {
	BWindow* window;
	ValueView* view = nullptr;

	explicit Viewer(const std::string& title)
		:
		window(FindWindow(title))
	{
		REQUIRE(window != nullptr);
		window->Lock();
		view = dynamic_cast<ValueView*>(window->FindView("value"));
		window->Unlock();
		REQUIRE(view != nullptr);
	}

	// Selects a page and waits until its content is there. Gives the line above it.
	std::string Page(int index)
	{
		window->Lock();
		view->Tabs()->Select(index);
		window->Unlock();
		CHECK(WaitUntil(window, [this] { return view->IsReady(); }));
		window->Lock();
		const std::string text = view->PageText();
		window->Unlock();
		return text;
	}

	void Do(const std::function<void()>& action)
	{
		window->Lock();
		action();
		window->Unlock();
	}

	// Saves a picture and closes the window
	void Finish(const std::string& picture)
	{
		window->Lock();
		if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
			CHECK(SaveDialogPicture(window, std::string(folder) + "/" + picture + ".png"));
		window->Quit();
	}
};

} // namespace


TEST_CASE("Value: text is shown as JSON, XML, CSV and decoded")
{
	OpenWorkspace open("value-text");
	open.RunAll("SELECT '{\"name\":\"key\",\"list\":[1,true,null]}' AS j, 'id;name\\n1;Ada\\n2;Alan' AS c, "
		"'<a x=\"1\"><b>t</b></a>' AS x, CONCAT('SGVs', 'bG8gd29ybGQ=') AS b, NULL AS nothing");
	open.Do([&] {
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		for (int column = 0; column < 5; column++)
			grid->onCellInvoked(0, column);
	});

	Viewer json("Value: j");
	CHECK(json.Page(1).empty());
	json.Do([&] {
		CHECK(json.view->Tabs()->CountTabs() == 5);
		CHECK(Find<CodeView>(json.view, "formatted")->Text()
			== "{\n  \"name\": \"key\",\n  \"list\": [\n    1,\n    true,\n    null\n  ]\n}");
	});
	CHECK(json.Page(2) == "Not valid XML: the text does not start with a tag.");
	CHECK(json.Page(3).starts_with("Not valid CSV"));
	CHECK(json.Page(4).starts_with("Nothing to decode"));
	json.Page(1);
	json.Finish("value-json");

	Viewer csv("Value: c");
	CHECK(csv.Page(3) == "3 rows, 2 columns, semicolon separated");
	csv.Do([&] {
		BCheckBox* header = Find<BCheckBox>(csv.view, "csv header");
		header->SetValue(B_CONTROL_ON);
		header->Invoke();
	});
	CHECK(WaitUntil(csv.window, [&] { return csv.view->PageText() == "2 rows, 2 columns, semicolon separated"; }));
	csv.Do([&] { CHECK(Find<ResultGrid>(csv.view, "result grid")->DisplayText(1, 1) == "Alan"); });
	csv.Finish("value-csv");

	Viewer xml("Value: x");
	xml.Page(2);
	xml.Do([&] { CHECK(Find<CodeView>(xml.view, "formatted")->Text() == "<a x=\"1\">\n  <b>t</b>\n</a>"); });
	xml.Finish("value-xml");

	Viewer decoded("Value: b");
	CHECK(decoded.Page(4) == "Base64: text, 11 bytes.");
	decoded.Do([&] { CHECK(Find<CodeView>(decoded.view, "decoded")->Text() == "Hello world"); });
	decoded.Finish("value-decoded");

	Viewer nothing("Value: nothing (NULL)");
	nothing.Do([&] { CHECK(nothing.view->Text().empty()); });
	nothing.Finish("value-null");
}


TEST_CASE("Value: bytes are shown as numbers, and as a picture when they are one")
{
	OpenWorkspace open("value-bytes");
	open.RunAll("SELECT UNHEX('" + std::string(kPicture) + "') AS p, UNHEX('00FF41') AS h, "
		"REPLACE(TO_BASE64(UNHEX('" + std::string(kPicture) + "')), '\\n', '') AS t");
	open.Do([&] {
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		REQUIRE(grid->Column(0).kind == ValueKind::Binary);
		for (int column = 0; column < 3; column++)
			grid->onCellInvoked(0, column);
	});

	Viewer picture("Value: p (binary, 191 B)");
	CHECK(picture.Page(0) == "PNG, 96 × 64 pixels, 191 bytes");
	picture.Do([&] { CHECK(Find<PictureView>(picture.view, "picture")->Picture()->Bounds() == BRect(0, 0, 95, 63)); });
	CHECK(picture.Page(1) == "191 bytes");
	picture.Page(0);
	picture.Finish("value-picture");

	Viewer bytes("Value: h (binary, 3 B)");
	CHECK(bytes.Page(0) == "3 bytes");
	bytes.Do([&] { CHECK(Find<CodeView>(bytes.view, "bytes")->Text().ends_with("|..A|")); });
	bytes.Finish("value-hex");

	Viewer text("Value: t");
	CHECK(text.Page(4) == "Base64: a PNG picture, 191 bytes.");
	text.Do([&] { CHECK(Find<PictureView>(text.view, "picture")->Picture() != nullptr); });
	text.Finish("value-decoded-picture");
}


TEST_CASE("Value: a cell that can be edited is changed in the window")
{
	ServerFixture fixture({ "CREATE TABLE spyhop_app_value (id INT PRIMARY KEY, note TEXT)",
		"INSERT INTO spyhop_app_value VALUES (1, 'one\\ntwo'), (2, NULL)" }, { "DROP TABLE spyhop_app_value" });
	OpenWorkspace open("value-edit");
	open.RunAll("SELECT * FROM spyhop_app_value ORDER BY id");
	REQUIRE(open.WaitUntil([&] { return ResultAt(open, 0)->EditInfo().starts_with("Editing"); }));

	// The window waits for its answer, so it is opened by another thread
	std::thread opener([&] { open.Do([&] { ResultAt(open, 0)->ShowValue(0, 1); }); });
	{
		Viewer viewer("Edit value: note");
		CHECK(viewer.Page(5) == "No changes.");
		viewer.Do([&] {
			CodeView* text = Find<CodeView>(viewer.view, "value text");
			text->SendMessage(SCI_SETSEL, 4, 7);
			text->SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<sptr_t>("2\nthree"));
			viewer.view->Tabs()->Select(0);
		});
		CHECK(WaitUntil(viewer.window, [&] { return viewer.view->Tabs()->LabelAt(5) == "Changes *"; }));
		CHECK(viewer.Page(5) == "2 lines added, 1 line removed.");
		viewer.Do([&] {
			CHECK(Find<CodeView>(viewer.view, "lines")->Text() == "  one\n- two\n+ 2\n+ three");
			if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
				CHECK(SaveDialogPicture(viewer.window, std::string(folder) + "/value-changes.png"));
			dynamic_cast<BButton*>(viewer.window->FindView("save"))->Invoke();
		});
	}
	opener.join();
	open.Do([&] {
		CHECK(ResultAt(open, 0)->PendingCount() == 1);
		CHECK(ResultAt(open, 0)->Grid()->Value(0, 1) == "one\n2\nthree");
	});

	// NULL that was not changed stays NULL
	std::thread second([&] { open.Do([&] { ResultAt(open, 0)->ShowValue(1, 1); }); });
	{
		Viewer viewer("Edit value: note (NULL)");
		viewer.Do([&] { dynamic_cast<BButton*>(viewer.window->FindView("save"))->Invoke(); });
	}
	second.join();
	open.Do([&] {
		CHECK(ResultAt(open, 0)->PendingCount() == 1);
		ResultAt(open, 0)->Grid()->DiscardEdits();
	});
}


TEST_CASE("Columns: the filter hides or marks columns, and stays for the next run")
{
	OpenWorkspace open("filter");
	const std::string sql = "SELECT 1 AS id, 'a' AS customer_name, 3 AS total, 4 AS customer_id";
	open.RunAll(sql);
	const auto setFilter = [&](const std::string& text, bool isOnlyMatching) {
		open.Do([&] {
			Find<BTextControl>(ResultAt(open, 0), "column filter")->SetText(text.c_str());
			BCheckBox* box = Find<BCheckBox>(ResultAt(open, 0), "only matching");
			box->SetValue(isOnlyMatching ? B_CONTROL_ON : B_CONTROL_OFF);
			box->Invoke();
		});
		CHECK(open.WaitUntil([&] {
			const ColumnFilter& filter = ResultAt(open, 0)->Grid()->Filter();
			return filter.Text() == text && filter.IsOnlyMatching() == isOnlyMatching;
		}));
	};
	open.Do([&] { ResultAt(open, 0)->Grid()->Selection().SelectCell(0, 3); });
	setFilter("customer", true);
	open.Do([&] {
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		REQUIRE(grid->CountColumns() == 2);
		CHECK(grid->Column(1).name == "customer_id");
		CHECK((grid->Selection().Active() == GridCell{ 0, 1 }));

		// Sorting and finding use the columns of the result
		grid->ToggleSort(1);
		CHECK(grid->SortedColumn() == 3);
	});
	open.Shoot("filter-only");

	// Another run starts with the same filter
	open.RunAll(sql);
	open.Do([&] {
		CHECK(ResultAt(open, 0)->Grid()->CountColumns() == 2);
		CHECK(ResultAt(open, 0)->Grid()->Filter().StatusText() == "2 of 4 columns");
	});
	setFilter("customer", false);
	open.Do([&] {
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		CHECK(grid->CountColumns() == 4);
		grid->StepFilter(true);
		CHECK(grid->Filter().StatusText() == "2 of 2");
	});
	open.Shoot("filter-mark");
	setFilter("nothing at all", true);
	open.Do([&] {
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		CHECK(grid->CountColumns() == 0);
		grid->SelectAll();
		grid->Copy();
	});
	open.Shoot("filter-none");
}


TEST_CASE("Find: in a result, and in the editor")
{
	OpenWorkspace open("find");
	const std::string sql = "SELECT 1 AS id, 'Anna' AS name UNION ALL SELECT 2, 'Bob' UNION ALL SELECT 3, 'Ivan'";
	open.RunAll(sql);
	const auto handle = [&](uint32 what) {
		open.Do([&] {
			BMessage command(what);
			CHECK(open.workspace->HandleCommand(&command));
		});
	};

	// The result has the focus, so its own bar opens
	open.Do([&] { ResultAt(open, 0)->Grid()->MakeFocus(); });
	handle(WorkspaceView::kMessageFind);
	open.Do([&] { Find<BTextControl>(ResultAt(open, 0), "find text")->SetText("an"); });
	CHECK(open.WaitUntil([&] { return ResultAt(open, 0)->Bar()->Status() == "1 of 2"; }));
	handle(WorkspaceView::kMessageFindNext);
	open.Do([&] {
		CHECK(ResultAt(open, 0)->Bar()->Status() == "2 of 2");
		CHECK((ResultAt(open, 0)->Grid()->Selection().Active() == GridCell{ 2, 1 }));
		BButton* option = Find<BButton>(ResultAt(open, 0), "find case");
		option->SetValue(B_CONTROL_ON);
		option->Invoke();
	});
	CHECK(open.WaitUntil([&] { return ResultAt(open, 0)->Bar()->Status() == "1 of 1"; }));
	open.Shoot("find-result");

	// Running again keeps the bar and looks at the new rows
	open.RunAll(sql);
	open.Do([&] {
		CHECK(ResultAt(open, 0)->Grid()->Find().IsOpen());
		CHECK(ResultAt(open, 0)->Grid()->Find().Matches().size() == 1);
		ResultAt(open, 0)->Bar()->onClose();
		CHECK(ResultAt(open, 0)->Grid()->Find().Matches().empty());
		CHECK(ResultAt(open, 0)->Bar()->IsHidden());
	});

	// The editor
	open.Do([&] {
		open.Tab()->Editor()->MakeFocus();
		open.Tab()->Editor()->Select(0, 6);
	});
	handle(WorkspaceView::kMessageFind);
	open.Do([&] {
		CHECK(open.Tab()->EditorFindBar()->Status() == "1 of 3");
		open.Tab()->FindNext(true);
		CHECK(open.Tab()->EditorFindBar()->Status() == "2 of 3");
		CHECK(open.Tab()->Editor()->SelectionStart() == sql.find("SELECT 2"));
		open.Tab()->FindNext(false);
		open.Tab()->FindNext(false);
		CHECK(open.Tab()->EditorFindBar()->Status() == "3 of 3");
	});
	open.Shoot("find-editor");

	// Typing moves what was found
	open.Do([&] {
		open.Tab()->Editor()->Select(0, 0);
		open.Tab()->Editor()->InsertAtCaret("SELECT 0;\n");
	});
	CHECK(open.WaitUntil([&] { return open.Tab()->EditorFindBar()->Status() == "2 of 4"; }));
	open.Do([&] {
		open.Tab()->EditorFindBar()->onClose();
		CHECK(open.Tab()->EditorFindBar()->IsHidden());
	});
}
