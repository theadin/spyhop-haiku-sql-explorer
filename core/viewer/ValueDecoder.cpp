#include "core/viewer/ValueDecoder.h"

#include <nlohmann/json.hpp>

#include <algorithm>

#include "core/text/Ascii.h"
#include "core/text/ByteSize.h"
#include "core/text/UtcTime.h"
#include "core/text/Utf8.h"
#include "core/viewer/HexDump.h"
#include "core/viewer/JsonText.h"
#include "core/viewer/XmlText.h"

namespace spyhop::ValueDecoder {

namespace {

// How many bytes of decoded data are shown as numbers
constexpr size_t kMaxHexByteCount = 64 * 1024;

// Shorter text is not tried, because short words decode to something by chance
constexpr size_t kMinBase64Length = 8;

constexpr size_t kNone = std::string_view::npos;


// Builds the decoded text line by line, with its colours
class Display {
public:
	explicit Display(DecodedValue& value) : fValue(value) {}

	void AddLine(std::string_view text)
	{
		if (!fValue.text.empty())
			fValue.text += '\n';
		fValue.text += text;
	}

	void AddHeading(std::string_view text)
	{
		// With an empty line before it
		if (!fValue.text.empty())
			AddLine("");
		AddLine(text);
		AddSpan(CodeColor::Comment, text.size());
	}

	void AddFormatted(const FormattedText& formatted)
	{
		AddLine(*formatted.text);
		const size_t start = fValue.text.size() - formatted.text->size();
		for (const ColorSpan& span : formatted.spans)
			fValue.spans.push_back({ span.color, span.start + start, span.length });
	}

	void AddPair(std::string_view name, std::string_view value)
	{
		AddLine(name);
		AddSpan(CodeColor::PropertyName, name.size());
		fValue.text += " =";
		AddSpan(CodeColor::Punctuation, 1);
		fValue.text += ' ';
		fValue.text += value;
		AddSpan(CodeColor::String, value.size());
	}

private:
	// Colours the end of the text
	void AddSpan(CodeColor color, size_t length)
	{
		fValue.spans.push_back({ color, fValue.text.size() - length, length });
	}

