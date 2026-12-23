// Tests of what the window with the value of a cell shows: JSON, XML, CSV, decoded values, changes and bytes
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/viewer/CellTextAnalysis.h"
#include "core/viewer/HexDump.h"
#include "core/viewer/LineDiff.h"
#include "core/viewer/XmlText.h"

using namespace spyhop;

namespace {

// The spans as "colour:text", with a letter for the colour
std::string
Pieces(const std::string& text, const std::vector<ColorSpan>& spans)
{
	std::string pieces;
	for (const ColorSpan& span : spans) {
		pieces += pieces.empty() ? "" : " ";
		pieces += "BNSDLPEAC"[static_cast<int>(span.color)];
		pieces += ":" + text.substr(span.start, span.length);
	}
	return pieces;
}


std::string
Json(const std::string& text)
{
	const FormattedText result = JsonText::Format(text);
	return result.text.value_or(result.error.value_or("(nothing)"));
}


std::string
Xml(const std::string& text)
{
	const FormattedText result = XmlText::Format(text);
	return result.text.value_or(result.error.value_or("(nothing)"));
}


std::string
XmlPieces(const std::string& text)
{
	return Pieces(text, XmlText::Colorize(text));
}


std::string
ToBase64(const std::string& bytes, bool isUrlSafe = false)
{
	const std::string digits = std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") + (isUrlSafe ? "-_" : "+/");
	std::string text;
	for (size_t i = 0; i < bytes.size(); i += 3) {
		unsigned bits = 0;
		for (size_t j = 0; j < 3; j++)
			bits = (bits << 8) | (i + j < bytes.size() ? static_cast<unsigned char>(bytes[i + j]) : 0);
		for (size_t j = 0; j < 4; j++) {
			if (j <= bytes.size() - i)
				text += digits[(bits >> (18 - 6 * j)) & 63];
			else if (!isUrlSafe)
				text += '=';
		}
	}
	return text;
}


// 2026-11-17 12:00:00
constexpr std::chrono::sys_seconds kNow = std::chrono::sys_days(std::chrono::year(2026) / 11 / 17) + std::chrono::hours(12);


std::string
Token(const std::string& header, const std::string& payload)
{
	return ToBase64(header, true) + "." + ToBase64(payload, true) + "." + ToBase64(std::string(32, '\0'), true);
}


DecodedValue
Decode(const std::string& text)
{
	const std::optional<DecodedValue> value = ValueDecoder::Decode(text, kNow);
	REQUIRE(value);
	return *value;
}


bool
Contains(const std::string& text, const std::string& wanted)
{
	return text.find(wanted) != std::string::npos;
}

} // namespace


TEST_CASE("JSON is formatted with two blanks of indentation")
{
	CHECK(Json("{\"name\":\"key\",\"enabled\":true}") == "{\n  \"name\": \"key\",\n  \"enabled\": true\n}");
	CHECK(Json("  \n[1,{\"a\":[null,false]}]") == "[\n  1,\n  {\n    \"a\": [\n      null,\n      false\n    ]\n  }\n]");
	CHECK(Json("[[],{},[{}]]") == "[\n  [],\n  {},\n  [\n    {}\n  ]\n]");

	// MySQL writes JSON in its own way, MariaDB gives it back as it was stored
	CHECK(Json("{\"a\": 1, \"b\": [2, 3]}") == Json("{ \"a\":1,\n \"b\":[2,3] }"));
	CHECK(Json("[1.0,1e10,12345678901234567890,-0.5]") == "[\n  1.0,\n  1e10,\n  12345678901234567890,\n  -0.5\n]");
}


TEST_CASE("JSON: escapes become characters when they can be shown")
{
	CHECK(Json("[\"caf\\u00e9 <b> \\ud83d\\uDE00 \\/\"]") == "[\n  \"café <b> 😀 /\"\n]");
	CHECK(Json("[\"café 😀\"]") == "[\n  \"café 😀\"\n]");
	CHECK(Json("[\"\\u0000 \\u0022 \\n \\\\uD83D \\ud83d!\"]") == "[\n  \"\\u0000 \\u0022 \\n \\\\uD83D \\ud83d!\"\n]");
}


