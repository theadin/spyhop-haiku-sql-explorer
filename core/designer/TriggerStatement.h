#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// The parts at the start of a CREATE TRIGGER statement
struct TriggerHeader {
	// The clause as it was written, "DEFINER = CURRENT_USER"; empty when there is none
	std::string definer;
	bool isIfNotExists = false;
	std::string name;
	// BEFORE or AFTER, and INSERT, UPDATE or DELETE
	std::string timing;
	std::string event;
	// Everything behind FOR EACH ROW: the order clause and the body
	std::string rest;

	// False when nothing but an order clause (FOLLOWS or PRECEDES) is there
	bool HasBody() const;
};


// Reads and writes CREATE TRIGGER statements
namespace TriggerStatement {

// The timings and events, in the order of the designer
const std::vector<std::string>& Timings();
const std::vector<std::string>& Events();

// Empty when the text does not start like a CREATE TRIGGER statement
std::optional<TriggerHeader> Read(std::string_view sql);

// The statement with the schema in front of all names, for this table
std::string Build(const TriggerHeader& header, const std::string& schema, const std::string& table);

// What a new trigger starts with. The name is "table_TIMING_EVENT", with a number when that is taken.
std::string Template(const std::string& schema, const std::string& table, const std::string& timing,
	const std::string& event, const std::vector<std::string>& takenNames);

// The statement for a trigger as information_schema describes it. The definer is "user@host".
std::string FromServer(const std::string& schema, const std::string& name, const std::string& timing,
	const std::string& event, const std::string& table, const std::optional<std::string>& definer, const std::string& body);

// True when the statements differ in their line ends and outer blanks at most
bool IsSame(std::string_view left, std::string_view right);

} // namespace TriggerStatement

} // namespace spyhop
