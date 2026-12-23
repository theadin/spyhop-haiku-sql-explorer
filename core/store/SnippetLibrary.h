#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// A piece of SQL the user wants to use again
struct Snippet {
	// Names can repeat, so this tells snippets apart
	std::string id;
	std::string name;
	// Empty for none
	std::string tag;
	std::string content;

	// The first line that is not blank, for the list
	std::string Preview() const;

	bool operator==(const Snippet&) const = default;
};


// The snippets of the user, for all connections, in snippets.json. Used on the window's thread only.
class SnippetLibrary {
public:
	explicit SnippetLibrary(const std::filesystem::path& dataDirectory);

	// By name
	const std::vector<Snippet>& All() const { return fSnippets; }

	// Adds a snippet, or replaces the one with the same id. A snippet without an id gets one. False when the file could not
	// be written; the change is still there until the app ends.
	bool Save(Snippet& snippet);
	bool Remove(const std::string& id);

	// Those with the text in the name or the content and with the tag. An empty text or tag matches everything.
	std::vector<Snippet> Find(std::string_view text, std::string_view tag) const;

	// The tags in use, sorted, each in the way it is written first
	std::vector<std::string> Tags() const;

	// Calls a function after every change, until it is removed again by the same owner
	void AddListener(const void* owner, std::function<void()> changed) { fListeners[owner] = std::move(changed); }
	void RemoveListener(const void* owner) { fListeners.erase(owner); }

private:
	bool Changed();

	const std::filesystem::path fPath;
	std::vector<Snippet> fSnippets;
	std::map<const void*, std::function<void()>> fListeners;
};

} // namespace spyhop
