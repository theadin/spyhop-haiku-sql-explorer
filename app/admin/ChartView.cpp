#include "app/admin/ChartView.h"

#include <Shape.h>

#include <algorithm>
#include <cmath>

#include "app/support/Colours.h"

namespace spyhop {

namespace {

constexpr float kPadding = 8;
constexpr float kLineWidth = 2;
constexpr float kPointRadius = 4;


float
LineHeight(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return std::ceil(height.ascent + height.descent + height.leading);
}


BFont
ValueFont()
{
	BFont font(be_bold_font);
	font.SetSize(std::round(font.Size() * 1.4f));
	return font;
}


rgb_color
WithAlpha(rgb_color colour, uint8 alpha)
{
	colour.alpha = alpha;
	return colour;
}

} // namespace


ChartView::ChartView(const char* title, std::function<std::string(double value)> textOf)
	:
	BView(title, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE | B_SUBPIXEL_PRECISE),
	fTitle(title),
	fTextOf(std::move(textOf))
{
	SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	const float height = LineHeight(*be_plain_font) + LineHeight(ValueFont()) + 3 * kPadding + 46;
	SetExplicitMinSize(BSize(120, height));
	SetExplicitPreferredSize(BSize(220, height));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
}


void
ChartView::SetSeries(const MeasurementSeries& series)
{
	fSeries = series;
	if (fHovered >= static_cast<int>(series.Samples().size()))
		fHovered = -1;
	Invalidate();
}


std::string
ChartView::ValueText() const
{
	const std::vector<MeasurementSeries::Sample>& samples = fSeries.Samples();
	return samples.empty() ? "—" : fTextOf(samples[samples.size() - 1 - std::max(0, fHovered)].value);
}


BRect
ChartView::PlotFrame() const
{
	BRect frame = Bounds().InsetByCopy(kPadding, kPadding);
	frame.top += LineHeight(*be_plain_font) + LineHeight(ValueFont()) + kPadding;
	return frame;
}


BPoint
ChartView::PointOf(size_t sample, float top, const BRect& plot) const
{
	// The newest value is at the right, and older ones move to the left
	const std::vector<MeasurementSeries::Sample>& samples = fSeries.Samples();
	const float step = plot.Width() / (MeasurementSeries::kMaxCount - 1);
	return BPoint(plot.right - (samples.size() - 1 - sample) * step,
		plot.bottom - static_cast<float>(samples[sample].value / top) * (plot.Height() - kLineWidth));
}


void
ChartView::Draw(BRect)
{
	const std::vector<MeasurementSeries::Sample>& samples = fSeries.Samples();
	const BRect bounds = Bounds();
	SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	SetHighColor(Colours::GridLine());
	StrokeRect(bounds);

	// The name, and beside it the age of the point under the mouse
	SetFont(be_plain_font);
	font_height height;
	GetFontHeight(&height);
	float baseline = kPadding + std::ceil(height.ascent);
	SetHighColor(Colours::Dimmed());
	float titleWidth = bounds.Width() - 2 * kPadding;
	if (fHovered > 0) {
		const double age = samples.back().seconds - samples[samples.size() - 1 - fHovered].seconds;
		const std::string text = std::to_string(std::lround(age)) + " s earlier";
		const float width = StringWidth(text.c_str());
		DrawString(text.c_str(), BPoint(bounds.right - kPadding - width, baseline));
		titleWidth -= width + kPadding;
	}
	BString title(fTitle.c_str());
	TruncateString(&title, B_TRUNCATE_END, std::max(0.0f, titleWidth));
	DrawString(title.String(), BPoint(kPadding, baseline));

	// The value
	const BFont valueFont = ValueFont();
	SetFont(&valueFont);
	SetHighUIColor(B_DOCUMENT_TEXT_COLOR);
	baseline += LineHeight(valueFont) + 2;
	DrawString(ValueText().c_str(), BPoint(kPadding, baseline));
	SetFont(be_plain_font);

	// The line of zero
	const BRect plot = PlotFrame();
	SetHighColor(Colours::GridLine());
	StrokeLine(plot.LeftBottom(), plot.RightBottom());
	if (samples.empty())
		return;

	// The top of the scale is the largest value that is shown
	double largest = 0;
	for (const MeasurementSeries::Sample& sample : samples)
		largest = std::max(largest, sample.value);
	const float top = largest > 0 ? static_cast<float>(largest) : 1;
	if (largest > 0) {
		BFont small(be_plain_font);
		small.SetSize(std::round(small.Size() * 0.85f));
		SetFont(&small);
		SetHighColor(Colours::Dimmed());
		const std::string text = "max " + fTextOf(largest);
		DrawString(text.c_str(), BPoint(bounds.right - kPadding - StringWidth(text.c_str()), baseline));
		SetFont(be_plain_font);
	}

	// The area below the line, and the line
	const rgb_color colour = Colours::Chart();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	if (samples.size() > 1) {
		BShape line;
		BShape area;
		area.MoveTo(BPoint(PointOf(0, top, plot).x, plot.bottom));
		for (size_t i = 0; i < samples.size(); i++) {
			const BPoint point = PointOf(i, top, plot);
			i == 0 ? line.MoveTo(point) : line.LineTo(point);
			area.LineTo(point);
		}
		area.LineTo(plot.RightBottom());
		area.Close();
		SetHighColor(WithAlpha(colour, 26));
		MovePenTo(B_ORIGIN);
		FillShape(&area);
		SetHighColor(colour);
		SetPenSize(kLineWidth);
		SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
		MovePenTo(B_ORIGIN);
		StrokeShape(&line);
		SetPenSize(1);
	}

	// The point under the mouse, or the newest one, with a ring that keeps it apart from the line
	const BPoint point = PointOf(samples.size() - 1 - std::max(0, fHovered), top, plot);
	if (fHovered >= 0) {
		SetHighColor(Colours::Dimmed());
		StrokeLine(BPoint(std::round(point.x), plot.top), BPoint(std::round(point.x), plot.bottom));
	}
	SetHighUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	FillEllipse(point, kPointRadius + 2, kPointRadius + 2);
	SetHighColor(colour);
	FillEllipse(point, kPointRadius, kPointRadius);
	SetDrawingMode(B_OP_COPY);
}


void
ChartView::MouseMoved(BPoint where, uint32 transit, const BMessage*)
{
	// The nearest point, wherever in the chart the mouse is
	const BRect plot = PlotFrame();
	const int count = static_cast<int>(fSeries.Samples().size());
	int hovered = -1;
	if (transit != B_EXITED_VIEW && count > 0) {
		const float step = plot.Width() / (MeasurementSeries::kMaxCount - 1);
		hovered = std::clamp(static_cast<int>(std::lround((plot.right - where.x) / step)), 0, count - 1);
	}
	if (hovered != fHovered) {
		fHovered = hovered;
		Invalidate();
	}
}

} // namespace spyhop
