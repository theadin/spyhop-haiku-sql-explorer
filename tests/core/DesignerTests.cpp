// Tests of the table designer's core, ported from TableDdlGeneratorTests.cs, TriggerStatementTests.cs, ColumnNamingTests.cs,
// ColumnReferencesTests.cs and RowReorderTests.cs of the C# version
#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

#include "core/designer/TableDdl.h"
#include "core/designer/TableDesign.h"
#include "core/designer/TableReader.h"
#include "core/designer/TriggerStatement.h"
#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

using namespace spyhop;
using Kind = IndexDefinition::Kind;

namespace {

// A column as it is read from a server
ColumnDefinition
Loaded(const std::string& name, const std::string& type)
{
	ColumnDefinition column;
	column.name = name;
	column.originalName = name;
	column.dataType = type;
	return column;
}


ColumnDefinition
Added(const std::string& name, const std::string& type)
{
	ColumnDefinition column = Loaded(name, type);
	column.originalName.reset();
	return column;
}


// users: id (primary key, auto increment), email with a unique index, created_at
TableDefinition
Users()
{
	TableDefinition table;
	table.schema = "shop";
	table.name = "users";
	table.engine = "InnoDB";
	table.charset = "utf8mb4";
	table.collation = "utf8mb4_0900_ai_ci";
	table.columns = { Loaded("id", "int"), Loaded("email", "varchar(255)"), Loaded("created_at", "datetime") };
	table.columns[0].isPrimaryKey = true;
	table.columns[0].keyPosition = 1;
	table.columns[0].isNotNull = true;
	table.columns[0].isAutoIncrement = true;
	table.columns[1].isNotNull = true;
	table.columns[2].defaultValue = "CURRENT_TIMESTAMP";
	table.indexes = { { "uq_email", Kind::Unique, { { "email" } } } };
	return table;
}


TableDefinition
UsersWithTrigger()
{
	TableDefinition table = Users();
	table.triggers.push_back({ "users_BEFORE_INSERT", TriggerStatement::FromServer("shop", "users_BEFORE_INSERT", "BEFORE",
		"INSERT", "users", "root@localhost", "BEGIN\n  SET NEW.email = LOWER(NEW.email);\nEND") });
	return table;
}


// All statements in one text
std::string
Alter(const TableDefinition& original, const TableDefinition& edited)
{
	std::string text;
	for (const std::string& statement : TableDdl::Alter(original, edited))
		text += statement + "\n;\n";
	return text;
}


bool
Has(const std::string& text, const std::string& part)
{
	return text.find(part) != std::string::npos;
}


std::string
ErrorOf(const TableDefinition& table)
{
	try {
		TableDdl::Create(table);
	} catch (const DesignError& error) {
		return error.what();
	}
	return "no error";
}


std::string
Replaced(const std::string& text, const std::string& from, const std::string& to)
{
	REQUIRE(Has(text, from));
	return Ascii::ReplaceAll(text, from, to);
}


std::string
NamesOf(const TableDesign& design)
{
	std::string names;
	for (const ColumnDefinition& column : design.table.columns)
		names += (names.empty() ? "" : " ") + column.name;
	return names;
}


// Answers each query by a word that is in it
class FakeServer : public QuerySource {
public:
	std::map<std::string, QueryTable> answers;

	QueryTable
	Query(const std::string& sql, const std::vector<std::string>&) override
	{
		for (const auto& [word, answer] : answers) {
			if (Has(sql, word))
				return answer;
		}
		return QueryTable();
	}
};


// The table t with these columns, given as type, default and extra
TableDefinition
ReadColumns(const std::vector<std::vector<std::string>>& columns, bool isMariaDb)
{
	FakeServer server;
	server.answers["information_schema.TABLES"] = QueryTable({ "ENGINE", "TABLE_COLLATION", "AUTO_INCREMENT", "TABLE_COMMENT" });
	server.answers["information_schema.TABLES"].AddRow({ "InnoDB", "utf8mb4_general_ci", std::nullopt, "" });
	QueryTable rows({ "COLUMN_NAME", "COLUMN_TYPE", "COLUMN_DEFAULT", "EXTRA", "IS_NULLABLE", "GENERATION_EXPRESSION" });
	for (const std::vector<std::string>& column : columns)
		rows.AddRow({ "c", column[0], column[1], column[2], "YES", column.size() > 3 ? column[3] : "" });
	server.answers["information_schema.COLUMNS"] = rows;
	return TableReader::ReadTable(server, "shop", "t", isMariaDb);
}


std::string
DefaultOf(const std::string& type, const std::string& text, const std::string& extra, bool isMariaDb)
{
	return ReadColumns({ { type, text, extra } }, isMariaDb).columns.at(0).defaultValue;
}

} // namespace


// #pragma mark - Column and index texts


