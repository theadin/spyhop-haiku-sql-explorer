#include "core/grid/GridPaste.h"

#include "core/text/Ascii.h"

namespace spyhop::GridPaste {

std::vector<std::vector<std::string>>
Split(std::string_view text)
{
	std::vector<std::vector<std::string>> rows;
	while (!text.empty()) {
		// A line ends with CR LF, LF or CR
		const size_t end = text.find_first_of("\r\n");
		std::string_view line = text.substr(0, end);
		text.remove_prefix(line.size());
		const bool hasLineBreak = !text.empty();
		if (hasLineBreak)
			text.remove_prefix(text.starts_with("\r\n") ? 2 : 1);

		std::vector<std::string>& cells = rows.emplace_back();
		while (true) {
			const size_t tab = line.find('\t');
			cells.emplace_back(line.substr(0, tab));
			if (tab == std::string_view::npos)
				break;
			line.remove_prefix(tab + 1);
		}
	}
	return rows;
}


std::optional<std::string>
CurrentTimeLabel(std::string_view typeName)
{
	if (Ascii::EqualsIgnoreCase(typeName, "DATETIME"))
		return "Enter current UTC date and time";
	if (Ascii::EqualsIgnoreCase(typeName, "DATE"))
		return "Enter current UTC date";
	if (Ascii::EqualsIgnoreCase(typeName, "TIME"))
		return "Enter current UTC time";
	return std::nullopt;
}


std::string
CurrentTimeText(std::string_view typeName, std::string_view utcTime)
{
	// "2026-01-02T03:04:05Z"
	const std::string date(utcTime.substr(0, 10));
	const std::string time(utcTime.substr(11, 8));
	if (Ascii::EqualsIgnoreCase(typeName, "DATE"))
		return date;
	return Ascii::EqualsIgnoreCase(typeName, "TIME") ? time : date + " " + time;
}

} // namespace spyhop::GridPaste