TEST_CASE("JSON: other text is nothing, and broken JSON says where")
{
	for (const std::string text : { "", "   ", "123", "\"abc\"", "true", "null", "sk-proj-plain text value" })
		CHECK(Json(text) == "(nothing)");
	CHECK(Json("{\n  a: 1\n}") == "Not valid JSON: line 2, position 3.");
	CHECK(Json("[1, 2,]") == "Not valid JSON: line 1, position 7.");
	for (const std::string text : { "{\"a\": 1", "{\"a\": 1} trailing", "{\"a\": 1 /* comment */}", "[01]", "[1.]", "[\"\\x\"]",
			"[\"open]", "{\"a\" 1}", "[1 2]", "[tru]", "[-]", "{", "[\"a\nb\"]", "[1}" }) {
		CAPTURE(text);
		CHECK(Json(text).starts_with("Not valid JSON: "));
	}

	// Very deep text must not use up the stack or the memory
	CHECK(Json(std::string(200000, '[')) == "This JSON is nested too deeply to be shown.");
	CHECK(JsonText::Format(std::string(200, '[') + std::string(200, ']')).text);
}


TEST_CASE("JSON is coloured")
{
	const auto pieces = [](const std::string& text) { return Pieces(text, JsonText::Colorize(text)); };
	CHECK(pieces("{\"name\": \"key\", \"count\": 12, \"on\": true}")
		== "B:{ N:\"name\" P:: S:\"key\" P:, N:\"count\" P:: D:12 P:, N:\"on\" P:: L:true B:}");
	CHECK(pieces("[\"a\", null, -1.5e-3]\n{\"k\"\n  : [] }") == "B:[ S:\"a\" P:, L:null P:, D:-1.5e-3 B:] B:{ N:\"k\" P:: B:[ B:] B:}");
	CHECK(pieces("{\"say\": \"he said \\\"{hi}\\\": ok\\\\\"}") == "B:{ N:\"say\" P:: S:\"he said \\\"{hi}\\\": ok\\\\\" B:}");
	CHECK(pieces("[\"open\n1]") == "B:[ S:\"open D:1 B:]");
	CHECK(pieces("nullable truest falsey abc").empty());
}


TEST_CASE("XML is formatted, and text stays on its line")
{
	CHECK(Xml("<?xml version=\"1.0\" encoding=\"utf-8\"?><order id='7'><item qty=\"2\">Tea &amp; milk</item><note/></order>")
		== "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<order id=\"7\">\n  <item qty=\"2\">Tea &amp; milk</item>\n  <note />\n</order>");
	CHECK(Xml("<!-- c -->\n<a>\n    <b>x</b>\n</a>\n") == "<!-- c -->\n<a>\n  <b>x</b>\n</a>");
	CHECK(Xml("<p>one <b>two</b> three</p>") == "<p>one <b>two</b> three</p>");
	CHECK(Xml("<a><![CDATA[<raw>]]></a>") == "<a><![CDATA[<raw>]]></a>");
	CHECK(Xml("<a></a>") == "<a />");
	CHECK(Xml("<!DOCTYPE a [<!ELEMENT a ANY>]><a t='say \"hi\"'/>") == "<a t=\"say &quot;hi&quot;\" />");
	for (const std::string text : { "", "plain text", "{\"a\":1}" })
		CHECK(Xml(text) == "(nothing)");
}


TEST_CASE("XML: what is wrong is said, and nothing outside the text is read")
{
	CHECK(Xml("<a><b></a>") == "Not valid XML: the element \"b\" is closed by \"</a\" (line 1, position 7).");
	for (const std::string text : { "<a></a><b></b>", "<a>", "</a>", "<a b></a>", "<a b=1/>", "<a b='1' b='2'/>", "<a>&nbsp;</a>",
			"<a>x & y</a>", "<a/>text", "<!-- open", "<1/>", "< a/>", "<a", "<!-- only a comment -->",
			"<?xml version=\"1.0\"?><!DOCTYPE a [<!ENTITY x SYSTEM \"file:///etc/passwd\">]><a>&x;</a>" }) {
		CAPTURE(text);
		CHECK(Xml(text).starts_with("Not valid XML: "));
	}
	std::string deep;
	for (int i = 0; i < 50000; i++)
		deep += "<a>";
	CHECK(Xml(deep).starts_with("Not valid XML: the elements are nested too deeply"));
}


