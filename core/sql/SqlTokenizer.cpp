#include "core/sql/SqlTokenizer.h"

#include "core/sql/SqlKeywords.h"
#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

namespace spyhop {

bool
SqlToken::IsSymbol(char symbol) const
{
	return kind == Kind::Symbol && value[0] == symbol;
}


bool
SqlToken::IsWord(std::string_view word) const
{
	return kind == Kind::Word && Ascii::EqualsIgnoreCase(value, word);
}


bool
SqlToken::IsName() const
{
	return kind == Kind::QuotedName || (kind == Kind::Word && !SqlKeywords::IsReserved(value));
}


std::string_view
SqlTokenizer::QuotedContent(std::string_view sql, size_t start, size_t end)
{
	const bool isClosed = end - 1 > start && sql[end - 1] == sql[start];
	return sql.substr(start + 1, (isClosed ? end - 1 : end) - (start + 1));
}


std::vector<SqlToken>
SqlTokenizer::Tokenize(std::string_view sql)
{
	std::vector<SqlToken> tokens;
	size_t i = 0;

	while (i < sql.size()) {
		const char c = sql[i];

		if (Ascii::IsSpace(c)) {
			i++;
			continue;
		}

		// Comments. "/*! ... */" is code the server runs, so it is reported instead of skipped silently.
		if (SqlStatementSplitter::IsLineCommentStart(sql, i)) {
			i = SqlStatementSplitter::SkipToLineEnd(sql, i);
			continue;
		}
		if (sql.substr(i).starts_with("/*")) {
			if (sql.substr(i).starts_with("/*!"))
				tokens.push_back({ SqlToken::Kind::ExecutableComment, "/*!" });
			i = SqlStatementSplitter::SkipBlockComment(sql, i);
			continue;
		}

		// `quoted names` and 'strings' or "strings"
		if (c == '`' || c == '\'' || c == '"') {
			const size_t end = SqlStatementSplitter::SkipQuoted(sql, i, c);
			const std::string_view content = QuotedContent(sql, i, end);
			if (c == '`')
				tokens.push_back({ SqlToken::Kind::QuotedName, Ascii::ReplaceAll(content, "``", "`") });
			else
				tokens.push_back({ SqlToken::Kind::Text, std::string(content) });
			i = end;
			continue;
		}

		// A word (keyword or unquoted name) or a number
		if (Ascii::IsWordCharacter(c)) {
			const size_t start = i;
			while (i < sql.size() && Ascii::IsWordCharacter(sql[i]))
				i++;
			tokens.push_back({ Ascii::IsDigit(c) ? SqlToken::Kind::Number : SqlToken::Kind::Word,
				std::string(sql.substr(start, i - start)) });
			continue;
		}

		// Any other character is a symbol of its own
		tokens.push_back({ SqlToken::Kind::Symbol, std::string(1, c) });
		i++;
	}

	return tokens;
}

} // namespace spyhop
