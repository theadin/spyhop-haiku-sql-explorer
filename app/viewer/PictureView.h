#pragma once

#include <Bitmap.h>
#include <View.h>

#include <memory>
#include <string_view>

namespace spyhop {

// Shows a picture in the middle, made smaller when it does not fit
class PictureView : public BView {
public:
	explicit PictureView(const char* name);

	// Reads a picture with Haiku's translators, on any thread. Null when it cannot be read.
	static std::shared_ptr<BBitmap> Read(std::string_view bytes);

	void SetPicture(std::shared_ptr<BBitmap> picture);
	const BBitmap* Picture() const { return fPicture.get(); }

	void Draw(BRect updateRect) override;

private:
	std::shared_ptr<BBitmap> fPicture;
};

} // namespace spyhop
