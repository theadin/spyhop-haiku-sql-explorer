#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/viewer/CodeColor.h"

namespace spyhop {

// What an encoded value holds
struct DecodedValue {
	enum class Kind {
		WebToken,		// a JSON Web Token
		UrlEncoded,		// %XX escapes or parameters
		Base64
	};

	Kind kind = Kind::Base64;
	// One line about it, such as "Base64: JSON, 12 bytes."
	std::string summary;
	// Empty for a picture
	std::string text;
	std::vector<ColorSpan> spans;
	// The bytes of a picture, otherwise empty
	std::string picture;
};


// Decodes what people keep in text columns: JSON Web Tokens (also behind "Bearer "), URL-encoded text and Base64. Nothing
// is sent anywhere, and the signature of a token is not checked.
namespace ValueDecoder {

// A quick look at the start of the text
bool MightDecode(std::string_view text);

// Nothing when there is nothing to decode. Plain words are not taken for Base64: the bytes must be readable text or a
// picture, or the value must be long and look random. The time is for "expires in 3 days".
std::optional<DecodedValue> Decode(std::string_view text, std::chrono::sys_seconds now);

} // namespace ValueDecoder

} // namespace spyhop