TEST_CASE("XML is coloured")
{
	CHECK(XmlPieces("<item qty=\"2\">Tea &amp; milk</item>") == "P:< E:item A:qty P:= S:\"2\" P:> L:&amp; P:</ E:item P:>");
	CHECK(XmlPieces("<?xml version='1.0'?><!-- note --><x:a b='1'/><![CDATA[<raw>]]>")
		== "P:<? E:xml A:version P:= S:'1.0' P:?> C:<!-- note --> P:< E:x:a A:b P:= S:'1' P:/> P:<![CDATA[ P:]]>");
	CHECK(XmlPieces("<a attr=\"open") == "P:< E:a A:attr P:= S:\"open");
	CHECK(XmlPieces("a & b; c").empty());
}


TEST_CASE("CSV is read with the separator that fits")
{
	const auto parse = [](const std::string& text) {
		const std::optional<CsvTable> table = CsvTable::Parse(text);
		if (!table)
			return std::string("(nothing)");
		std::string result = table->SeparatorName();
		for (const auto& row : table->rows) {
			result += " /";
			for (const std::string& field : row)
				result += " " + field + ".";
		}
		return result;
	};
	CHECK(parse("id,name\n1,Ada\n2,Alan") == "comma / id. name. / 1. Ada. / 2. Alan.");
	CHECK(parse("a;b;c\n1;2;3") == "semicolon / a. b. c. / 1. 2. 3.");
	CHECK(parse("a\tb\n1\t2") == "tab / a. b. / 1. 2.");
	CHECK(parse("price;qty\n1,5;2\n2,25;4") == "semicolon / price. qty. / 1,5. 2. / 2,25. 4.");
	CHECK(parse("n,t\r\n\"Smith, J\",\"said \"\"hi\"\"\r\nthen left\"\r\nx,\"\"")
		== "comma / n. t. / Smith, J. said \"hi\"\r\nthen left. / x. .");
	CHECK(parse("a,b\n1,2\n\n  \n") == "comma / a. b. / 1. 2.");
	CHECK(parse("a,b\r1,2") == "comma / a. b. / 1. 2.");
	for (const std::string text : { "", "a,b", "just text\nmore text", "a,b\n1,2,3", "a,b\n\n1,2", "a,\"b\n1,2", "a,b\"c\n1,2",
			"a,\"b\"c\n1,2", "{\"a\":1,\"b\":2}", "{\n  \"a\": 1,\n  \"b\": 2\n}", "\na,b" }) {
		CAPTURE(text);
		CHECK(parse(text) == "(nothing)");
	}
}


TEST_CASE("CSV becomes a table for the grid")
{
	const CsvTable table = *CsvTable::Parse("id, ,name\n1,2,3\n4,5,6");
	const auto plain = table.ToResultSet(false);
	CHECK(plain->RowCount() == 3);
	CHECK(plain->Columns()[2].name == "Column 3");
	const auto withHeader = table.ToResultSet(true);
	CHECK(withHeader->RowCount() == 2);
	CHECK(withHeader->Columns()[0].name == "id");
	CHECK(withHeader->Columns()[1].name == "Column 2");
	CHECK(withHeader->Cell(1, 2) == "6");
}


TEST_CASE("Changes are shown line by line")
{
	const LineDiff diff = LineDiff::Compute("one\ntwo\nthree", "one\n2\nthree\nfour");
	CHECK(diff.text == "  one\n- two\n+ 2\n  three\n+ four");
	CHECK(diff.Summary() == "2 lines added, 1 line removed.");
	CHECK(diff.lineKinds[1] == LineDiff::Kind::Removed);
	CHECK(LineDiff::Compute("a\nb", "a\nb").Summary() == "No changes.");

	// Lines that moved are matched
	const LineDiff moved = LineDiff::Compute("a\nb\nc\nd\ne", "a\nc\nb\nd\ne");
	CHECK(moved.addedCount == 1);
	CHECK(moved.removedCount == 1);
	CHECK(LineDiff::Compute("", "x\ny").addedCount == 2);
	CHECK(LineDiff::Compute("x\ny", "").removedCount == 2);

	// Too many changes to compare them all
	std::string oldText;
	std::string newText;
	for (int i = 0; i < 3000; i++) {
		oldText += (i > 0 ? "\nold " : "old ") + std::to_string(i);
		newText += (i > 0 ? "\nnew " : "new ") + std::to_string(i);
	}
	const LineDiff huge = LineDiff::Compute(oldText, newText);
	CHECK(huge.isApproximate);
	CHECK(huge.addedCount == 3000);
	CHECK(huge.removedCount == 3000);
	CHECK(huge.Summary().starts_with("3,000 lines added, 3,000 lines removed. (Too many changes"));
}


