#include "core/sql/SqlStatementSplitter.h"

#include "core/text/Ascii.h"

namespace spyhop::SqlStatementSplitter {

namespace {

// What was found where a DELIMITER command could be
struct DelimiterCommand {
	enum class Outcome {
		None,		// something else
		Command,	// a complete command
		Incomplete	// the text ends inside something that may still become the command
	};
	Outcome outcome = Outcome::None;
	size_t lineEnd = 0;
	std::string newDelimiter;
};


// Recognises "DELIMITER <text>" on its own line. With requireNewline (chunk scanning), a command line that reaches the
// end of the text is reported as incomplete, because the rest of the line may arrive in the next chunk.
DelimiterCommand
ReadDelimiterCommand(std::string_view script, size_t offset, bool requireNewline)
{
	constexpr std::string_view kKeyword = "delimiter";
	const std::string_view rest = script.substr(offset);

	// Text that stops inside the word "delimiter" could still become the command in the next chunk
	if (requireNewline && rest.size() <= kKeyword.size()
			&& Ascii::EqualsIgnoreCase(rest, kKeyword.substr(0, rest.size())))
		return { DelimiterCommand::Outcome::Incomplete, offset, "" };

	if (!Ascii::StartsWithIgnoreCase(rest, kKeyword))
		return {};

	// The word must be followed by a space or a tab
	const size_t afterKeyword = offset + kKeyword.size();
	if (afterKeyword >= script.size() || (script[afterKeyword] != ' ' && script[afterKeyword] != '\t'))
		return {};

	const size_t lineEnd = SkipToLineEnd(script, afterKeyword);
	if (lineEnd >= script.size() && requireNewline)
		return { DelimiterCommand::Outcome::Incomplete, offset, "" };

	const std::string_view text = Ascii::Trim(script.substr(afterKeyword, lineEnd - afterKeyword));
	if (text.empty())
		return {};
	return { DelimiterCommand::Outcome::Command, lineEnd, std::string(text) };
}


void
AddStatement(std::vector<SqlStatement>& statements, std::string_view script, size_t start, size_t end, size_t fullEnd)
{
	// Leave out trailing whitespace, so the text ends at the last real character
	while (end > start && Ascii::IsSpace(script[end - 1]))
		end--;
	statements.push_back({ std::string(script.substr(start, end - start)), start, end, fullEnd });
}


// The scanner shared by Split and ScanChunk
SqlScanResult
Scan(std::string_view script, std::string_view startDelimiter, bool includeUnterminatedTail)
{
	std::vector<SqlStatement> statements;
	std::string delimiter(startDelimiter);
	size_t i = 0;

	// Where the current statement starts, and whether it has real (non-comment) text yet
	size_t statementStart = 0;
	bool hasContent = false;
	const auto markContent = [&](size_t offset) {
		if (!hasContent) {
			statementStart = offset;
			hasContent = true;
		}
	};

	// Everything before this offset is finished (no statement is half-read there)
	size_t consumed = 0;
	std::string delimiterAtConsumed = delimiter;

	while (i < script.size()) {
		const char c = script[i];

		// Whitespace never starts or ends anything
		if (Ascii::IsSpace(c)) {
			i++;
			if (!hasContent)
				consumed = i;
			continue;
		}

		// "DELIMITER xx" client command, only recognised at the start of a statement
		if (!hasContent) {
			const DelimiterCommand command = ReadDelimiterCommand(script, i, !includeUnterminatedTail);

			// The command line may continue in the next chunk: leave it unconsumed
			if (command.outcome == DelimiterCommand::Outcome::Incomplete)
				break;

			if (command.outcome == DelimiterCommand::Outcome::Command) {
				delimiter = command.newDelimiter;
				i = command.lineEnd;
				consumed = i;
				delimiterAtConsumed = delimiter;
				continue;
			}
		}

		// The active delimiter ends the current statement
		if (script.substr(i).starts_with(delimiter)) {
			if (hasContent)
				AddStatement(statements, script, statementStart, i, i + delimiter.size());
			i += delimiter.size();
			hasContent = false;
			consumed = i;
			delimiterAtConsumed = delimiter;
			continue;
		}

		// Line comments are skipped and do not count as statement content
		if (IsLineCommentStart(script, i)) {
			const size_t lineEnd = SkipToLineEnd(script, i);

			// A comment line that has not ended yet may continue in the next chunk: keep it unconsumed
			if (lineEnd >= script.size() && !includeUnterminatedTail && !hasContent)
				break;

			i = lineEnd;
			if (!hasContent)
				consumed = i;
			continue;
		}

		// Block comments are skipped too, except "/*! ... */" and MariaDB's "/*M! ... */", which hold code the server runs
		if (script.substr(i).starts_with("/*")) {
			const bool isExecutable = script.substr(i).starts_with("/*!") || script.substr(i).starts_with("/*M!");
			const bool isClosed = script.find("*/", i + 2) != std::string_view::npos;

			// A comment that is not closed yet may continue in the next chunk: stop and keep it
			if (!isClosed && !includeUnterminatedTail && !isExecutable && !hasContent)
				break;

			if (isExecutable)
				markContent(i);
			i = SkipBlockComment(script, i);
			if (!hasContent)
				consumed = i;
			continue;
		}

		// Quoted strings and backtick names may contain delimiters and comment markers
		markContent(i);
		if (c == '\'' || c == '"' || c == '`')
			i = SkipQuoted(script, i, c);
		else
			i++;
	}

	// A final statement without a delimiter (whole-script mode only)
	if (includeUnterminatedTail && hasContent) {
		AddStatement(statements, script, statementStart, script.size(), script.size());
		consumed = script.size();
	}

	return { std::move(statements), consumed, delimiterAtConsumed };
}

} // namespace


std::vector<SqlStatement>
Split(std::string_view script)
{
	return Scan(script, kDefaultDelimiter, true).statements;
}


SqlScanResult
ScanChunk(std::string_view text, std::string_view delimiter)
{
	return Scan(text, delimiter, false);
}


std::optional<SqlStatement>
FindAtOffset(const std::vector<SqlStatement>& statements, size_t caretOffset)
{
	if (statements.empty())
		return std::nullopt;

	for (const SqlStatement& statement : statements) {
		if (caretOffset <= statement.fullEnd)
			return statement;
	}
	return statements.back();
}


bool
IsLineCommentStart(std::string_view script, size_t offset)
{
	if (script[offset] == '#')
		return true;
	if (!script.substr(offset).starts_with("--"))
		return false;

	// "5--3" is arithmetic, so the dashes have to be followed by whitespace, a control character or nothing
	const size_t next = offset + 2;
	return next >= script.size() || Ascii::IsSpace(script[next]) || Ascii::IsControl(script[next]);
}


size_t
SkipToLineEnd(std::string_view script, size_t offset)
{
	const size_t lineFeed = script.find('\n', offset);
	return lineFeed == std::string_view::npos ? script.size() : lineFeed;
}


size_t
SkipQuoted(std::string_view script, size_t start, char quote)
{
	size_t i = start + 1;
	while (i < script.size()) {
		const char c = script[i];

		// A backslash escapes the next character inside '...' and "..." (not inside backticks)
		if (c == '\\' && quote != '`') {
			i += 2;
			continue;
		}

		if (c == quote) {
			// A doubled quote is an escaped quote, not the end
			if (i + 1 < script.size() && script[i + 1] == quote) {
				i += 2;
				continue;
			}
			return i + 1;
		}
		i++;
	}
	return script.size();
}


size_t
SkipBlockComment(std::string_view script, size_t start)
{
	const size_t commentEnd = script.find("*/", start + 2);
	return commentEnd == std::string_view::npos ? script.size() : commentEnd + 2;
}

} // namespace spyhop::SqlStatementSplitter
