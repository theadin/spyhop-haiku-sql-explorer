#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/grid/GridSelection.h"
#include "core/model/ResultColumn.h"
#include "core/text/TextSearch.h"

namespace spyhop {

// Finds a text in the cells of a result and walks through them, row by row and from left to right. It looks at the whole
// values, not only at the part a cell shows. NULL and binary values never match.
//
// Cells are given by their row on screen and the number of their column in the result, so hidden columns do not change
// the numbers.
class GridFind {
public:
	// The search stops here, because one letter in a huge result would find too much
	static constexpr size_t kMaxMatchCount = 100000;

	// What the grid shows now
	struct Rows {
		int count = 0;
		// Which row it is in the result, to find it again after sorting
		std::function<int(int row)> idOf;
		std::function<CellValue(int row, int column)> valueOf;
		// In rising order
		std::vector<int> columns;
		std::vector<ResultColumn> columnInfo;
	};

	// The user is at another match, or at the same one again. The grid shows it.
	std::function<void()> onMoved;

	// ---- What to look for ----

	void SetText(const std::string& text);
	const std::string& Text() const { return fText; }
	void SetOptions(const TextSearch::Options& options);
	const TextSearch::Options& Options() const { return fOptions; }

	// Starts to look for the text, from a cell on. Nothing is found while it is closed. The text stays for the next time.
	void Open(const std::optional<GridCell>& start);
	void Close();
	bool IsOpen() const { return fIsOpen; }

	void Step(bool isForward);

	// The grid shows something else: other rows or columns, or another order. Rows before the first changed one are not
	// looked at again. The current match stays the current one when it still matches.
	void Update(Rows rows, int firstChangedRow = 0);

	// ---- What was found ----

	const std::vector<GridCell>& Matches() const { return fMatches; }
	bool IsMatch(GridCell cell) const;
	std::optional<GridCell> Current() const;
	bool HasError() const { return fIsOpen && fHasError; }

	// "3 of 120", "120 matches", "No results", what is wrong with the regular expression, or empty
	std::string StatusText() const;

private:
	void Search(int firstRow);
	void SearchFromAnchor();
	void SetCurrent(int index);
	int FirstAtOrAfter(GridCell cell) const;
	std::optional<GridCell> AnchorNow() const;

	std::string fText;
	TextSearch::Options fOptions;
	bool fIsOpen = false;
	bool fHasError = false;
	Rows fRows;

	std::vector<GridCell> fMatches;
	bool fIsLimited = false;
	int fCurrent = -1;

	// Where the next search or step starts, and which row of the result that is
	std::optional<GridCell> fAnchor;
	int fAnchorId = -1;
};

} // namespace spyhop