TEST_CASE("Designer: words of a data type are added and removed")
{
	ColumnDefinition column = Added("a", "int");
	column.SetTypeWord("unsigned", true);
	CHECK(column.dataType == "int unsigned");
	column.SetTypeWord("zerofill", true);
	CHECK(column.dataType == "int unsigned zerofill");
	column.SetTypeWord("unsigned", false);
	CHECK(column.dataType == "int zerofill");
	CHECK_FALSE(column.HasTypeWord("unsigned"));

	// The values of an ENUM are not words
	CHECK_FALSE(Added("a", "enum('unsigned','it''s unsigned')").HasTypeWord("unsigned"));
}

TEST_CASE("Designer: the columns of an index as text")
{
	const auto parts = IndexDefinition::ReadParts("`a`, b(10), c DESC,`d e` ( 5 ) desc, f asc");
	REQUIRE(parts.has_value());
	CHECK(IndexDefinition::PartsText(*parts) == "a, b(10), c DESC, `d e`(5) DESC, f");
	CHECK(IndexDefinition::ReadParts("  ")->empty());
	CHECK(IndexDefinition::ReadParts("`a``b`, c")->front().column == "a`b");
	for (const char* text : { "a b c", "a,", ",a", "a(", "a(x)", "a(0)", "a(1", "`a", "a, , b", "(a)" }) {
		CAPTURE(text);
		CHECK_FALSE(IndexDefinition::ReadParts(text).has_value());
	}

	// A foreign key has names only
	CHECK(ForeignKeyDefinition::ReadNames("a, `b c`") == std::vector<std::string>{ "a", "b c" });
	CHECK(ForeignKeyDefinition::NamesText({ "a", "b c" }) == "a, `b c`");
	CHECK_FALSE(ForeignKeyDefinition::ReadNames("a(10)").has_value());
	CHECK_FALSE(ForeignKeyDefinition::ReadNames("a DESC").has_value());
}


// #pragma mark - CREATE TABLE


TEST_CASE("Table DDL: CREATE TABLE has columns, keys, indexes and options")
{
	TableDefinition table = Users();
	table.comment = "App users";
	table.foreignKeys.push_back({ "fk_users_org", { "email" }, "", "orgs", { "id" }, "NO ACTION", "CASCADE" });
	const std::vector<std::string> statements = TableDdl::Create(table);
	REQUIRE(statements.size() == 1);
	CHECK(statements[0] == "CREATE TABLE `shop`.`users` (\n"
		"  `id` int NOT NULL AUTO_INCREMENT,\n"
		"  `email` varchar(255) NOT NULL,\n"
		"  `created_at` datetime NULL DEFAULT CURRENT_TIMESTAMP,\n"
		"  PRIMARY KEY (`id`),\n"
		"  UNIQUE INDEX `uq_email` (`email`),\n"
		"  CONSTRAINT `fk_users_org` FOREIGN KEY (`email`) REFERENCES `shop`.`orgs` (`id`) ON DELETE CASCADE ON UPDATE NO ACTION\n"
		") ENGINE = InnoDB DEFAULT CHARACTER SET = utf8mb4 COLLATE = utf8mb4_0900_ai_ci COMMENT = 'App users'");
}

TEST_CASE("Table DDL: generated columns, ON UPDATE and comments")
{
	TableDefinition table = Users();
	ColumnDefinition generated = Added("domain", "varchar(100)");
	generated.generatedExpression = "substring_index(`email`, '@', -1)";
	generated.isStoredGenerated = true;
	generated.comment = "mail domain";
	CHECK(TableDdl::Column(generated, table)
		== "`domain` varchar(100) GENERATED ALWAYS AS (substring_index(`email`, '@', -1)) STORED NULL COMMENT 'mail domain'");

	// MariaDB accepts no NULL clause here
	table.isMariaDb = true;
	CHECK(TableDdl::Column(generated, table)
		== "`domain` varchar(100) GENERATED ALWAYS AS (substring_index(`email`, '@', -1)) STORED COMMENT 'mail domain'");
	CHECK(TableDdl::Column(table.columns[2], table) == "`created_at` datetime NULL DEFAULT CURRENT_TIMESTAMP");

	ColumnDefinition stamped = Added("updated_at", "timestamp");
	stamped.isNotNull = true;
	stamped.defaultValue = stamped.onUpdate = "CURRENT_TIMESTAMP";
	stamped.comment = "it's updated";
	CHECK(TableDdl::Column(stamped, table) == "`updated_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE "
		"CURRENT_TIMESTAMP COMMENT 'it\\'s updated'");
}

