#pragma once

#include <Window.h>

#include <string>
#include <vector>

#include "core/tips/QueryTipAdvisor.h"

namespace spyhop {

// Shows the tips for a statement. The user closes it when they like. The suggested SQL can be copied; it is never run from
// here.
class TipsWindow : public BWindow {
public:
	TipsWindow(BWindow* owner, const std::string& statement, const std::vector<QueryTip>& tips);

	void MessageReceived(BMessage* message) override;

private:
	// All suggested statements, one below the other
	std::string fSuggestedSql;
};

} // namespace spyhop
