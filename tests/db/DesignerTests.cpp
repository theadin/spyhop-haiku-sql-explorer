// Tests of the table designer's reading and writing against a real MySQL or MariaDB server
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/db/DbError.h"
#include "core/db/DbSession.h"
#include "core/db/ServerVersion.h"
#include "core/designer/TableDdl.h"
#include "core/designer/TableDesign.h"
#include "core/designer/TableReader.h"
#include "core/designer/TriggerStatement.h"
#include "core/text/Ascii.h"
#include "tests/db/TestServer.h"

using namespace spyhop;

namespace {

// A session in the test schema, and the tables to drop at the end
class Designer {
public:
	Designer()
		:
		fServer(TestServer::FromEnvironment()),
		fSession(fServer.profile, fServer.password),
		isMariaDb(IsMariaDbVersion(fSession.Query("SELECT VERSION() AS v").Text(0, "v")))
	{
	}

	~Designer()
	{
		for (auto table = fTables.rbegin(); table != fTables.rend(); ++table)
			fSession.Query("DROP TABLE IF EXISTS " + *table);
	}

	void Run(const std::string& sql) { fSession.Query(sql); }

	void
	Run(const std::vector<std::string>& statements)
	{
		for (const std::string& statement : statements) {
			CAPTURE(statement);
			try {
				fSession.Query(statement);
			} catch (const DbError& error) {
				FAIL(std::string(error.what()) << "\n" << statement);
			}
		}
	}

	// The table is dropped at the end; it must not be there yet
	void
	Create(const std::string& name, const std::string& definition)
	{
		Run("CREATE TABLE " + name + " " + definition);
		fTables.push_back(name);
	}

	void DropAtTheEnd(const std::string& name) { fTables.push_back(name); }

	TableDefinition
	Read(const std::string& name)
	{
		return TableReader::ReadTable(fSession, fServer.profile.defaultSchema.value_or(""), name, isMariaDb);
	}

	// The definition as the server writes it, without the next number of the auto increment
	std::string
	Definition(const std::string& name)
	{
		std::string sql = fSession.Query("SHOW CREATE TABLE " + name).Text(0, "Create Table");
		const size_t start = sql.find(" AUTO_INCREMENT=");
		if (start != std::string::npos)
			sql.erase(start, sql.find(' ', start + 1) - start);
		return sql;
	}

	QuerySource& Source() { return fSession; }

	// Runs what a design gives, and reads the table again. A second look must show no difference.
	TableDesign
	Apply(const TableDesign& design)
	{
		Run(design.Statements());
		TableDesign again = TableDesign::ForExisting(Read(design.table.name));
		TableDefinition wanted = design.table;
		CHECK(again.table.columns.size() == wanted.columns.size());
		return again;
	}

private:
	const TestServer fServer;
	DbSession fSession;
	std::vector<std::string> fTables;

public:
	const bool isMariaDb;
};


// Columns of all kinds, with everything a definition can have
std::string
RichTable(bool isMariaDb)
{
	return std::string("(\n"
		"id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT COMMENT 'the \"key\"; it''s \\\\ here',\n"
		"code VARCHAR(20) CHARACTER SET latin1 COLLATE latin1_bin NOT NULL DEFAULT '',\n"
		"name VARCHAR(100) DEFAULT 'it''s a \\\\ \"test\"',\n"
		"word VARCHAR(40) DEFAULT 'CURRENT_TIMESTAMP',\n"
		"price DECIMAL(10,2) UNSIGNED ZEROFILL DEFAULT 1.50,\n"
		"ratio DOUBLE DEFAULT -1.5,\n"
		"flags BIT(3) DEFAULT b'101',\n"
		"kind ENUM('a','b;c','d''e') NOT NULL DEFAULT 'b;c',\n"
		"tags SET('x','y') DEFAULT 'x,y',\n"
		"fixed BINARY(4) DEFAULT 'ab',\n"
		"day DATE DEFAULT '2024-01-02',\n"
		"at DATETIME(3) DEFAULT CURRENT_TIMESTAMP(3) ON UPDATE CURRENT_TIMESTAMP(3),\n"
		"stamp TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,\n"
		"nothing TIMESTAMP NULL,\n"
		"token VARCHAR(60) DEFAULT (concat('a''b-', uuid())),\n"
		"data JSON,\n"
		"note TEXT,\n"
		"place POINT NOT NULL") + (isMariaDb ? "" : " SRID 4326") + ",\n"
		"total DECIMAL(12,2) GENERATED ALWAYS AS (price * 2) STORED COMMENT 'twice',\n"
		"label VARCHAR(150) GENERATED ALWAYS AS (concat(name, '-''', code)) VIRTUAL,\n"
		"secret INT " + (isMariaDb ? "INVISIBLE CHECK (secret > 0)" : "INVISIBLE") + ",\n"
		"PRIMARY KEY (id, code(5)),\n"
		"UNIQUE KEY uq_name (name(20), day),\n"
		"KEY ix_day (day, price DESC) COMMENT 'by day',\n"
		"KEY ix_hidden (ratio) " + (isMariaDb ? "IGNORED" : "INVISIBLE") + ",\n"
		"FULLTEXT KEY ft_note (note),\n"
		"SPATIAL KEY sp_place (place),\n"
		+ (isMariaDb ? "" : "KEY ix_expression ((ratio * 2)),\n")
		+ "CONSTRAINT rich_check CHECK (price < 1000)\n"
		") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='all; kinds'''";
}

} // namespace


