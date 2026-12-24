#include "app/support/LoadingPanel.h"

#include <CardLayout.h>
#include <LayoutBuilder.h>
#include <StringView.h>

#include "app/about/SplashView.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageCover = 'ldcv';

// How long an answer may take before the orca appears, in microseconds
constexpr bigtime_t kDelay = 200000;

// The two cards
enum {
	kContentCard,
	kLoadingCard
};

} // namespace


LoadingPanel::LoadingPanel(BView* content)
	:
	BCardView("loading panel"),
	fSplash(new SplashView()),
	fText(new BStringView("loading text", ""))
{
	fSplash->SetRunning(false);
	fText->SetAlignment(B_ALIGN_CENTER);
	fText->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	// The orca and the text in the middle
	BGroupView* loading = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(loading->GroupLayout())
		.AddGlue()
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fSplash)
			.AddGlue()
		.End()
		.Add(fText)
		.AddGlue();
	AddChild(content);
	AddChild(loading);
	CardLayout()->SetVisibleItem(static_cast<int32>(kContentCard));
}


std::string
LoadingPanel::Text() const
{
	return fText->Text();
}


void
LoadingPanel::AttachedToWindow()
{
	BCardView::AttachedToWindow();

	// Loading can begin before the panel is in a window
	if (fIsLoading && !fIsCovered)
		StartDelay();
}


void
LoadingPanel::MessageReceived(BMessage* message)
{
	if (message->what != kMessageCover) {
		BCardView::MessageReceived(message);
		return;
	}

	// The answer can have come while this message was on its way
	fDelay.reset();
	if (fIsLoading)
		SetCovered(true);
}


void
LoadingPanel::Begin(const std::string& text)
{
	fText->SetText(text.c_str());
	if (fIsLoading)
		return;
	fIsLoading = true;
	if (Window() != nullptr)
		StartDelay();
}


void
LoadingPanel::End()
{
	fIsLoading = false;
	fDelay.reset();
	SetCovered(false);
}


void
LoadingPanel::StartDelay()
{
	const BMessage message(kMessageCover);
	fDelay = std::make_unique<BMessageRunner>(BMessenger(this), &message, kDelay, 1);
}


void
LoadingPanel::SetCovered(bool isCovered)
{
	if (isCovered == fIsCovered)
		return;
	fIsCovered = isCovered;
	CardLayout()->SetVisibleItem(static_cast<int32>(isCovered ? kLoadingCard : kContentCard));
	fSplash->SetRunning(isCovered);
}

} // namespace spyhop
