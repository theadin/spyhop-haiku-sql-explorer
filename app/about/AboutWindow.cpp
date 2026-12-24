#include "app/about/AboutWindow.h"

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <NodeInfo.h>
#include <Roster.h>
#include <StringView.h>

#include <cmath>
#include <memory>
#include <string>

#include "app/about/SplashView.h"
#include "core/AppInfo.h"

namespace spyhop {

namespace {

// The icon of the running program
class IconView : public BView {
public:
	IconView()
		:
		BView("icon", B_WILL_DRAW)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		const BSize size = BControlLook::ComposeIconSize(64);
		SetExplicitSize(size);
		auto icon = std::make_unique<BBitmap>(BRect(B_ORIGIN, size), B_RGBA32);
		app_info info;
		if (be_app->GetAppInfo(&info) == B_OK
			&& BNodeInfo::GetTrackerIcon(&info.ref, icon.get(), static_cast<icon_size>(size.IntegerWidth() + 1)) == B_OK)
			fIcon = std::move(icon);
	}

	void Draw(BRect) override
	{
		if (fIcon == nullptr)
			return;
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(fIcon.get(), B_ORIGIN);
	}

private:
	std::unique_ptr<BBitmap> fIcon;
};


BStringView*
CentredText(const char* name, const std::string& text)
{
	BStringView* view = new BStringView(name, text.c_str());
	view->SetAlignment(B_ALIGN_CENTER);
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}

} // namespace


AboutWindow::AboutWindow()
	:
	BWindow(BRect(0, 0, 300, 100), "About Spyhop", B_TITLED_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
		| B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE)
{
	BStringView* name = CentredText("name", AppInfo::kDisplayName);
	BFont nameFont(be_bold_font);
	nameFont.SetSize(std::round(nameFont.Size() * 1.4f));
	name->SetFont(&nameFont);

	BButton* ok = new BButton("ok", "OK", new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_INSETS)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(new IconView())
			.AddGlue()
		.End()
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
			.Add(name)
			.Add(CentredText("version", std::string("Version ") + AppInfo::kVersion))
			.Add(CentredText("description", "A desktop client for MySQL and MariaDB."))
			.Add(CentredText("author", "Created by Adin Aronson in Ra'anana, Israel"))
		.End()
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(new SplashView())
			.AddGlue()
		.End()
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(ok)
			.AddGlue()
		.End();
	SetDefaultButton(ok);
	CenterOnScreen();
}

} // namespace spyhop
