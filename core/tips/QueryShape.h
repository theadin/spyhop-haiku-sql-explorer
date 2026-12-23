#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/sql/JoinContextParser.h"

namespace spyhop {

// A column as written in a query
struct ColumnRef {
	// The table name or alias in front of it
	std::optional<std::string> qualifier;
	std::string column;

	// "o.status", or "status"
	std::string Text() const { return qualifier ? *qualifier + "." + column : column; }
};


// One comparison of a column in a WHERE or JOIN condition. A comparison of two columns is reported twice, once for each
// column.
struct ColumnPredicate {
	enum class Operator {
		Equal,
		NullSafeEqual,			// <=>
		InList,					// also IN (SELECT ...)
		NotInList,
		Range,					// < > <= >= BETWEEN
		NotEqual,
		LikePrefix,				// the pattern starts with fixed text, so an index can be used
		LikeLeadingWildcard,	// the pattern starts with % or _, so no index can be used
		LikeUnknown,			// the pattern is not known
		IsNull,
		Other					// NOT LIKE, REGEXP, IS NOT NULL, a < b, ...
	};

	// What the column is compared to
	enum class Operand {
		None,
		Number,
		String,
		Placeholder,	// ? @name :name $1
		Null,
		Constant,		// a value that does not depend on a column: NOW(), 1 + 2
		Subquery,
		Column
	};

	ColumnRef column;
	Operator comparison = Operator::Other;

	// The column is inside a function or a calculation, which stops the server from using an index on it
	bool isWrapped = false;

	Operand compared = Operand::None;

	// The other side when that is a column
	std::optional<ColumnRef> otherColumn;

	// The comparison is part of an OR or under a NOT, so it does not narrow the rows by itself
	bool isInOrGroup = false;

	// It is part of a JOIN ... ON or USING condition
	bool isFromJoin = false;
};


// What the text of a SELECT, UPDATE or DELETE says about how it reads its tables. It is a good guess and no proof: only
// the text is looked at, and only the main query, not its subqueries.
struct QueryShape {
	enum class Kind {
		Select,
		Update,
		Delete
	};

	struct OrderItem {
		ColumnRef column;
		bool isDescending = false;
	};

	Kind kind = Kind::Select;

	// In order of appearance
	std::vector<TableReference> tables;
	std::vector<ColumnPredicate> predicates;

	// For every OR the different columns it compares
	std::vector<std::vector<ColumnRef>> orGroups;

	bool hasWhere = false;
	// The WHERE has an OR outside any parentheses
	bool hasTopLevelOr = false;
	// The select list has * or table.*
	bool selectsStar = false;
	bool hasLimit = false;
	// The rows that LIMIT skips; empty when there is no offset or it is a parameter
	std::optional<int64_t> offset;
	bool hasOrderBy = false;
	// Plain columns only: positions and expressions are left out
	std::vector<OrderItem> orderBy;
	bool isOrderedByRand = false;
	bool hasGroupBy = false;
	bool hasSubquery = false;
	bool hasInSubquery = false;
	bool hasNotInSubquery = false;
	// UNION, INTERSECT or EXCEPT. No tables or conditions are reported then.
	bool hasUnion = false;
	// A UNION without ALL
	bool isUnionDistinct = false;
	// USE, FORCE or IGNORE INDEX
	bool hasIndexHint = false;
	// Something could not be read: a derived table, a table function, odd syntax
	bool isPartial = false;

	// Empty for other statements, also for a SELECT behind WITH or in parentheses. The text must be one statement; a
	// delimiter behind it is fine.
	static std::optional<QueryShape> Parse(std::string_view statement);
};

} // namespace spyhop
