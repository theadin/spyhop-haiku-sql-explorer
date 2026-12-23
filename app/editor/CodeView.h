#pragma once

#include <ScintillaView.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/viewer/CodeColor.h"
#include "core/viewer/LineDiff.h"

namespace spyhop {

// A large text with line numbers and with colours that were worked out before: formatted JSON and XML, decoded values,
// bytes and changes. Without colours it is also the text box for long values.
class CodeView : public BScintillaView {
public:
	explicit CodeView(const char* name, bool isReadOnly = true);

	// The user changed the text
	std::function<void()> onModified;

	// Replaces everything. The kinds of the lines are for a comparison and may be empty.
	void SetContent(std::string_view text, const std::vector<ColorSpan>& spans = {},
		const std::vector<LineDiff::Kind>& lineKinds = {});
	std::string Text();

	void AllAttached() override;
	void MessageReceived(BMessage* message) override;
	void NotificationReceived(SCNotification* notification) override;

private:
	void SetColours();
	void SizeMargin();

	bool fIsSettingText = false;
};

} // namespace spyhop
