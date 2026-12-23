#include "core/model/ConnectionProfile.h"

#include <random>

#include "core/text/Ascii.h"

namespace spyhop {

const char*
ToText(SslMode mode)
{
	switch (mode) {
		case SslMode::None:
			return "None";
		case SslMode::Preferred:
			return "Preferred";
		case SslMode::Required:
			break;
		case SslMode::VerifyCA:
			return "VerifyCA";
		case SslMode::VerifyFull:
			return "VerifyFull";
	}
	return "Required";
}


SslMode
SslModeFromText(const std::string& text)
{
	for (const SslMode mode : { SslMode::None, SslMode::Preferred, SslMode::VerifyCA, SslMode::VerifyFull }) {
		if (Ascii::EqualsIgnoreCase(text, ToText(mode)))
			return mode;
	}

	// Another name for None in the driver of the C# app
	return Ascii::EqualsIgnoreCase(text, "Disabled") ? SslMode::None : SslMode::Required;
}


std::string
ConnectionProfile::Summary() const
{
	return userName + "@" + host + ":" + std::to_string(port);
}


ConnectionProfile
ConnectionProfile::Duplicate() const
{
	ConnectionProfile copy = *this;
	copy.id = NewId();
	copy.name += " (copy)";
	return copy;
}


std::string
ConnectionProfile::NewId()
{
	static constexpr char kHexDigits[] = "0123456789abcdef";
	std::random_device random;
	std::uniform_int_distribution<int> digit(0, 15);

	// x is any digit. The fixed 4 and the y (8 to b) mark a random GUID.
	std::string id = "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx";
	for (char& character : id) {
		if (character == 'x')
			character = kHexDigits[digit(random)];
		else if (character == 'y')
			character = kHexDigits[8 + digit(random) % 4];
	}
	return id;
}

} // namespace spyhop
