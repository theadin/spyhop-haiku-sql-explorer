#pragma once

#include <string>
#include <string_view>

// The SQL that "Create view…" and its neighbours put into a new SQL tab. Nothing runs until the user has edited it and
// executes it. A plain CREATE is used and never CREATE OR REPLACE, so nothing that exists can be overwritten by accident.
//
// The syntax is accepted by MySQL and MariaDB. Routines and events have ";" in their body, so they use DELIMITER.
namespace spyhop::ObjectTemplates {

std::string View(std::string_view schema);
std::string Procedure(std::string_view schema);

// It is DETERMINISTIC, because a server with binary logging refuses a function that says nothing about that
std::string Function(std::string_view schema);
std::string Event(std::string_view schema);
std::string Table(std::string_view schema);

} // namespace spyhop::ObjectTemplates