TEST_CASE("Table DDL: a character set is written only for text that differs from the table")
{
	const TableDefinition table = Users();
	ColumnDefinition column = Added("a", "varchar(10)");
	column.charset = "utf8mb4";
	column.collation = "utf8mb4_0900_ai_ci";
	CHECK_FALSE(Has(TableDdl::Column(column, table), "CHARACTER SET"));
	column.charset = "latin1";
	column.collation = "latin1_swedish_ci";
	CHECK(Has(TableDdl::Column(column, table), "varchar(10) CHARACTER SET latin1 COLLATE latin1_swedish_ci NULL"));

	// Text that became a number
	column.dataType = "int";
	CHECK_FALSE(Has(TableDdl::Column(column, table), "CHARACTER SET"));
}

TEST_CASE("Table DDL: designs with errors are refused")
{
	CHECK(ErrorOf(TableDefinition{ "s" }) == "The table needs a name.");
	CHECK(ErrorOf(TableDefinition{ "s", "t" }) == "The table needs at least one column.");
	TableDefinition table = Users();
	table.columns.push_back(Added("EMAIL", "int"));
	CHECK(Has(ErrorOf(table), "\"EMAIL\" is used more than once"));
	table = Users();
	table.columns[1].dataType = " ";
	CHECK(Has(ErrorOf(table), "needs a data type"));

	// Indexes and foreign keys
	table = Users();
	table.indexes[0].parts = { { "missing" } };
	CHECK(Has(ErrorOf(table), "\"missing\", which the table does not have"));
	table.indexes[0].parts.clear();
	CHECK(Has(ErrorOf(table), "at least one column"));
	table = Users();
	table.foreignKeys.push_back({ "fk", { "email" }, "", "", { "id" } });
	CHECK(Has(ErrorOf(table), "needs a table to refer to"));
	table.foreignKeys[0].referencedTable = "orgs";
	table.foreignKeys[0].referencedColumns.push_back("b");
	CHECK(Has(ErrorOf(table), "as many columns"));

	// Triggers
	table = Users();
	table.triggers.push_back({ std::nullopt, "CREATE TRIGGER broken" });
	CHECK(Has(ErrorOf(table), "must start with CREATE TRIGGER"));
	table.triggers[0].sql = "CREATE TRIGGER t BEFORE INSERT ON users FOR EACH ROW";
	CHECK(Has(ErrorOf(table), "does nothing yet"));
	table.triggers[0].sql += " SET @a = 1";
	table.triggers.push_back({ std::nullopt, "CREATE TRIGGER T AFTER INSERT ON users FOR EACH ROW SET @a = 2" });
	CHECK(Has(ErrorOf(table), "\"T\" is used more than once"));
}


// #pragma mark - ALTER TABLE


TEST_CASE("Table DDL: a table without changes gives nothing")
{
	const TableDefinition original = UsersWithTrigger();
	TableDefinition edited = original;
	CHECK(TableDdl::Alter(original, edited).empty());
	CHECK_FALSE(TableDdl::HasChanges(original, edited));

	// Line ends of a trigger do not count
	edited.triggers[0].sql = Replaced(edited.triggers[0].sql, "\n", "\r\n") + "\r\n\r\n";
	CHECK(TableDdl::Alter(original, edited).empty());

	// A name that was cleared cannot become SQL, but it is work
	edited.columns[1].name = "";
	CHECK(TableDdl::HasChanges(original, edited));
}

TEST_CASE("Table DDL: columns are added in their place")
{
	const TableDefinition original = Users();
	TableDefinition edited = original;
	edited.columns.push_back(Added("nickname", "varchar(50)"));
	CHECK(Alter(original, edited)
		== "ALTER TABLE `shop`.`users`\n  ADD COLUMN `nickname` varchar(50) NULL AFTER `created_at`\n;\n");

	edited = original;
	edited.columns.insert(edited.columns.begin(), Added("tenant_id", "int"));
	edited.columns.insert(edited.columns.begin() + 2, Added("phone", "varchar(20)"));
	const std::string sql = Alter(original, edited);
	CHECK(Has(sql, "ADD COLUMN `tenant_id` int NULL FIRST"));
	CHECK(Has(sql, "ADD COLUMN `phone` varchar(20) NULL AFTER `id`"));
	CHECK_FALSE(Has(sql, "MODIFY"));
}

TEST_CASE("Table DDL: columns are renamed, changed, moved and dropped")
{
	const TableDefinition original = Users();
	TableDefinition edited = original;
	edited.columns[1].name = "email_address";
	edited.indexes[0].parts[0].column = "email_address";
	edited.columns[2].dataType = "timestamp";
	std::string sql = Alter(original, edited);
	CHECK(Has(sql, "CHANGE COLUMN `email` `email_address` varchar(255) NOT NULL"));
	CHECK(Has(sql, "MODIFY COLUMN `created_at` timestamp NULL DEFAULT CURRENT_TIMESTAMP"));
	CHECK_FALSE(Has(sql, "INDEX"));
	CHECK_FALSE(Has(sql, "AFTER"));

	edited = original;
	edited.columns.pop_back();
	CHECK(Alter(original, edited) == "ALTER TABLE `shop`.`users`\n  DROP COLUMN `created_at`\n;\n");

	// One column is enough to swap two
	edited = original;
	std::swap(edited.columns[1], edited.columns[2]);
	sql = Alter(original, edited);
	CHECK(Has(sql, " AFTER `"));
	CHECK(sql.find("MODIFY") == sql.rfind("MODIFY"));

	// The first column goes to the end: the other two stay
	edited = original;
	std::rotate(edited.columns.begin(), edited.columns.begin() + 1, edited.columns.end());
	CHECK(Alter(original, edited)
		== "ALTER TABLE `shop`.`users`\n  MODIFY COLUMN `id` int NOT NULL AUTO_INCREMENT AFTER `created_at`\n;\n");
}

