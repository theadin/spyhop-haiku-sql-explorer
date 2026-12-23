#include "app/viewer/PictureView.h"

#include <DataIO.h>
#include <TranslationUtils.h>

#include <algorithm>
#include <cmath>

namespace spyhop {

PictureView::PictureView(const char* name)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
	SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	SetExplicitMinSize(BSize(60, 60));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
}


std::shared_ptr<BBitmap>
PictureView::Read(std::string_view bytes)
{
	BMemoryIO input(bytes.data(), bytes.size());
	std::shared_ptr<BBitmap> picture(BTranslationUtils::GetBitmap(&input));
	return picture != nullptr && picture->IsValid() ? picture : nullptr;
}


void
PictureView::SetPicture(std::shared_ptr<BBitmap> picture)
{
	fPicture = std::move(picture);
	Invalidate();
}


void
PictureView::Draw(BRect)
{
	if (fPicture == nullptr)
		return;

	// Never larger than it is
	const BRect source = fPicture->Bounds();
	const float width = source.Width() + 1;
	const float height = source.Height() + 1;
	const BRect bounds = Bounds().InsetByCopy(8, 8);
	const float scale = std::min({ 1.0f, (bounds.Width() + 1) / width, (bounds.Height() + 1) / height });
	const float shownWidth = std::max(1.0f, std::floor(width * scale));
	const float shownHeight = std::max(1.0f, std::floor(height * scale));
	const BPoint leftTop(std::floor(bounds.left + (bounds.Width() + 1 - shownWidth) / 2),
		std::floor(bounds.top + (bounds.Height() + 1 - shownHeight) / 2));

	// The background shows through the transparent parts
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	DrawBitmap(fPicture.get(), source, BRect(leftTop, leftTop + BPoint(shownWidth - 1, shownHeight - 1)),
		scale < 1 ? B_FILTER_BITMAP_BILINEAR : 0);
	SetDrawingMode(B_OP_COPY);
}

} // namespace spyhop