TEST_CASE("The quick check for changes agrees with the full one")
{
	const std::vector<std::tuple<std::string, std::string, bool>> cases = { { "a\nb", "a\nb", true },
		{ "a\r\nb", "a\nb", true }, { "a\rb", "a\r\nb", true }, { "", "", true }, { "a\nb", "a\nc", false },
		{ "a\nb", "a\n\nb", false }, { "a\r\n", "a", false }, { "ab", "a", false } };
	for (const auto& [first, second, isSame] : cases) {
		CHECK(LineDiff::HasSameLines(first, second) == isSame);
		CHECK(LineDiff::Compute(first, second).HasChanges() == !isSame);
	}
}


TEST_CASE("Bytes are shown as numbers and characters")
{
	const HexDump dump = HexDump::Format(std::string("Hello world\n\0\1\2\3\xff", 17));
	CHECK(dump.text == "00000000  48 65 6C 6C 6F 20 77 6F  72 6C 64 0A 00 01 02 03  |Hello world.....|\n"
		"00000010  FF                                                |.|");
	CHECK_FALSE(dump.IsCut());
	CHECK(Pieces(dump.text, dump.spans) == "P:00000000 S:Hello world..... P:00000010 S:.");
	const HexDump cut = HexDump::Format(std::string(100, 'x'), 32);
	CHECK(cut.IsCut());
	CHECK(cut.shownByteCount == 32);
	CHECK(cut.totalByteCount == 100);
}


TEST_CASE("Pictures are recognized by their first bytes")
{
	CHECK(PictureFormat("\x89PNG\r\n\x1a\n") == "PNG");
	CHECK(PictureFormat("\xff\xd8\xff\xe0") == "JPEG");
	CHECK(PictureFormat("GIF89a") == "GIF");
	CHECK(PictureFormat(std::string("RIFF\0\0\0\0WEBP", 12)) == "WebP");
	CHECK(PictureFormat("\x01\x02\x03\x04").empty());
	CHECK(PictureFormat("").empty());
}


TEST_CASE("Decode: a web token shows its parts and times")
{
	const auto seconds = [](std::chrono::sys_seconds time) { return std::to_string(time.time_since_epoch().count()); };
	const DecodedValue value = Decode(Token("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", "{\"sub\":\"42\",\"exp\":"
		+ seconds(kNow + std::chrono::days(14)) + ",\"iat\":" + seconds(kNow - std::chrono::days(3)) + "}"));
	CHECK(value.kind == DecodedValue::Kind::WebToken);
	CHECK(value.summary == "JWT signed with HS256, exp 2026-12-01 12:00:00 (expires in 14 days). The signature is not checked.");
	CHECK(value.text.starts_with("Header\n{\n  \"alg\": \"HS256\",\n  \"typ\": \"JWT\"\n}\n\nPayload\n{\n  \"sub\": \"42\","));
	CHECK(value.text.ends_with("\n\nTimes (UTC)\nexp = 2026-12-01 12:00:00 (expires in 14 days)\n"
		"iat = 2026-11-14 12:00:00 (3 days ago)\n\nSignature\n32 bytes, not checked"));
	const std::string pieces = Pieces(value.text, value.spans);
	CHECK(pieces.starts_with("C:Header B:{ N:\"alg\" P:: S:\"HS256\""));
	CHECK(Contains(pieces, " C:Payload B:{ N:\"sub\""));
	CHECK(Contains(pieces, " N:iat P:= S:2026-11-14 12:00:00 (3 days ago) C:Signature"));

	const std::string expired = Token("{\"alg\":\"RS256\"}", "{\"exp\":" + seconds(kNow - std::chrono::hours(5)) + "}");
	CHECK(Contains(Decode("Bearer " + expired).summary, "(expired 5 hours ago)"));

	// A time far outside of what a clock can hold
	CHECK_FALSE(Contains(Decode(Token("{}", "{\"exp\":99999999999999}")).text, "Times"));
	CHECK(Contains(Decode(Token("{}", "{\"exp\":253402300799}")).text, "exp = 9999-12-31 23:59:59"));
}