TEST_CASE("Table DDL: the check of a column on MariaDB follows its name")
{
	TableDefinition original = Users();
	original.isMariaDb = true;
	original.columns[1].check = "json_valid(`email`)";
	TableDefinition edited = original;
	edited.columns[1].name = "mail";
	edited.indexes[0].parts[0].column = "mail";
	CHECK(Has(Alter(original, edited), "CHANGE COLUMN `email` `mail` varchar(255) NOT NULL CHECK (json_valid(`mail`))"));
	edited.isMariaDb = false;
	CHECK_FALSE(Has(Alter(original, edited), "CHECK"));
}

TEST_CASE("Table DDL: indexes and the primary key")
{
	const TableDefinition original = Users();
	TableDefinition edited = original;
	edited.indexes[0].parts.push_back({ "created_at" });
	edited.indexes.push_back({ "ix_created", Kind::Index, { { "created_at", std::nullopt, true } } });
	std::string sql = Alter(original, edited);
	CHECK(Has(sql, "DROP INDEX `uq_email`"));
	CHECK(Has(sql, "ADD UNIQUE INDEX `uq_email` (`email`, `created_at`)"));
	CHECK(Has(sql, "ADD INDEX `ix_created` (`created_at` DESC)"));

	edited = original;
	edited.columns[1].isPrimaryKey = true;
	sql = Alter(original, edited);
	CHECK(Has(sql, "DROP PRIMARY KEY"));
	CHECK(Has(sql, "ADD PRIMARY KEY (`id`, `email`)"));

	// The key keeps its own order, whatever the order of the columns is
	TableDefinition composite = original;
	composite.columns[0].keyPosition = 2;
	composite.columns[1].isPrimaryKey = true;
	composite.columns[1].keyPosition = 1;
	composite.columns[1].keyPrefix = 10;
	CHECK(Has(TableDdl::Create(composite)[0], "PRIMARY KEY (`email`(10), `id`)"));
	CHECK_FALSE(TableDdl::HasChanges(composite, composite));
}

TEST_CASE("Table DDL: foreign keys are dropped first and added last")
{
	TableDefinition original = Users();
	original.foreignKeys = { { "fk_old", { "email" }, "", "a", { "id" } } };
	TableDefinition edited = original;
	edited.foreignKeys = { { "fk_new", { "email" }, "", "b", { "id" }, "RESTRICT", "SET NULL" } };
	edited.columns.push_back(Added("extra", "int"));
	const std::vector<std::string> statements = TableDdl::Alter(original, edited);
	REQUIRE(statements.size() == 3);
	CHECK(Has(statements[0], "DROP FOREIGN KEY `fk_old`"));
	CHECK(Has(statements[1], "ADD COLUMN `extra`"));
	CHECK(Has(statements[2], "ADD CONSTRAINT `fk_new` FOREIGN KEY (`email`) REFERENCES `shop`.`b` (`id`) ON DELETE SET NULL"));

	// The table's own schema, written or not, is the same key
	edited = original;
	edited.foreignKeys[0].referencedSchema = "SHOP";
	CHECK_FALSE(TableDdl::HasChanges(original, edited));
}

TEST_CASE("Table DDL: options and a new table name")
{
	const TableDefinition original = Users();
	TableDefinition edited = original;
	edited.engine = "MyISAM";
	edited.comment = "renamed";
	edited.autoIncrement = 500;
	edited.name = "members";
	CHECK(Alter(original, edited) == "ALTER TABLE `shop`.`users`\n  ENGINE = MyISAM,\n  COMMENT = 'renamed',\n"
		"  AUTO_INCREMENT = 500,\n  RENAME TO `shop`.`members`\n;\n");

	// Another collation of the same character set
	edited = original;
	edited.collation = "utf8mb4_bin";
	CHECK(Has(Alter(original, edited), "\n  COLLATE = utf8mb4_bin"));
}