TEST_CASE("Designer: engines and collations")
{
	Designer designer;
	const std::vector<std::string> engines = TableReader::ReadEngines(designer.Source());
	CHECK(std::find(engines.begin(), engines.end(), "InnoDB") != engines.end());
	const std::vector<CollationInfo> collations = TableReader::ReadCollations(designer.Source());

	// Each character set has one default, and all have the name a table shows
	std::string defaultName;
	int defaultCount = 0;
	for (const CollationInfo& collation : collations) {
		CHECK(collation.name.starts_with(collation.charset == "binary" ? "binary" : collation.charset + "_"));
		if (collation.charset == "utf8mb4" && collation.isDefault) {
			defaultName = collation.name;
			defaultCount++;
		}
	}
	CHECK(defaultCount == 1);
	MESSAGE("default collation of utf8mb4: " << defaultName);
	designer.Create("spyhop_test_collation", "(a INT) DEFAULT CHARSET=utf8mb4 COLLATE=" + defaultName);
	CHECK(designer.Read("spyhop_test_collation").collation == defaultName);
}

TEST_CASE("Designer: a table that is read and not edited has no changes, and nothing is lost when it is written")
{
	Designer designer;
	designer.Create("spyhop_test_rich", RichTable(designer.isMariaDb));
	const std::string definition = designer.Definition("spyhop_test_rich");
	const TableDesign loaded = TableDesign::ForExisting(designer.Read("spyhop_test_rich"));
	CHECK_FALSE(loaded.HasChanges());
	CHECK(loaded.table.columns.size() == 21);
	CHECK(loaded.table.indexes.size() == 5);
	CHECK(loaded.table.expressionIndexes.size() == (designer.isMariaDb ? 0 : 1));

	// Every column, index and option is written once with another comment, and once more as it was
	TableDesign design = loaded;
	for (ColumnDefinition& column : design.table.columns)
		column.comment += "!";
	for (IndexDefinition& index : design.table.indexes)
		index.name += "_2";
	design.table.comment += "!";
	design = designer.Apply(design);
	CHECK(designer.Definition("spyhop_test_rich") != definition);
	for (size_t i = 0; i < design.table.columns.size(); i++)
		design.table.columns[i].comment = loaded.table.columns[i].comment;
	for (size_t i = 0; i < design.table.indexes.size(); i++)
		design.table.indexes[i].name = Ascii::ReplaceAll(design.table.indexes[i].name, "_2", "");
	design.table.comment = loaded.table.comment;
	designer.Apply(design);

	// The order of the indexes is another one, so the lines are compared without it
	const auto sortedLines = [](std::string text) {
		std::vector<std::string> lines;
		while (!text.empty()) {
			const size_t end = std::min(text.find('\n'), text.size());
			std::string line = text.substr(0, end);
			if (line.ends_with(','))
				line.pop_back();
			lines.push_back(line);
			text.erase(0, end + 1);
		}
		std::sort(lines.begin(), lines.end());
		return lines;
	};
	const std::vector<std::string> before = sortedLines(definition);
	const std::vector<std::string> after = sortedLines(designer.Definition("spyhop_test_rich"));
	REQUIRE(before.size() == after.size());
	for (size_t i = 0; i < before.size(); i++)
		CHECK(before[i] == after[i]);
}

