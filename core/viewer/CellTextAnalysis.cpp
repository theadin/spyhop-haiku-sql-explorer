#include "core/viewer/CellTextAnalysis.h"

#include "core/viewer/XmlText.h"

namespace spyhop {

bool
CellTextAnalysis::MightBeSomething(std::string_view text)
{
	return JsonText::MightBeJson(text) || XmlText::MightBeXml(text) || CsvTable::MightBeCsv(text)
		|| ValueDecoder::MightDecode(text);
}


CellTextAnalysis
CellTextAnalysis::Analyze(std::string_view text, std::chrono::sys_seconds now)
{
	return { JsonText::Format(text), XmlText::Format(text), CsvTable::Parse(text), ValueDecoder::Decode(text, now) };
}

} // namespace spyhop