TEST_CASE("Table DDL: triggers are dropped first and created last")
{
	const TableDefinition original = UsersWithTrigger();
	TableDefinition edited = original;
	edited.triggers[0].sql = Replaced(edited.triggers[0].sql, "LOWER", "UPPER");
	edited.name = "members";
	std::vector<std::string> statements = TableDdl::Alter(original, edited);
	REQUIRE(statements.size() == 3);
	CHECK(statements[0] == "DROP TRIGGER IF EXISTS `shop`.`users_BEFORE_INSERT`");
	CHECK(Has(statements[1], "RENAME TO `shop`.`members`"));
	CHECK(statements[2] == "CREATE DEFINER=`root`@`localhost` TRIGGER `shop`.`users_BEFORE_INSERT` BEFORE INSERT ON "
		"`shop`.`members` FOR EACH ROW\nBEGIN\n  SET NEW.email = UPPER(NEW.email);\nEND");

	// Renamed in its text
	edited = original;
	edited.triggers[0].sql = Replaced(edited.triggers[0].sql, "`users_BEFORE_INSERT`", "`other`");
	statements = TableDdl::Alter(original, edited);
	REQUIRE(statements.size() == 2);
	CHECK(statements[0] == "DROP TRIGGER IF EXISTS `shop`.`users_BEFORE_INSERT`");
	CHECK(Has(statements[1], "TRIGGER `shop`.`other` BEFORE INSERT"));

	// Deleted
	edited = original;
	edited.triggers.clear();
	CHECK(TableDdl::Alter(original, edited).size() == 1);

	// Of a new table
	statements = TableDdl::Create(original);
	REQUIRE(statements.size() == 2);
	CHECK(statements[0].starts_with("CREATE TABLE"));
	CHECK(statements[1].starts_with("CREATE DEFINER"));
}

TEST_CASE("Table DDL: a script comes back from the splitter in one piece")
{
	const TableDefinition original = Users();
	TableDefinition edited = original;
	edited.comment = "a; b";
	edited.triggers.push_back({ std::nullopt, "CREATE TRIGGER t BEFORE INSERT ON users FOR EACH ROW\nBEGIN\n"
		"  SET NEW.email = LOWER(NEW.email);\n  SET NEW.created_at = NOW();\nEND;  \n" });
	const std::vector<std::string> statements = TableDdl::Alter(original, edited);
	const std::string script = TableDdl::Script(statements);
	CHECK(Has(script, ";\n\nDELIMITER $$\nCREATE TRIGGER"));
	CHECK(script.ends_with("END$$\nDELIMITER ;"));
	const std::vector<SqlStatement> split = SqlStatementSplitter::Split(script);
	REQUIRE(split.size() == statements.size());
	for (size_t i = 0; i < split.size(); i++)
		CHECK(split[i].text == statements[i]);
}


// #pragma mark - Triggers


TEST_CASE("Trigger statement: the header is read")
{
	const auto header = TriggerStatement::Read("CREATE TRIGGER trg BEFORE INSERT ON users FOR EACH ROW SET NEW.a = 1");
	REQUIRE(header.has_value());
	CHECK(header->definer == "");
	CHECK(header->name == "trg");
	CHECK(header->timing == "BEFORE");
	CHECK(header->event == "INSERT");
	CHECK(header->rest == " SET NEW.a = 1");
	CHECK(header->HasBody());

	const auto quoted = TriggerStatement::Read(
		"create trigger `shop`.`my``trg` after delete on `shop`.`users` for each row begin end");
	REQUIRE(quoted.has_value());
	CHECK(quoted->name == "my`trg");
	CHECK(quoted->timing == "AFTER");
	CHECK(quoted->event == "DELETE");

	for (const char* definer : { "DEFINER = CURRENT_USER", "DEFINER=CURRENT_USER()", "DEFINER=`root`@`localhost`",
			"DEFINER = 'root'@'%'" }) {
		CAPTURE(definer);
		const auto parsed
			= TriggerStatement::Read("CREATE " + std::string(definer) + " TRIGGER t AFTER UPDATE ON users FOR EACH ROW BEGIN END");
		REQUIRE(parsed.has_value());
		CHECK(parsed->definer == definer);
		CHECK(parsed->name == "t");
	}
}

TEST_CASE("Trigger statement: other text is not read")
{
	for (const char* sql : { "", "SELECT 1", "CREATE TRIGGER t BEFORE INSERT ON users",
			"CREATE TRIGGER t SOMETIME INSERT ON users FOR EACH ROW SET a = 1",
			"CREATE TRIGGER BEFORE INSERT ON users FOR EACH ROW SET a = 1" }) {
		CAPTURE(sql);
		CHECK_FALSE(TriggerStatement::Read(sql).has_value());
	}
}