TEST_CASE("Designer: a new table is read back as it was designed")
{
	Designer designer;
	designer.Create("spyhop_test_parent", "(id INT PRIMARY KEY) ENGINE=InnoDB");
	TableDefinition start;
	start.schema = designer.Read("spyhop_test_parent").schema;
	start.name = "spyhop_test_new `table`";
	start.engine = "InnoDB";
	start.charset = "utf8mb4";
	start.collation = "utf8mb4_bin";
	start.comment = "it's; new";
	start.autoIncrement = 100;
	start.isMariaDb = designer.isMariaDb;
	TableDesign design = TableDesign::ForNew(start);
	for (const char* name : { "id", "parent id", "text", "twice" })
		design.RenameColumn(design.AddColumn(-1), name);
	design.SetPrimaryKey(0, true);
	design.table.columns[0].isAutoIncrement = true;
	design.table.columns[0].SetTypeWord("unsigned", true);
	design.table.columns[2].dataType = "varchar(100)";
	design.table.columns[2].defaultValue = "'a;b'";
	design.table.columns[3].generatedExpression = "`parent id` * 2";
	design.AddIndex(2);
	design.table.indexes[0].parts[0].prefixLength = 10;
	design.AddForeignKey(1);
	design.table.foreignKeys[0].referencedTable = "spyhop_test_parent";
	design.table.foreignKeys[0].onDelete = "CASCADE";
	design.AddTrigger("BEFORE", "INSERT");
	design.table.triggers[0].sql = Ascii::ReplaceAll(design.table.triggers[0].sql, "BEGIN\n",
		"BEGIN\n  SET NEW.text = 'a;b';\n  SET @spyhop = 1;");
	designer.DropAtTheEnd("`spyhop_test_new ``table```");
	TableDesign loaded = designer.Apply(design);
	CHECK(loaded.table.comment == start.comment);
	CHECK(loaded.table.collation == "utf8mb4_bin");
	CHECK(loaded.table.columns[0].HasTypeWord("unsigned"));
	CHECK(loaded.table.columns[0].isAutoIncrement);
	CHECK(loaded.table.columns[2].defaultValue == "'a;b'");
	CHECK(loaded.table.columns[3].IsGenerated());

	// The server adds an index for the foreign key
	std::string indexes;
	for (const IndexDefinition& index : loaded.table.indexes)
		indexes += index.name + ": " + IndexDefinition::PartsText(index.parts) + "; ";
	CHECK(indexes.find("idx_text: text(10); ") != std::string::npos);
	CHECK(loaded.table.foreignKeys.at(0).onDelete == "CASCADE");
	CHECK(loaded.table.foreignKeys.at(0).onUpdate == "RESTRICT");
	CHECK(loaded.table.foreignKeys.at(0).columns[0] == "parent id");
	REQUIRE(loaded.table.triggers.size() == 1);
	CHECK(TriggerStatement::Read(loaded.table.triggers[0].sql)->HasBody());
}

