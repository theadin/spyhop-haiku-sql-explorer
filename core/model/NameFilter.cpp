#include "core/model/NameFilter.h"

#include "core/text/Ascii.h"
#include "core/text/NumberText.h"

namespace spyhop {

NameFilter::NameFilter(std::string_view text)
	:
	fText(Ascii::Trim(text))
{
}


bool
NameFilter::Matches(std::string_view name) const
{
	return Ascii::ContainsIgnoreCase(name, fText);
}


std::string
NameFilter::DescribeMatchCount(int count)
{
	if (count == 0)
		return "no matches";
	return count == 1 ? "1 match" : std::to_string(count) + " matches";
}


std::string
NameFilter::DescribeItemCount(int shown, int total)
{
	const std::string totalText = NumberText::WithThousands(total);
	return shown == total ? totalText : NumberText::WithThousands(shown) + " of " + totalText;
}

} // namespace spyhop