TEST_CASE("Decode: web addresses and their parameters")
{
	const DecodedValue query = Decode("https://example.com/search?q=caf%C3%A9+au+lait&page=2&empty");
	CHECK(query.summary == "URL-encoded text with 3 parameters.");
	CHECK(query.text == "Address\nhttps://example.com/search\n\nParameters\nq = café au lait\npage = 2\nempty = ");
	CHECK(Decode("a%20b%2Fc+d").text == "a b/c+d");
	CHECK(Decode("x=1&y=%41").text == "Parameters\nx = 1\ny = A");

	// Escapes that are no UTF-8 stay
	CHECK_FALSE(ValueDecoder::Decode("100%ff", kNow));
}


TEST_CASE("Decode: Base64 with text, JSON, XML, a picture and other bytes")
{
	CHECK(Decode(ToBase64("Hello, world! This is text.")).text == "Hello, world! This is text.");
	CHECK(Decode(ToBase64("Hello, world! This is text.")).summary == "Base64: text, 27 bytes.");
	CHECK(Decode(ToBase64("{\"a\":[1,2]}")).summary == "Base64: JSON, 11 bytes.");
	CHECK(Contains(Decode(ToBase64("{\"a\":[1,2]}")).text, "\"a\": ["));
	CHECK(Decode(ToBase64("<a><b>1</b></a>")).text == "<a>\n  <b>1</b>\n</a>");

	const std::string picture("\x89PNG\r\n\x1a\n\0\0\0\r\1\2\3\4", 16);
	CHECK(Decode(ToBase64(picture)).picture == picture);
	CHECK(Decode(ToBase64(picture)).summary == "Base64: a PNG picture, 16 bytes.");

	std::string bytes;
	for (int i = 0; i < 48; i++)
		bytes += static_cast<char>(i * 37 + 200);
	CHECK(Decode(ToBase64(bytes)).summary == "Base64: binary data, 48 bytes.");
	CHECK(Decode(ToBase64(bytes)).text.starts_with("00000000  C8 "));

	// Split over lines, and the kind for web addresses
	CHECK(Decode("SGVsbG8sIHdv\ncmxkIQ==").text == "Hello, world!");
	CHECK(Contains(ToBase64("subject???data", true), "_"));
	CHECK(Decode(ToBase64("subject???data", true)).text == "subject???data");
}


TEST_CASE("Decode: ordinary text is left alone")
{
	for (const std::string text : { "", "   ", "Password", "hello world", "{\"a\":1}", "12345678", "eyJub3QiOiJhIHRva2VuIn0.x" }) {
		CAPTURE(text);
		CHECK_FALSE(ValueDecoder::Decode(text, kNow));
	}
	for (const std::string text : { "eyJhbGciOiJIUzI1NiJ9.e30.", "a=1&b=2", "a%20b", "SGVsbG8=" })
		CHECK(ValueDecoder::MightDecode(text));
	for (const std::string text : { "hello world", "{\"a\":1}", "" })
		CHECK_FALSE(ValueDecoder::MightDecode(text));
}


TEST_CASE("The text of a cell is looked at in every way")
{
	const CellTextAnalysis json = CellTextAnalysis::Analyze("{\"a\":1}", kNow);
	CHECK(json.json.text);
	CHECK_FALSE(json.csv);
	CHECK_FALSE(json.xml.error);
	const CellTextAnalysis csv = CellTextAnalysis::Analyze("a,b\n1,2", kNow);
	CHECK(csv.csv);
	CHECK_FALSE(csv.json.text);
	CHECK(CellTextAnalysis::Analyze("{\"a\":", kNow).json.error);
	CHECK(CellTextAnalysis::MightBeSomething("a,b\n1,2"));
	CHECK_FALSE(CellTextAnalysis::MightBeSomething("hello there"));

	// About 4 MB
	std::string large = "[";
	for (int i = 0; i < 40000; i++)
		large += (i > 0 ? "," : "") + ("{\"id\":" + std::to_string(i)) + ",\"name\":\"item\",\"tags\":[\"x\",\"y\"],\"on\":true}";
	const CellTextAnalysis analysis = CellTextAnalysis::Analyze(large + "]", kNow);
	REQUIRE(analysis.json.text);
	CHECK(std::count_if(analysis.json.spans.begin(), analysis.json.spans.end(), [&](const ColorSpan& span) {
		return (*analysis.json.text)[span.start] == '{';
	}) == 40000);
}
