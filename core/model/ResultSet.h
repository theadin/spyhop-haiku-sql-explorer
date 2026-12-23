#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string_view>
#include <vector>

#include "core/model/ResultColumn.h"

namespace spyhop {

// The rows of one result. The worker thread adds rows while the screen reads the rows that are already there; every
// function can be called from any thread.
//
// The values are stored one after another in large blocks of memory that never move, so a million rows do not need a
// million small allocations, and a value that was read stays valid for as long as the result set exists.
class ResultSet {
public:
	explicit ResultSet(std::vector<ResultColumn> columns);

	ResultSet(const ResultSet&) = delete;
	ResultSet& operator=(const ResultSet&) = delete;

	const std::vector<ResultColumn>& Columns() const { return fColumns; }
	int ColumnCount() const { return static_cast<int>(fColumns.size()); }

	// Adds a copy of a row, with one value for each column. The values of a row must be less than 2 GB together; both
	// servers allow at most 1 GB.
	void AddRow(const std::vector<CellValue>& values);

	int RowCount() const;
	CellValue Cell(int row, int column) const;

	// Size of all values in bytes
	uint64_t ByteCount() const { return fByteCount; }

	// True when reading stopped because the row limit was reached
	bool IsTruncated() const { return fIsTruncated; }
	void SetTruncated() { fIsTruncated = true; }

	// True when reading was cut short because the user pressed Stop or the connection failed. Unlike with the row limit,
	// nobody knows how many rows are missing.
	bool IsInterrupted() const { return fIsInterrupted; }
	void SetInterrupted() { fIsInterrupted = true; }

private:
	char* Allocate(size_t size);

	const std::vector<ResultColumn> fColumns;

	// Guards the fields below
	mutable std::mutex fMutex;
	std::vector<std::unique_ptr<char[]>> fBlocks;
	char* fFree = nullptr;
	size_t fFreeSize = 0;

	// Where each row starts. A row is the end position of every value (see ResultSet.cpp), followed by the values.
	std::vector<const char*> fRows;

	std::atomic<uint64_t> fByteCount{ 0 };
	std::atomic<bool> fIsTruncated{ false };
	std::atomic<bool> fIsInterrupted{ false };
};

} // namespace spyhop
