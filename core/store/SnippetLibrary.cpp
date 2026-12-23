#include "core/store/SnippetLibrary.h"

#include <algorithm>

#include "core/model/ConnectionProfile.h"
#include "core/store/JsonFile.h"
#include "core/text/Ascii.h"
#include "core/text/Utf8.h"

namespace spyhop {

using JsonFile::ValueOr;
using nlohmann::json;

namespace {

constexpr size_t kPreviewLength = 100;


bool
IsBefore(const Snippet& left, const Snippet& right)
{
	return Ascii::LessIgnoreCase()(left.name, right.name);
}

} // namespace


std::string
Snippet::Preview() const
{
	std::string_view rest = Ascii::Trim(content);
	const std::string_view line = Ascii::Trim(rest.substr(0, rest.find('\n')));
	const std::string_view shortened = Utf8::FirstCharacters(line, kPreviewLength);
	return std::string(shortened) + (shortened.size() < line.size() ? "…" : "");
}


SnippetLibrary::SnippetLibrary(const std::filesystem::path& dataDirectory)
	:
	fPath(dataDirectory / "snippets.json")
{
	// A damaged file or entry is no reason not to start
	const json content = JsonFile::Read(fPath).value_or(json::array());
	if (!content.is_array())
		return;
	for (const json& entry : content) {
		Snippet snippet{ ValueOr(entry, "Id", std::string()), ValueOr(entry, "Name", std::string()),
			ValueOr(entry, "Tag", std::string()), ValueOr(entry, "Content", std::string()) };
		if (snippet.name.empty() && snippet.content.empty())
			continue;
		if (snippet.id.empty())
			snippet.id = ConnectionProfile::NewId();
		fSnippets.push_back(std::move(snippet));
	}
	std::stable_sort(fSnippets.begin(), fSnippets.end(), IsBefore);
}


bool
SnippetLibrary::Save(Snippet& snippet)
{
	if (snippet.id.empty())
		snippet.id = ConnectionProfile::NewId();
	const auto known = std::find_if(fSnippets.begin(), fSnippets.end(),
		[&](const Snippet& other) { return other.id == snippet.id; });
	if (known != fSnippets.end())
		*known = snippet;
	else
		fSnippets.push_back(snippet);
	std::stable_sort(fSnippets.begin(), fSnippets.end(), IsBefore);
	return Changed();
}


bool
SnippetLibrary::Remove(const std::string& id)
{
	return std::erase_if(fSnippets, [&](const Snippet& snippet) { return snippet.id == id; }) == 0 || Changed();
}


bool
SnippetLibrary::Changed()
{
	json content = json::array();
	for (const Snippet& snippet : fSnippets) {
		content.push_back({ { "Id", snippet.id }, { "Name", snippet.name }, { "Tag", snippet.tag },
			{ "Content", snippet.content } });
	}
	const bool isWritten = JsonFile::Write(fPath, content, true);
	for (const auto& [owner, changed] : fListeners)
		changed();
	return isWritten;
}


std::vector<Snippet>
SnippetLibrary::Find(std::string_view text, std::string_view tag) const
{
	text = Ascii::Trim(text);
	tag = Ascii::Trim(tag);
	std::vector<Snippet> found;
	for (const Snippet& snippet : fSnippets) {
		if ((tag.empty() || Ascii::EqualsIgnoreCase(Ascii::Trim(snippet.tag), tag))
			&& (Ascii::ContainsIgnoreCase(snippet.name, text) || Ascii::ContainsIgnoreCase(snippet.content, text))) {
			found.push_back(snippet);
		}
	}
	return found;
}


std::vector<std::string>
SnippetLibrary::Tags() const
{
	std::vector<std::string> tags;
	for (const Snippet& snippet : fSnippets) {
		const std::string tag(Ascii::Trim(snippet.tag));
		if (!tag.empty() && std::none_of(tags.begin(), tags.end(),
				[&](const std::string& known) { return Ascii::EqualsIgnoreCase(known, tag); })) {
			tags.push_back(tag);
		}
	}
	std::sort(tags.begin(), tags.end(), Ascii::LessIgnoreCase());
	return tags;
}

} // namespace spyhop