TEST_CASE("Trigger statement: whether it does something")
{
	const auto hasBody = [](const std::string& rest) {
		return TriggerStatement::Read("CREATE TRIGGER t BEFORE INSERT ON users FOR EACH ROW" + rest)->HasBody();
	};
	CHECK_FALSE(hasBody(""));
	CHECK_FALSE(hasBody("\n  "));
	CHECK_FALSE(hasBody(" FOLLOWS other"));
	CHECK(hasBody(" FOLLOWS other SET a = 1"));
	CHECK(hasBody(" BEGIN\nEND"));
}

TEST_CASE("Trigger statement: written for another table")
{
	const auto header = TriggerStatement::Read(
		"CREATE DEFINER = CURRENT_USER TRIGGER IF NOT EXISTS old.t BEFORE INSERT ON old_table FOR EACH ROW\nBEGIN\nEND");
	REQUIRE(header.has_value());
	CHECK(TriggerStatement::Build(*header, "shop", "members") == "CREATE DEFINER = CURRENT_USER TRIGGER IF NOT EXISTS "
		"`shop`.`t` BEFORE INSERT ON `shop`.`members` FOR EACH ROW\nBEGIN\nEND");
}

TEST_CASE("Trigger statement: the template of a new trigger")
{
	CHECK(TriggerStatement::Template("shop", "members", "BEFORE", "INSERT", {}) == "CREATE DEFINER = CURRENT_USER TRIGGER "
		"`shop`.`members_BEFORE_INSERT` BEFORE INSERT ON `members` FOR EACH ROW\nBEGIN\n\nEND");
	const auto header = TriggerStatement::Read(TriggerStatement::Template("shop", "members", "BEFORE", "INSERT",
		{ "members_BEFORE_INSERT", "MEMBERS_before_insert_1" }));
	REQUIRE(header.has_value());
	CHECK(header->name == "members_BEFORE_INSERT_2");
	CHECK(header->HasBody());
}

TEST_CASE("Trigger statement: from what the server says")
{
	CHECK(TriggerStatement::FromServer("shop", "trg", "before", "insert", "users", "root@localhost", "SET NEW.a = 1")
		== "CREATE DEFINER=`root`@`localhost` TRIGGER `shop`.`trg` BEFORE INSERT ON `users` FOR EACH ROW\nSET NEW.a = 1");
	const std::string withAt
		= TriggerStatement::FromServer("s", "t", "AFTER", "UPDATE", "u", "joe@work@10.0.0.%", "SET @a = 1");
	CHECK(Has(withAt, "DEFINER=`joe@work`@`10.0.0.%`"));
	CHECK(TriggerStatement::Read(withAt).has_value());
	CHECK_FALSE(Has(TriggerStatement::FromServer("s", "t", "AFTER", "UPDATE", "u", std::nullopt, "SET @a = 1"), "DEFINER"));
}

TEST_CASE("Trigger definition: its name comes from the text")
{
	CHECK(TriggerDefinition{ "a", "CREATE TRIGGER b BEFORE INSERT ON t FOR EACH ROW SET @x = 1" }.Name() == "b");
	CHECK(TriggerDefinition{ "audit_trg", "CREATE TRIGGER" }.Name() == "audit_trg");
	CHECK(TriggerDefinition{ std::nullopt, "CREATE TRIGGER" }.Name() == "(new trigger)");
}


// #pragma mark - The design


TEST_CASE("Table design: a new table has changes once it has any content")
{
	const TableDesign empty = TableDesign::ForNew({ "shop", "", "InnoDB", "utf8mb4" });
	CHECK(empty.IsNew());
	CHECK_FALSE(empty.HasChanges());
	TableDesign design = empty;
	design.table.name = "orders";
	CHECK(design.HasChanges());
	design = empty;
	design.AddColumn(-1);
	CHECK(design.HasChanges());
}

TEST_CASE("Table design: new columns get a name of their own")
{
	TableDesign design = TableDesign::ForExisting(Users());
	CHECK(design.AddColumn(0) == 1);
	CHECK(design.AddColumn(-1) == 4);
	CHECK(design.AddColumn(1) == 2);
	CHECK(NamesOf(design) == "id NEW COLUMN NEW COLUMN 2 email created_at NEW COLUMN 1");
	CHECK(design.HasPlaceholderName(1));
	CHECK(design.HasPlaceholderName(2));
	CHECK_FALSE(design.HasPlaceholderName(3));
	for (const char* name : { "", "email", "new column", "NEW COLUMN1", "NEW COLUMN x", "NEW COLUMN 1 ", "NEW COLUMN " }) {
		CAPTURE(name);
		design.table.columns[1].name = name;
		CHECK_FALSE(design.HasPlaceholderName(1));
	}

	// One that is on the server already is not new
	design.table.columns[0].name = "NEW COLUMN";
	CHECK_FALSE(design.HasPlaceholderName(0));
}

