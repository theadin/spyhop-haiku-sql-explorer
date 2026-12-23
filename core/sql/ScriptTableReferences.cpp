#include "core/sql/ScriptTableReferences.h"

#include <algorithm>
#include <optional>

namespace spyhop::ScriptTableReferences {

std::vector<TableReference>
Find(std::string_view text)
{
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(text);
	std::vector<TableReference> references;

	size_t i = 0;
	while (i < tokens.size()) {
		// Only FROM and UPDATE can be followed by a list of tables ("FROM a, b x, c")
		const bool allowsList = tokens[i].IsWord("FROM") || tokens[i].IsWord("UPDATE");
		if (!allowsList && !tokens[i].IsWord("JOIN") && !tokens[i].IsWord("INTO") && !tokens[i].IsWord("TABLE")) {
			i++;
			continue;
		}

		size_t position = i + 1;
		while (std::optional<TableReference> reference = JoinContextParser::ReadTableReference(tokens, position)) {
			references.push_back(std::move(*reference));

			// A comma continues the list
			if (!allowsList || position >= tokens.size() || !tokens[position].IsSymbol(','))
				break;
			position++;
		}

		// Move past what was read
		i = std::max(i + 1, position);
	}
	return references;
}

} // namespace spyhop::ScriptTableReferences
