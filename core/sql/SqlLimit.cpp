#include "core/sql/SqlLimit.h"

#include <charconv>
#include <vector>

#include "core/sql/SqlTokenizer.h"
#include "core/text/Ascii.h"

namespace spyhop::SqlLimit {

namespace {

// Positions of the LIMIT words that are not inside parentheses
std::vector<size_t>
FindTopLevelLimits(const std::vector<SqlToken>& tokens)
{
	std::vector<size_t> positions;
	int depth = 0;
	for (size_t i = 0; i < tokens.size(); i++) {
		if (tokens[i].IsSymbol('('))
			depth++;
		else if (tokens[i].IsSymbol(')'))
			depth = std::max(0, depth - 1);
		else if (depth == 0 && tokens[i].IsWord("LIMIT"))
			positions.push_back(i);
	}
	return positions;
}


// The value of the number token at that position; empty when there is none or it is not a plain number
std::optional<int64_t>
ReadNumber(const std::vector<SqlToken>& tokens, size_t index)
{
	if (index >= tokens.size() || tokens[index].kind != SqlToken::Kind::Number)
		return std::nullopt;

	const std::string& text = tokens[index].value;
	int64_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size())
		return std::nullopt;
	return value;
}

} // namespace


bool
HasTopLevelLimit(std::string_view sql)
{
	// Most statements (and huge INSERT scripts) do not contain the word at all, so they are not tokenized
	return Ascii::ContainsIgnoreCase(sql, "LIMIT") && !FindTopLevelLimits(SqlTokenizer::Tokenize(sql)).empty();
}


std::optional<Limit>
GetTopLevelLimit(std::string_view sql)
{
	if (!Ascii::ContainsIgnoreCase(sql, "LIMIT"))
		return std::nullopt;

	// There must be exactly one, followed by a number
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(sql);
	const std::vector<size_t> positions = FindTopLevelLimits(tokens);
	if (positions.size() != 1)
		return std::nullopt;
	const size_t limitIndex = positions[0];
	const std::optional<int64_t> first = ReadNumber(tokens, limitIndex + 1);
	if (!first)
		return std::nullopt;

	// "LIMIT offset, count" and "LIMIT count OFFSET offset" have a second number
	const size_t separator = limitIndex + 2;
	const bool hasComma = separator < tokens.size() && tokens[separator].IsSymbol(',');
	const bool hasOffset = separator < tokens.size() && tokens[separator].IsWord("OFFSET");
	if (!hasComma && !hasOffset)
		return Limit{ *first, 0 };

	const std::optional<int64_t> second = ReadNumber(tokens, limitIndex + 3);
	if (!second)
		return std::nullopt;
	return hasComma ? Limit{ *second, *first } : Limit{ *first, *second };
}

} // namespace spyhop::SqlLimit
