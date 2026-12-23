#include "core/model/ResultSet.h"

#include <cstring>
#include <stdexcept>

namespace spyhop {

namespace {

constexpr size_t kBlockSize = 256 * 1024;

// The end position of a value has this bit when the value is NULL
constexpr uint32_t kNullFlag = 0x80000000;


// The values can start at any address, so the positions are copied instead of read in place
uint32_t
ReadEnd(const char* row, int column)
{
	uint32_t end = 0;
	std::memcpy(&end, row + column * sizeof(uint32_t), sizeof(uint32_t));
	return end;
}

} // namespace


ResultSet::ResultSet(std::vector<ResultColumn> columns)
	:
	fColumns(std::move(columns))
{
}


void
ResultSet::AddRow(const std::vector<CellValue>& values)
{
	if (values.size() != fColumns.size())
		throw std::invalid_argument("a row needs one value for each column");

	size_t valuesSize = 0;
	for (const CellValue& value : values)
		valuesSize += value ? value->size() : 0;
	if (valuesSize >= kNullFlag)
		throw std::length_error("the row is too large");

	const std::lock_guard lock(fMutex);
	const size_t headerSize = values.size() * sizeof(uint32_t);
	char* row = Allocate(headerSize + valuesSize);

	// First the end positions, then the values
	uint32_t end = 0;
	for (size_t i = 0; i < values.size(); i++) {
		if (values[i] && !values[i]->empty()) {
			std::memcpy(row + headerSize + end, values[i]->data(), values[i]->size());
			end += static_cast<uint32_t>(values[i]->size());
		}
		const uint32_t entry = values[i] ? end : end | kNullFlag;
		std::memcpy(row + i * sizeof(uint32_t), &entry, sizeof(entry));
	}
	fRows.push_back(row);
	fByteCount += valuesSize;
}


int
ResultSet::RowCount() const
{
	const std::lock_guard lock(fMutex);
	return static_cast<int>(fRows.size());
}


CellValue
ResultSet::Cell(int row, int column) const
{
	const char* data = nullptr;
	{
		const std::lock_guard lock(fMutex);
		data = fRows.at(row);
	}

	// The row itself never changes once it was added, so it is read without the lock
	const uint32_t end = ReadEnd(data, column);
	if ((end & kNullFlag) != 0)
		return std::nullopt;
	const uint32_t start = column == 0 ? 0 : ReadEnd(data, column - 1) & ~kNullFlag;
	return std::string_view(data + fColumns.size() * sizeof(uint32_t) + start, end - start);
}


// Memory for one row. A row that is larger than a block gets a block of its own.
char*
ResultSet::Allocate(size_t size)
{
	if (size > kBlockSize) {
		fBlocks.push_back(std::make_unique_for_overwrite<char[]>(size));
		return fBlocks.back().get();
	}
	if (size > fFreeSize || fFree == nullptr) {
		fBlocks.push_back(std::make_unique_for_overwrite<char[]>(kBlockSize));
		fFree = fBlocks.back().get();
		fFreeSize = kBlockSize;
	}
	char* memory = fFree;
	fFree += size;
	fFreeSize -= size;
	return memory;
}

} // namespace spyhop