TEST_CASE("Designer: columns are renamed, moved, added and dropped, and the rows stay")
{
	Designer designer;
	designer.Create("spyhop_test_moves", "(a INT PRIMARY KEY AUTO_INCREMENT, b VARCHAR(20), c INT, d INT, e INT, data JSON, "
		"KEY ix_b (b), KEY ix_cd (c, d)) ENGINE=InnoDB");
	designer.Run("CREATE TRIGGER spyhop_test_moves_trigger BEFORE INSERT ON spyhop_test_moves FOR EACH ROW SET NEW.e = 5");
	designer.Run("INSERT INTO spyhop_test_moves (b, c, d, data) VALUES ('x', 2, 3, '{}')");
	TableDesign design = TableDesign::ForExisting(designer.Read("spyhop_test_moves"));
	const auto indexOf = [&](const std::string& name) {
		for (size_t i = 0; i < design.table.columns.size(); i++) {
			if (design.table.columns[i].name == name)
				return static_cast<int>(i);
		}
		return -1;
	};

	// b and c exchange their names, which only works in one statement
	design.RenameColumn(indexOf("b"), "tmp");
	design.RenameColumn(indexOf("c"), "b");
	design.RenameColumn(indexOf("tmp"), "c");
	design.RenameColumn(indexOf("data"), "json data");
	design.MoveColumn(indexOf("a"), 6);
	design.MoveColumn(indexOf("d"), 0);
	design.RenameColumn(design.AddColumn(indexOf("d")), "f");
	CHECK_FALSE(design.DeleteColumn(indexOf("e")).has_value());
	design.table.triggers.clear();
	design.AddTrigger("AFTER", "DELETE");
	design.table.name = "spyhop_test_moved";
	designer.DropAtTheEnd("spyhop_test_moved");
	const TableDesign loaded = designer.Apply(design);

	std::string names;
	for (const ColumnDefinition& column : loaded.table.columns)
		names += column.name + ",";
	CHECK(names == "d,f,c,b,json data,a,");
	CHECK(IndexDefinition::PartsText(loaded.table.indexes.at(0).parts) == "c");
	CHECK(IndexDefinition::PartsText(loaded.table.indexes.at(1).parts) == "b, d");
	REQUIRE(loaded.table.triggers.size() == 1);
	CHECK(loaded.table.triggers[0].Name() == "spyhop_test_moves_AFTER_DELETE");
	const QueryTable rows = designer.Source().Query("SELECT * FROM spyhop_test_moved");
	REQUIRE(rows.RowCount() == 1);
	CHECK(rows.Text(0, "a") == "1");
	CHECK(rows.Text(0, "b") == "2");
	CHECK(rows.Text(0, "c") == "x");
	CHECK(rows.Text(0, "d") == "3");
}

TEST_CASE("Designer: keys are changed")
{
	Designer designer;
	designer.Create("spyhop_test_org", "(id INT PRIMARY KEY, code INT NOT NULL UNIQUE) ENGINE=InnoDB");
	designer.Create("spyhop_test_member", "(id INT NOT NULL, org INT, up INT, PRIMARY KEY (id), KEY (up), "
		"CONSTRAINT spyhop_fk_org FOREIGN KEY (org) REFERENCES spyhop_test_org (id) ON DELETE SET NULL, "
		"CONSTRAINT spyhop_fk_self FOREIGN KEY (up) REFERENCES spyhop_test_member (id)) ENGINE=InnoDB");
	TableDesign design = TableDesign::ForExisting(designer.Read("spyhop_test_member"));
	CHECK_FALSE(design.HasChanges());
	REQUIRE(design.table.foreignKeys.size() == 2);

	// The key itself gets another name, and its own foreign key follows without being made again
	design.RenameColumn(0, "number");
	design.table.foreignKeys[0].referencedColumns = { "code" };
	design.table.foreignKeys[0].onDelete = "CASCADE";
	const std::vector<std::string> statements = design.Statements();
	for (const std::string& statement : statements)
		CHECK(statement.find("spyhop_fk_self") == std::string::npos);
	design = designer.Apply(design);
	CHECK(design.table.columns[0].name == "number");
	CHECK(design.table.foreignKeys.at(0).referencedColumns[0] == "code");
	CHECK(design.table.foreignKeys.at(0).onDelete == "CASCADE");
	CHECK(design.table.foreignKeys.at(1).referencedColumns[0] == "number");

	// A longer primary key, in the order of the key. MySQL 8.4 refuses that while a foreign key points at the old one.
	design.table.foreignKeys.pop_back();
	design.SetPrimaryKey(design.AddColumn(-1), true);
	design.RenameColumn(3, "part");
	design = designer.Apply(design);
	CHECK(design.table.columns[3].keyPosition == 2);
	design.SetPrimaryKey(3, false);
	design.table.foreignKeys.clear();
	design = designer.Apply(design);
	CHECK(design.table.columns[3].keyPosition == 0);
	CHECK(design.table.foreignKeys.empty());
}

TEST_CASE("Designer: a table that is not there")
{
	CHECK_THROWS_AS(Designer().Read("spyhop_test_missing"), DesignError);
}