TEST_CASE("Table design: a column in use is not deleted")
{
	TableDesign design = TableDesign::ForExisting(Users());
	design.table.foreignKeys.push_back({ "fk", { "EMAIL" }, "", "o", { "created_at" } });
	const std::optional<std::string> reason = design.DeleteColumn(1);
	REQUIRE(reason.has_value());
	CHECK(Has(*reason, "\"email\""));
	CHECK(Has(*reason, "index \"uq_email\""));
	CHECK(Has(*reason, "foreign key \"fk\""));

	// That is a column of the other table
	CHECK_FALSE(design.DeleteColumn(2).has_value());
	CHECK(NamesOf(design) == "id email");
}

TEST_CASE("Table design: columns are moved to a gap")
{
	const auto move = [](int column, int gap) {
		TableDesign design = TableDesign::ForNew({ "s", "t" });
		for (const char* name : { "a", "b", "c", "d", "e" })
			design.table.columns.push_back(Added(name, "int"));
		const std::string name = design.table.columns[column].name;
		const int place = design.MoveColumn(column, gap);
		CHECK(design.table.columns[place].name == name);
		return NamesOf(design);
	};
	CHECK(move(3, 0) == "d a b c e");
	CHECK(move(3, 2) == "a b d c e");
	CHECK(move(1, 3) == "a c b d e");
	CHECK(move(1, 5) == "a c d e b");
	CHECK(move(2, 2) == "a b c d e");
	CHECK(move(2, 3) == "a b c d e");
	CHECK(move(2, -3) == "c a b d e");
	CHECK(move(2, 99) == "a b d e c");
}

TEST_CASE("Table design: a new column name goes into the indexes and foreign keys")
{
	TableDesign design = TableDesign::ForExisting(Users());
	design.table.foreignKeys.push_back({ "fk_self", { "email" }, "", "users", { "email" } });
	design.table.foreignKeys.push_back({ "fk_other", { "email" }, "", "o", { "email" } });
	design.RenameColumn(1, "mail");
	CHECK(design.table.indexes[0].parts[0].column == "mail");
	CHECK(design.table.foreignKeys[0].columns[0] == "mail");
	CHECK(design.table.foreignKeys[0].referencedColumns[0] == "mail");
	CHECK(design.table.foreignKeys[1].columns[0] == "mail");
	CHECK(design.table.foreignKeys[1].referencedColumns[0] == "email");

	// And back
	design.table.foreignKeys.clear();
	design.RenameColumn(1, "email");
	CHECK_FALSE(design.HasChanges());
}

TEST_CASE("Table design: new indexes, foreign keys and triggers")
{
	TableDesign design = TableDesign::ForExisting(Users());
	design.table.expressionIndexes = { "idx" };
	CHECK(design.AddIndex(-1) == 1);
	CHECK(design.table.indexes[1].name == "idx_1");
	CHECK(design.table.indexes[1].parts.empty());
	design.AddIndex(1);
	CHECK(design.table.indexes[2].name == "idx_email");
	CHECK(design.table.indexes[2].parts[0].column == "email");
	design.AddForeignKey(1);
	design.AddForeignKey(1);
	CHECK(design.table.foreignKeys[1].name == "fk_users_1");
	design.AddTrigger("AFTER", "UPDATE");
	design.AddTrigger("AFTER", "UPDATE");
	CHECK(design.table.triggers[1].Name() == "users_AFTER_UPDATE_1");

	// A primary key column has a value
	design.SetPrimaryKey(2, true);
	CHECK(design.table.columns[2].isNotNull);

	// Columns are added to an index and taken out
	TableDesign::Toggle(design.table.indexes[2].parts, "id");
	CHECK(IndexDefinition::PartsText(design.table.indexes[2].parts) == "email, id");
	TableDesign::Toggle(design.table.indexes[2].parts, "EMAIL");
	CHECK(IndexDefinition::PartsText(design.table.indexes[2].parts) == "id");
}


// #pragma mark - Reading from the server


TEST_CASE("Table reader: defaults become SQL")
{
	// MySQL shows the bare text
	CHECK(DefaultOf("varchar(10)", "abc", "", false) == "'abc'");
	CHECK(DefaultOf("varchar(10)", "it's", "", false) == "'it\\'s'");
	CHECK(DefaultOf("varchar(10)", "", "", false) == "''");
	CHECK(DefaultOf("varchar(30)", "CURRENT_TIMESTAMP", "", false) == "'CURRENT_TIMESTAMP'");
	CHECK(DefaultOf("int unsigned", "5", "", false) == "5");
	CHECK(DefaultOf("bit(3)", "b'101'", "", false) == "b'101'");
	CHECK(DefaultOf("binary(2)", "0x4142", "", false) == "0x4142");
	CHECK(DefaultOf("date", "2024-01-02", "", false) == "'2024-01-02'");
	CHECK(DefaultOf("datetime(3)", "CURRENT_TIMESTAMP(3)", "DEFAULT_GENERATED", false) == "CURRENT_TIMESTAMP(3)");
	CHECK(DefaultOf("timestamp", "CURRENT_TIMESTAMP", "", false) == "CURRENT_TIMESTAMP");
	CHECK(DefaultOf("varchar(40)", "concat(\\'a\\',uuid())", "DEFAULT_GENERATED", false) == "(concat('a',uuid()))");

	// MariaDB shows SQL
	CHECK(DefaultOf("varchar(10)", "'abc'", "", true) == "'abc'");
	CHECK(DefaultOf("varchar(10)", "NULL", "", true) == "");
	CHECK(DefaultOf("timestamp", "current_timestamp()", "", true) == "current_timestamp()");
}

