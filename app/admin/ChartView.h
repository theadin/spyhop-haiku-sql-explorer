#pragma once

#include <View.h>

#include <functional>
#include <string>

#include "core/admin/StatusHistory.h"

namespace spyhop {

// A small chart of one measurement over time: its name, the latest value in large digits, and a line below. The scale
// starts at zero, and its top is written beside it. The mouse shows the value of any point.
class ChartView : public BView {
public:
	ChartView(const char* title, std::function<std::string(double value)> textOf);

	void SetSeries(const MeasurementSeries& series);

	// What the large digits say now
	std::string ValueText() const;

	void Draw(BRect updateRect) override;
	void MouseMoved(BPoint where, uint32 transit, const BMessage* message) override;

private:
	// Where the line is drawn
	BRect PlotFrame() const;
	BPoint PointOf(size_t sample, float top, const BRect& plot) const;

	const std::string fTitle;
	const std::function<std::string(double value)> fTextOf;
	MeasurementSeries fSeries;

	// The point under the mouse, counted from the newest one, so it stays in place when a new one arrives; -1 for none
	int fHovered = -1;
};

} // namespace spyhop