	DecodedValue& fValue;
};


// ---- Base64 ----


// The value of a character, or -1. "-" and "_" are "+" and "/" of the kind for web addresses.
int
Base64Digit(char character)
{
	if (character >= 'A' && character <= 'Z')
		return character - 'A';
	if (character >= 'a' && character <= 'z')
		return character - 'a' + 26;
	if (Ascii::IsDigit(character))
		return character - '0' + 52;
	return character == '+' || character == '-' ? 62 : character == '/' || character == '_' ? 63 : -1;
}


// The bytes of Base64 without its "=" at the end, or nothing when it is not valid
std::optional<std::string>
FromBase64(std::string_view text)
{
	if (text.size() % 4 == 1)
		return std::nullopt;
	std::string bytes;
	bytes.reserve(text.size() * 3 / 4);
	unsigned bits = 0;
	int bitCount = 0;
	for (const char character : text) {
		const int digit = Base64Digit(character);
		if (digit < 0)
			return std::nullopt;
		bits = (bits << 6) | digit;
		bitCount += 6;
		if (bitCount >= 8) {
			bitCount -= 8;
			bytes += static_cast<char>((bits >> bitCount) & 0xff);
		}
	}
	return bytes;
}


// At least 95 % of the characters can be shown
bool
IsReadable(std::string_view text)
{
	size_t characterCount = 0;
	size_t controlCount = 0;
	size_t position = 0;
	while (position < text.size()) {
		const int character = Utf8::ReadCharacter(text, position);
		if (character < 0)
			return false;
		const bool isControl = (character < ' ' && character != '\t' && character != '\r' && character != '\n')
			|| (character >= 0x7f && character < 0xa0);
		characterCount++;
		controlCount += isControl ? 1 : 0;
	}
	return characterCount > 0 && controlCount * 20 <= characterCount;
}


std::optional<DecodedValue>
DecodeBase64(std::string_view text)
{
	// It may be split over lines
	std::string compact;
	std::copy_if(text.begin(), text.end(), std::back_inserter(compact), [](char c) { return !Ascii::IsSpace(c); });
	if (compact.size() < kMinBase64Length)
		return std::nullopt;

	// The standard kind is filled up with "=" to a multiple of four; the kind for web addresses is not
	const size_t length = compact.find_last_not_of('=') + 1;
	const bool hasPadding = length < compact.size();
	const bool isStandard = compact.size() % 4 == 0 && compact.size() - length <= 2 && compact.find_first_of("-_") == kNone;
	if (!isStandard && (hasPadding || compact.find_first_of("+/") != kNone))
		return std::nullopt;
	const std::optional<std::string> bytes = FromBase64(std::string_view(compact).substr(0, length));
	if (!bytes || bytes->empty())
		return std::nullopt;

	DecodedValue value;
	const std::string name = isStandard ? "Base64" : "URL-safe Base64";
	const std::string size = ByteSize::Format(bytes->size());
	if (const std::string format = PictureFormat(*bytes); !format.empty()) {
		value.summary = name + ": a " + format + " picture, " + size + ".";
		value.picture = *bytes;
		return value;
	}

	// Text, which can be JSON or XML
	if (IsReadable(*bytes)) {
		std::string kind = "JSON";
		FormattedText formatted = JsonText::Format(*bytes);
		if (!formatted.text) {
			kind = "XML";
			formatted = XmlText::Format(*bytes);
		}
		if (!formatted.text) {
			kind = "text";
			formatted = { *bytes, {}, std::nullopt };
		}
		value.summary = name + ": " + kind + ", " + size + ".";
		value.text = std::move(*formatted.text);
		value.spans = std::move(formatted.spans);
		return value;
	}

	// Other bytes only when the text is long and looks random
	const bool looksRandom = compact.size() >= 32 && std::any_of(compact.begin(), compact.end(), Ascii::IsDigit)
		&& std::any_of(compact.begin(), compact.end(), [](char c) { return c >= 'A' && c <= 'Z'; })
		&& std::any_of(compact.begin(), compact.end(), [](char c) { return c >= 'a' && c <= 'z'; });
	if (!looksRandom)
		return std::nullopt;
	HexDump dump = HexDump::Format(*bytes, kMaxHexByteCount);
	value.summary = name + ": binary data, " + size
		+ (dump.IsCut() ? " (the first " + ByteSize::Format(dump.shownByteCount) + " shown)" : "") + ".";
	value.text = std::move(dump.text);
	value.spans = std::move(dump.spans);
	return value;
}


// ---- JSON Web Tokens ----


// "in 3 days", "5 hours ago" or "now"
std::string
DistanceText(std::chrono::seconds distance)
{
	const int64_t seconds = std::abs(distance.count());
	const std::string amount = seconds >= 2 * 86400 ? std::to_string(seconds / 86400) + " days"
		: seconds >= 2 * 3600 ? std::to_string(seconds / 3600) + " hours"
		: seconds >= 2 * 60 ? std::to_string(seconds / 60) + " minutes" : "";
	if (amount.empty())
		return "now";
	return distance.count() > 0 ? "in " + amount : amount + " ago";
}


// A time in the token, such as "2026-01-02 03:04:05 (expires in 3 days)"
std::optional<std::string>
TimeText(const nlohmann::json& payload, const std::string& claim, std::chrono::sys_seconds now)
{
	const auto found = payload.find(claim);
	if (found == payload.end() || !found->is_number_integer())
		return std::nullopt;
	const int64_t seconds = found->get<int64_t>();
	if (seconds <= -62135596800 || seconds >= 253402300800)
		return std::nullopt;
	const std::chrono::sys_seconds time{ std::chrono::seconds(seconds) };
	const std::string meaning = claim != "exp" ? "" : time <= now ? "expired " : "expires ";
	return UtcTime::ToDateTimeText(time) + " (" + meaning + DistanceText(time - now) + ")";
}


std::optional<DecodedValue>
DecodeWebToken(std::string_view text, std::chrono::sys_seconds now)
{
	// As copied from an Authorization header
	if (Ascii::StartsWithIgnoreCase(text, "Bearer "))
		text = Ascii::Trim(text.substr(7));

	// Three parts, and the first two are JSON objects
	const size_t firstDot = text.find('.');
	const size_t secondDot = firstDot == kNone ? kNone : text.find('.', firstDot + 1);
	if (secondDot == kNone || text.find_first_of("+/=", 0) != kNone)
		return std::nullopt;
	const std::optional<std::string> header = FromBase64(text.substr(0, firstDot));
	const std::optional<std::string> payload = FromBase64(text.substr(firstDot + 1, secondDot - firstDot - 1));
	const std::optional<std::string> signature = FromBase64(text.substr(secondDot + 1));
	if (!header || !payload || !signature || !Utf8::IsValid(*header) || !Utf8::IsValid(*payload))
		return std::nullopt;
	const FormattedText shownHeader = JsonText::Format(*header);
	const FormattedText shownPayload = JsonText::Format(*payload);
	const nlohmann::json headerJson = nlohmann::json::parse(*header, nullptr, false);
	const nlohmann::json payloadJson = nlohmann::json::parse(*payload, nullptr, false);
	if (!shownHeader.text || !shownPayload.text || !headerJson.is_object() || !payloadJson.is_object())
		return std::nullopt;

	DecodedValue value;
	value.kind = DecodedValue::Kind::WebToken;
	Display display(value);
	display.AddHeading("Header");
	display.AddFormatted(shownHeader);
	display.AddHeading("Payload");
	display.AddFormatted(shownPayload);
	bool hasTimes = false;
	for (const std::string claim : { "exp", "iat", "nbf" }) {
		if (const std::optional<std::string> time = TimeText(payloadJson, claim, now)) {
			if (!hasTimes)
				display.AddHeading("Times (UTC)");
			hasTimes = true;
			display.AddPair(claim, *time);
		}
	}
	display.AddHeading("Signature");
	display.AddLine(signature->empty() ? "none (an unsigned token)" : std::to_string(signature->size()) + " bytes, not checked");

	value.summary = "JWT";
	if (const auto algorithm = headerJson.find("alg"); algorithm != headerJson.end() && algorithm->is_string())
		value.summary += " signed with " + algorithm->get<std::string>();
	if (const std::optional<std::string> expiry = TimeText(payloadJson, "exp", now))
		value.summary += ", exp " + *expiry;
	value.summary += ". The signature is not checked.";
	return value;
}


// ---- URL-encoded text ----


// The byte of a %XX escape at a position, or -1
int
EscapeAt(std::string_view text, size_t position)
{
	if (position + 2 >= text.size() || text[position] != '%')
		return -1;
	int byte = 0;
	for (const char digit : text.substr(position + 1, 2)) {
		const char lower = Ascii::ToLower(digit);
		if (!Ascii::IsDigit(lower) && (lower < 'a' || lower > 'f'))
			return -1;
		byte = byte * 16 + (Ascii::IsDigit(lower) ? lower - '0' : lower - 'a' + 10);
	}
	return byte;
}


// Text whose escapes are not UTF-8 stays as it is
std::string
Unescape(std::string_view text, bool isPlusBlank)
{
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		if (const int byte = EscapeAt(text, i); byte >= 0) {
			result += static_cast<char>(byte);
			i += 2;
		} else {
			result += text[i] == '+' && isPlusBlank ? ' ' : text[i];
		}
	}
	return Utf8::IsValid(result) ? result : std::string(text);
}


std::optional<DecodedValue>
DecodeUrl(std::string_view text)
{
	bool hasEscapes = false;
	for (size_t i = text.find('%'); i != kNone && !hasEscapes; i = text.find('%', i + 1))
		hasEscapes = EscapeAt(text, i) >= 0;
	const bool hasQuery = text.find('=') != kNone && text.find_first_of("&?") != kNone;
	if ((!hasEscapes && !hasQuery) || std::any_of(text.begin(), text.end(), Ascii::IsSpace))
		return std::nullopt;

	DecodedValue value;
	value.kind = DecodedValue::Kind::UrlEncoded;
	Display display(value);
	const size_t questionMark = text.find('?');
	if (questionMark == kNone && !hasQuery) {
		value.text = Unescape(text, false);
		value.summary = "URL-encoded text.";
		return value.text == text ? std::nullopt : std::optional(value);
	}

	// The address, and a line for each parameter
	if (questionMark != kNone && questionMark > 0) {
		display.AddHeading("Address");
		display.AddLine(Unescape(text.substr(0, questionMark), false));
	}
	display.AddHeading("Parameters");
	std::string_view query = questionMark == kNone ? text : text.substr(questionMark + 1);
	int count = 0;
	while (!query.empty()) {
		const std::string_view parameter = query.substr(0, query.find('&'));
		query.remove_prefix(std::min(query.size(), parameter.size() + 1));
		if (parameter.empty())
			continue;
		const size_t equals = std::min(parameter.find('='), parameter.size());
		display.AddPair(Unescape(parameter.substr(0, equals), true),
			Unescape(parameter.substr(std::min(equals + 1, parameter.size())), true));
		count++;
	}
	value.summary = "URL-encoded text with " + std::to_string(count) + (count == 1 ? " parameter." : " parameters.");
	return value;
}

} // namespace


bool
MightDecode(std::string_view text)
{
	const std::string_view trimmed = Ascii::Trim(text);
	if (trimmed.starts_with("eyJ") || trimmed.starts_with("Bearer eyJ"))
		return true;
	const std::string_view head = trimmed.substr(0, 4096);
	return head.find('%') != kNone || (head.find('=') != kNone && head.find_first_of("&?") != kNone)
		|| (trimmed.size() >= kMinBase64Length && head.find_first_of(" \t<>{}[]\"',;:") == kNone);
}


std::optional<DecodedValue>
Decode(std::string_view text, std::chrono::sys_seconds now)
{
	const std::string_view trimmed = Ascii::Trim(text);
	if (trimmed.empty())
		return std::nullopt;
	if (std::optional<DecodedValue> token = DecodeWebToken(trimmed, now))
		return token;
	if (std::optional<DecodedValue> url = DecodeUrl(trimmed))
		return url;
	return DecodeBase64(trimmed);
}

} // namespace spyhop::ValueDecoder
