#include <doctest/doctest.h>

#include "core/navigator/NavigatorTree.h"

using namespace spyhop;
using Kind = NavigatorNode::Kind;

namespace {

// A tree with the schemas "shop" and "sys". It remembers what was asked for.
struct Fixture {
	std::vector<std::pair<uint64_t, Kind>> requests;
	NavigatorTree tree{ [this](const NavigatorNode& node) { requests.emplace_back(node.id, node.kind); } };

	Fixture() { tree.SetSchemas({ { "shop", {}, {} }, { "sys", {}, {} } }); }

	// The lines as text: two blanks for each level, the detail in brackets, "*" when it is bold
	std::string Text() const
	{
		std::string text;
		for (const NavigatorTree::Row& row : tree.Rows()) {
			text += std::string(row.level * 2, ' ') + (row.isBold ? "*" : "") + row.text
				+ (row.detail.empty() ? "" : " [" + row.detail + "]") + (row.isError ? "!" : "") + "\n";
		}
		return text;
	}

	NavigatorNode& Node(const std::string& name)
	{
		for (const NavigatorTree::Row& row : tree.Rows()) {
			if (row.node != nullptr && row.text == name)
				return *row.node;
		}
		throw std::runtime_error("no node " + name);
	}

	// Answers every open question
	void Answer()
	{
		const auto open = std::move(requests);
		requests.clear();
		for (const auto& [id, kind] : open) {
			if (kind == Kind::TablesFolder)
				tree.SetChildren(id, { { Kind::Table, "orders", "InnoDB" }, { Kind::Table, "customers", "InnoDB" } });
			else if (kind == Kind::ViewsFolder)
				tree.SetChildren(id, { { Kind::View, "open_orders", "" } });
			else if (kind == Kind::Table)
				tree.SetChildren(id, { { Kind::Column, "id", "int", true }, { Kind::Column, "total", "decimal(9,2)" } });
			else
				tree.SetChildren(id, {});
		}
	}
};

} // namespace


TEST_CASE_FIXTURE(Fixture, "NavigatorTree: nodes are read when they are opened")
{
	CHECK(Text() == "shop\nsys [system]\n");
	tree.SetExpanded(Node("shop"), true);
	CHECK(requests.empty());
	CHECK(Text() == "shop\n  Tables\n  Views\n  Stored procedures\n  Functions\n  Triggers\n  Events\nsys [system]\n");

	tree.SetExpanded(Node("Tables"), true);
	CHECK(requests.size() == 1);
	CHECK(Text().starts_with("shop\n  Tables\n    Loading…\n  Views\n"));
	Answer();
	CHECK(Text().starts_with("shop\n  Tables [2]\n    orders [InnoDB]\n    customers [InnoDB]\n  Views\n"));

	tree.SetExpanded(Node("orders"), true);
	Answer();
	CHECK(Text().find("    orders [InnoDB]\n      id [int]\n      total [decimal(9,2)]\n") != std::string::npos);
	CHECK(Node("id").isPrimaryKey);
	CHECK(Node("id").schema == "shop");

	// Closing and opening again reads nothing
	tree.SetExpanded(Node("Tables"), false);
	tree.SetExpanded(Node("Tables"), true);
	CHECK(requests.empty());
}


TEST_CASE_FIXTURE(Fixture, "NavigatorTree: an error is shown, and opening again tries again")
{
	tree.SetExpanded(Node("shop"), true);
	tree.SetExpanded(Node("Tables"), true);
	tree.SetFailed(requests[0].first, "Access denied");
	CHECK(Text().starts_with("shop\n  Tables\n    Access denied!\n"));

	tree.SetExpanded(Node("Tables"), false);
	tree.SetExpanded(Node("Tables"), true);
	CHECK(requests.size() == 2);
}


TEST_CASE_FIXTURE(Fixture, "NavigatorTree: a late answer for a node that is gone is ignored")
{
	tree.SetExpanded(Node("shop"), true);
	tree.SetExpanded(Node("Tables"), true);
	const uint64_t oldId = requests[0].first;
	tree.SetSchemas({ { "shop", {}, {} } });
	tree.SetChildren(oldId, { { Kind::Table, "ghost", "" } });
	CHECK(Text().find("ghost") == std::string::npos);

	// The schema was open, so it is open again
	CHECK(Text().starts_with("shop\n  Tables\n"));
}


TEST_CASE_FIXTURE(Fixture, "NavigatorTree: reading a folder again")
{
	tree.ReloadFolder("shop", Kind::TablesFolder);
	CHECK(requests.empty());

	tree.SetExpanded(Node("shop"), true);
	tree.SetExpanded(Node("Tables"), true);
	Answer();
	tree.ReloadFolder("SHOP", Kind::TablesFolder);
	CHECK(requests.size() == 1);
	CHECK(Text().starts_with("shop\n  Tables\n    Loading…\n"));

	// A folder that is closed waits until it is opened
	Answer();
	tree.SetExpanded(Node("Tables"), false);
	tree.Reload(Node("shop"));
	CHECK(requests.empty());
	CHECK(Text().starts_with("shop\n  Tables\n  Views\n"));
}


TEST_CASE_FIXTURE(Fixture, "NavigatorTree: the filter")
{
	tree.SetExpanded(Node("shop"), true);
	tree.SetFilter(NameFilter("ORD"));

	// All folders of the open schema are read; the other schema was never opened and is left alone
	CHECK(requests.size() == 6);
	CHECK(Text() == "shop [searching…]\nsys [system]\n");
	Answer();
	CHECK(Text() == "shop [2 matches]\n  Tables [1 of 2]\n    orders [InnoDB]\n  Views [1]\n    open_orders\nsys [system]\n");

	// A folder the user closes stays closed while the filter changes
	tree.SetExpanded(Node("Views"), false);
	tree.SetFilter(NameFilter("o"));
	CHECK(Text() == "shop [3 matches]\n  Tables [2]\n    orders [InnoDB]\n    customers [InnoDB]\n  Views [1]\nsys [system]\n");

	// Without the filter the folders are as before
	tree.SetFilter(NameFilter());
	CHECK(Text().starts_with("shop\n  Tables [2]\n  Views [1]\n  Stored procedures [0]\n"));

	// A schema that is opened while the filter is active is filtered too
	tree.SetFilter(NameFilter("zzz"));
	CHECK(Text() == "shop [no matches]\nsys [system]\n");
	tree.SetExpanded(Node("sys"), true);
	CHECK(requests.size() == 6);
}


TEST_CASE_FIXTURE(Fixture, "NavigatorTree: the schema of the active SQL tab is bold")
{
	tree.SetActiveSchema("SHOP");
	CHECK(Text() == "*shop\nsys [system]\n");
	tree.SetActiveSchema(std::nullopt);
	CHECK(Text() == "shop\nsys [system]\n");
}
