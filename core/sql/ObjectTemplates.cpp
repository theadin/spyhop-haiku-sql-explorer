#include "core/sql/ObjectTemplates.h"

#include "core/sql/SqlIdentifier.h"

namespace spyhop::ObjectTemplates {

std::string
View(std::string_view schema)
{
	return "CREATE VIEW " + SqlIdentifier::Qualified(schema, "new_view") + " AS\nSELECT 1 AS id;";
}


std::string
Procedure(std::string_view schema)
{
	return "DELIMITER $$\n"
		"CREATE DEFINER = CURRENT_USER PROCEDURE " + SqlIdentifier::Qualified(schema, "new_procedure") + "()\n"
		"BEGIN\n"
		"\n"
		"END$$\n"
		"DELIMITER ;";
}


std::string
Function(std::string_view schema)
{
	return "DELIMITER $$\n"
		"CREATE DEFINER = CURRENT_USER FUNCTION " + SqlIdentifier::Qualified(schema, "new_function") + "()\n"
		"RETURNS INT\n"
		"DETERMINISTIC\n"
		"BEGIN\n"
		"    RETURN 0;\n"
		"END$$\n"
		"DELIMITER ;";
}


std::string
Event(std::string_view schema)
{
	return "DELIMITER $$\n"
		"CREATE DEFINER = CURRENT_USER EVENT " + SqlIdentifier::Qualified(schema, "new_event") + "\n"
		"ON SCHEDULE EVERY 1 DAY STARTS CURRENT_TIMESTAMP\n"
		"DO\n"
		"BEGIN\n"
		"\n"
		"END$$\n"
		"DELIMITER ;";
}


std::string
Table(std::string_view schema)
{
	return "CREATE TABLE " + SqlIdentifier::Qualified(schema, "new_table") + " (\n"
		"    id INT UNSIGNED NOT NULL AUTO_INCREMENT,\n"
		"    name VARCHAR(100) NOT NULL,\n"
		"    PRIMARY KEY (id)\n"
		");";
}

} // namespace spyhop::ObjectTemplates