TEST_CASE("Table reader: what EXTRA says")
{
	const TableDefinition mySql = ReadColumns({
		{ "timestamp(3)", "CURRENT_TIMESTAMP(3)", "DEFAULT_GENERATED on update CURRENT_TIMESTAMP(3) INVISIBLE" },
		{ "int", "", "STORED GENERATED", "(`a` + 1)" },
		{ "int", "", "VIRTUAL GENERATED", "(`a` + 1)" },
	}, false);
	CHECK(mySql.columns[0].onUpdate == "CURRENT_TIMESTAMP(3)");
	CHECK(mySql.columns[0].isInvisible);
	CHECK(mySql.columns[1].IsGenerated());
	CHECK(mySql.columns[1].isStoredGenerated);
	CHECK(mySql.columns[1].defaultValue == "");
	CHECK_FALSE(mySql.columns[2].isStoredGenerated);

	const TableDefinition mariaDb = ReadColumns({
		{ "timestamp", "current_timestamp()", "on update current_timestamp(), INVISIBLE" },
		{ "int", "", "PERSISTENT GENERATED", "`a` + 1" },
	}, true);
	CHECK(mariaDb.columns[0].onUpdate == "current_timestamp()");
	CHECK(mariaDb.columns[0].isInvisible);
	CHECK(mariaDb.columns[1].isStoredGenerated);
	CHECK(mariaDb.charset == "utf8mb4");
}

TEST_CASE("Table reader: indexes")
{
	FakeServer server;
	server.answers["information_schema.TABLES"] = QueryTable({ "ENGINE" });
	server.answers["information_schema.TABLES"].AddRow({ "InnoDB" });
	server.answers["information_schema.COLUMNS"] = QueryTable({ "COLUMN_NAME", "COLUMN_TYPE" });
	for (const char* name : { "a", "b" })
		server.answers["information_schema.COLUMNS"].AddRow({ name, "text" });
	QueryTable rows({ "INDEX_NAME", "COLUMN_NAME", "NON_UNIQUE", "SUB_PART", "COLLATION", "INDEX_TYPE", "IS_VISIBLE" });
	rows.AddRow({ "PRIMARY", "b", "0", "20", "A", "BTREE", "YES" });
	rows.AddRow({ "PRIMARY", "a", "0", std::nullopt, "A", "BTREE", "YES" });
	rows.AddRow({ "ix_expression", "a", "1", std::nullopt, "A", "BTREE", "YES" });
	rows.AddRow({ "ix_expression", std::nullopt, "1", std::nullopt, "A", "BTREE", "YES" });
	rows.AddRow({ "ix_expression", "b", "1", std::nullopt, "A", "BTREE", "YES" });
	rows.AddRow({ "ix_pair", "a", "0", "10", "D", "BTREE", "NO" });
	rows.AddRow({ "ix_pair", "b", "0", std::nullopt, "A", "BTREE", "NO" });
	rows.AddRow({ "ix_place", "a", "1", "32", "A", "SPATIAL", "YES" });
	rows.AddRow({ "ix_words", "b", "1", std::nullopt, std::nullopt, "FULLTEXT", "YES" });
	server.answers["information_schema.STATISTICS"] = rows;
	const TableDefinition table = TableReader::ReadTable(server, "shop", "t", false);

	CHECK(table.columns[0].keyPosition == 2);
	CHECK(table.columns[1].keyPosition == 1);
	CHECK(table.columns[1].keyPrefix == 20);
	CHECK(table.expressionIndexes == std::vector<std::string>{ "ix_expression" });
	REQUIRE(table.indexes.size() == 3);
	CHECK(table.indexes[0].kind == Kind::Unique);
	CHECK(table.indexes[0].isHidden);
	CHECK(IndexDefinition::PartsText(table.indexes[0].parts) == "a(10) DESC, b");
	CHECK(table.indexes[1].kind == Kind::Spatial);
	CHECK(IndexDefinition::PartsText(table.indexes[1].parts) == "a");
	CHECK(table.indexes[2].kind == Kind::FullText);
}

TEST_CASE("Table reader: a table that is not there")
{
	FakeServer server;
	CHECK_THROWS_AS(TableReader::ReadTable(server, "shop", "t", false), DesignError);
}
