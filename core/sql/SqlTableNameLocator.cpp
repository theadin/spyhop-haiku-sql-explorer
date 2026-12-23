#include "core/sql/SqlTableNameLocator.h"

#include <vector>

#include "core/sql/SqlStatementSplitter.h"
#include "core/sql/SqlTokenizer.h"
#include "core/text/Ascii.h"

namespace spyhop::SqlTableNameLocator {

namespace {

// One name of the text: a bare word or a `quoted name`. "end" is the offset behind its last character.
struct NameSpan {
	size_t start;
	size_t end;
	std::string value;
};


// Lists the names in the text in order. Comments and 'strings' are skipped, so nothing in them is found.
std::vector<NameSpan>
ReadNames(std::string_view text)
{
	std::vector<NameSpan> names;
	size_t i = 0;

	while (i < text.size()) {
		const char c = text[i];

		// Comments
		if (SqlStatementSplitter::IsLineCommentStart(text, i)) {
			i = SqlStatementSplitter::SkipToLineEnd(text, i);
			continue;
		}
		if (text.substr(i).starts_with("/*")) {
			i = SqlStatementSplitter::SkipBlockComment(text, i);
			continue;
		}

		// Strings are skipped; a `quoted name` is a name
		if (c == '\'' || c == '"') {
			i = SqlStatementSplitter::SkipQuoted(text, i, c);
			continue;
		}
		if (c == '`') {
			const size_t end = SqlStatementSplitter::SkipQuoted(text, i, c);
			names.push_back({ i, end, Ascii::ReplaceAll(SqlTokenizer::QuotedContent(text, i, end), "``", "`") });
			i = end;
			continue;
		}

		// A bare word
		if (Ascii::IsWordCharacter(c)) {
			const size_t start = i;
			while (i < text.size() && Ascii::IsWordCharacter(text[i]))
				i++;
			names.push_back({ start, i, std::string(text.substr(start, i - start)) });
			continue;
		}

		i++;
	}

	return names;
}

} // namespace


std::optional<TableNameAtOffset>
Find(std::string_view text, size_t offset)
{
	if (offset > text.size())
		return std::nullopt;

	const std::vector<NameSpan> names = ReadNames(text);
	for (size_t i = 0; i < names.size(); i++) {
		const NameSpan& name = names[i];
		if (offset < name.start || offset > name.end)
			continue;

		// "schema.table": a name that ends right in front of a dot that touches this name is the schema
		TableNameAtOffset found = { std::nullopt, name.value, name.start, name.end - name.start };
		if (i > 0 && text[name.start - 1] == '.' && names[i - 1].end == name.start - 1)
			found.schema = names[i - 1].value;
		return found;
	}
	return std::nullopt;
}

} // namespace spyhop::SqlTableNameLocator
