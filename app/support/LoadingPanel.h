#pragma once

#include <CardView.h>
#include <MessageRunner.h>

#include <memory>
#include <string>

class BStringView;

namespace spyhop {

class SplashView;

// Holds a view, and shows the leaping orca and a line of text in its place while the server is asked for the content.
class LoadingPanel : public BCardView {
public:
	// The panel becomes the owner of the content
	explicit LoadingPanel(BView* content);

	// The orca appears a moment later, so it does not flash when the answer comes at once. Calling it again changes the text.
	void Begin(const std::string& text);
	void End();

	// True while the content is covered
	bool IsCovered() const { return fIsCovered; }
	std::string Text() const;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void StartDelay();
	void SetCovered(bool isCovered);

	SplashView* fSplash;
	BStringView* fText;
	bool fIsLoading = false;
	bool fIsCovered = false;
	std::unique_ptr<BMessageRunner> fDelay;
};

} // namespace spyhop
