#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// Why a design cannot become SQL. The text is for the user.
class DesignError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};


struct ColumnDefinition {
	std::string name;

	// The whole type as the server writes it: "varchar(255)", "int unsigned"
	std::string dataType = "int";
	bool isPrimaryKey = false;
	bool isNotNull = false;
	bool isAutoIncrement = false;

	// SQL: 'text', 123, NULL, CURRENT_TIMESTAMP or (expression). Empty for none.
	std::string defaultValue = {};
	std::string onUpdate = {};

	// Empty for a normal column
	std::string generatedExpression = {};
	bool isStoredGenerated = false;
	bool isInvisible = false;
	std::string comment = {};
	std::string charset = {};
	std::string collation = {};

	// ---- What the designer does not show, but would be lost when the column is written again ----

	// MariaDB: the CHECK that belongs to the column. MySQL keeps all of them with the table.
	std::string check = {};
	// MySQL: the spatial reference system
	std::optional<int64_t> srid = std::nullopt;
	// The place in the primary key, from 1, and how many characters of the column are in it. 0 when it was not part of it.
	int keyPosition = 0;
	std::optional<int64_t> keyPrefix = std::nullopt;

	// The name on the server; empty for a column that was added here
	std::optional<std::string> originalName = std::nullopt;

	bool IsGenerated() const;

	// Whether the type has a word such as "unsigned" in it, and to add or remove it
	bool HasTypeWord(std::string_view word) const;
	void SetTypeWord(std::string_view word, bool isSet);
};


struct IndexDefinition {
	enum class Kind {
		Index,
		Unique,
		FullText,
		Spatial
	};

	struct Part {
		std::string column;
		std::optional<int64_t> prefixLength = std::nullopt;
		bool isDescending = false;

		bool operator==(const Part&) const = default;
	};

	std::string name;
	Kind kind = Kind::Index;
	std::vector<Part> parts = {};

	// Not shown, but kept when the index is made again
	std::string comment = {};
	// MySQL calls it invisible, MariaDB ignored
	bool isHidden = false;

	// "a, b(10), `c d` DESC". Reading gives nothing for text that is not like that.
	static std::string PartsText(const std::vector<Part>& parts);
	static std::optional<std::vector<Part>> ReadParts(std::string_view text);
};


struct ForeignKeyDefinition {
	std::string name;
	std::vector<std::string> columns = {};

	// Empty for the schema of the table itself
	std::string referencedSchema = {};
	std::string referencedTable = {};
	std::vector<std::string> referencedColumns = {};
	std::string onUpdate = "RESTRICT";
	std::string onDelete = "RESTRICT";

	static const std::vector<std::string>& Actions();

	// "a, `b c`"
	static std::string NamesText(const std::vector<std::string>& names);
	static std::optional<std::vector<std::string>> ReadNames(std::string_view text);
};


// A trigger is its whole CREATE TRIGGER statement. Its name, timing and event are read out of the text.
struct TriggerDefinition {
	// Empty for one that was added here
	std::optional<std::string> originalName;
	std::string sql;

	// The name in the statement; the one on the server while the statement cannot be read
	std::string Name() const;
};


struct TableDefinition {
	std::string schema;
	std::string name = {};
	std::string engine = {};
	std::string charset = {};
	std::string collation = {};
	std::string comment = {};
	std::optional<int64_t> autoIncrement = std::nullopt;

	// Some clauses are written in another way there
	bool isMariaDb = false;

	std::vector<ColumnDefinition> columns = {};
	std::vector<IndexDefinition> indexes = {};
	std::vector<ForeignKeyDefinition> foreignKeys = {};
	std::vector<TriggerDefinition> triggers = {};

	// The names of indexes on expressions. They cannot be shown and are left alone.
	std::vector<std::string> expressionIndexes = {};
};

} // namespace spyhop
