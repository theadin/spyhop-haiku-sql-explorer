#include "core/store/ResultsStore.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <system_error>

#include "core/store/JsonFile.h"

namespace spyhop {

namespace {

// The file starts and ends with these, so half a file is noticed
constexpr std::string_view kStart = "SpyhopResults1\n";
constexpr std::string_view kEnd = "end\n";

// The length of a value that is NULL
constexpr uint32_t kNull = 0xffffffff;


class Writer {
public:
	explicit Writer(std::ostream& stream) : fStream(stream) {}

	void Bytes(std::string_view bytes) { fStream.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }

	template<typename Number>
	void Value(Number number) { fStream.write(reinterpret_cast<const char*>(&number), sizeof(number)); }

	void Text(std::string_view text)
	{
		Value(static_cast<uint32_t>(text.size()));
		Bytes(text);
	}

private:
	std::ostream& fStream;
};


// Throws when the file is shorter than it says. No length is trusted before it was compared with what is left.
class Reader {
public:
	Reader(std::istream& stream, uint64_t size) : fStream(stream), fLeft(size) {}

	void Bytes(std::string& bytes, uint64_t count)
	{
		Take(count);
		bytes.resize(count);
		Read(bytes.data(), count);
	}

	template<typename Number>
	Number Value()
	{
		Take(sizeof(Number));
		Number number{};
		Read(reinterpret_cast<char*>(&number), sizeof(Number));
		return number;
	}

	std::string Text()
	{
		std::string text;
		Bytes(text, Value<uint32_t>());
		return text;
	}

	// A number of things that need at least one byte each
	uint32_t Count()
	{
		const uint32_t count = Value<uint32_t>();
		if (count > fLeft)
			throw std::runtime_error("the file is damaged");
		return count;
	}

private:
	void Take(uint64_t count)
	{
		if (count > fLeft)
			throw std::runtime_error("the file is damaged");
		fLeft -= count;
	}

	void Read(char* target, uint64_t count)
	{
		fStream.read(target, static_cast<std::streamsize>(count));
		if (!fStream)
			throw std::runtime_error("the file cannot be read");
	}

	std::istream& fStream;
	uint64_t fLeft;
};


void
WriteResult(Writer& writer, const SavedResult& result)
{
	writer.Value(static_cast<int32_t>(result.tabIndex));
	writer.Text(result.tabTitle);
	writer.Text(result.title);
	writer.Text(result.sql);
	writer.Value(static_cast<uint8_t>(result.schema.has_value()));
	writer.Text(result.schema.value_or(""));
	writer.Value(static_cast<uint8_t>(result.isKept));
	writer.Value(static_cast<uint8_t>(result.isSelected));
	writer.Value(static_cast<int64_t>(std::chrono::system_clock::to_time_t(result.readTime)));

	// The columns
	const ResultSet& rows = *result.rows;
	writer.Value(static_cast<uint8_t>(rows.IsTruncated()));
	writer.Value(static_cast<uint8_t>(rows.IsInterrupted()));
	writer.Value(static_cast<uint32_t>(rows.ColumnCount()));
	for (const ResultColumn& column : rows.Columns()) {
		writer.Text(column.name);
		writer.Text(column.typeName);
		writer.Value(static_cast<uint8_t>(column.kind));
	}

	// The rows
	const int rowCount = rows.RowCount();
	writer.Value(static_cast<uint32_t>(rowCount));
	for (int row = 0; row < rowCount; row++) {
		for (int column = 0; column < rows.ColumnCount(); column++) {
			if (const CellValue value = rows.Cell(row, column))
				writer.Text(*value);
			else
				writer.Value(kNull);
		}
	}
}


SavedResult
ReadResult(Reader& reader)
{
	SavedResult result;
	result.tabIndex = reader.Value<int32_t>();
	result.tabTitle = reader.Text();
	result.title = reader.Text();
	result.sql = reader.Text();
	const bool hasSchema = reader.Value<uint8_t>() != 0;
	const std::string schema = reader.Text();
	if (hasSchema)
		result.schema = schema;
	result.isKept = reader.Value<uint8_t>() != 0;
	result.isSelected = reader.Value<uint8_t>() != 0;
	result.readTime = std::chrono::system_clock::from_time_t(reader.Value<int64_t>());

	// The columns
	const bool isTruncated = reader.Value<uint8_t>() != 0;
	const bool isInterrupted = reader.Value<uint8_t>() != 0;
	std::vector<ResultColumn> columns(reader.Count());
	for (ResultColumn& column : columns) {
		column.name = reader.Text();
		column.typeName = reader.Text();
		const uint8_t kind = reader.Value<uint8_t>();
		if (kind > static_cast<uint8_t>(ValueKind::Binary))
			throw std::runtime_error("the file is damaged");
		column.kind = static_cast<ValueKind>(kind);
	}
	if (columns.empty())
		throw std::runtime_error("the file is damaged");
	const size_t columnCount = columns.size();
	result.rows = std::make_shared<ResultSet>(std::move(columns));

	// The rows
	const uint32_t rowCount = reader.Count();
	std::vector<std::string> texts(columnCount);
	std::vector<CellValue> values(columnCount);
	for (uint32_t row = 0; row < rowCount; row++) {
		for (size_t column = 0; column < columnCount; column++) {
			const uint32_t length = reader.Value<uint32_t>();
			if (length == kNull) {
				values[column] = std::nullopt;
			} else {
				reader.Bytes(texts[column], length);
				values[column] = texts[column];
			}
		}
		result.rows->AddRow(values);
	}
	if (isTruncated)
		result.rows->SetTruncated();
	if (isInterrupted)
		result.rows->SetInterrupted();
	return result;
}

} // namespace


bool
ResultsStore::CanSave(const ResultSet& rows)
{
	return rows.RowCount() <= kMaxRowCount && rows.ByteCount() <= kMaxByteCount;
}


ResultsStore::ResultsStore(const std::filesystem::path& dataDirectory)
	:
	fDirectory(dataDirectory / "results")
{
}


std::vector<SavedResult>
ResultsStore::Load(std::string_view connectionId) const
{
	const std::lock_guard lock(fMutex);
	const std::filesystem::path path = PathFor(connectionId);
	std::error_code error;
	const uint64_t size = std::filesystem::file_size(path, error);
	std::ifstream file(path, std::ios::binary);
	if (error || !file)
		return {};
	try {
		Reader reader(file, size);
		std::string mark;
		reader.Bytes(mark, kStart.size());
		if (mark != kStart)
			return {};
		std::vector<SavedResult> results;
		for (uint32_t count = reader.Count(); count > 0; count--)
			results.push_back(ReadResult(reader));
		reader.Bytes(mark, kEnd.size());
		return mark == kEnd ? results : std::vector<SavedResult>();
	} catch (const std::exception&) {
		return {};
	}
}


bool
ResultsStore::Save(std::string_view connectionId, const std::vector<SavedResult>& results, uint64_t ticket)
{
	const std::lock_guard lock(fMutex);
	const std::filesystem::path path = PathFor(connectionId);
	uint64_t& lastTicket = fTickets[path];
	if (ticket < lastTicket || ticket < fMinTicket)
		return true;
	lastTicket = ticket;
	std::error_code error;
	if (results.empty()) {
		std::filesystem::remove(path, error);
		return !error;
	}

	// A temporary file first, so a crash cannot leave half a file. Nobody else may read it, from its first byte on.
	std::filesystem::create_directories(fDirectory, error);
	std::filesystem::path temporaryPath = path;
	temporaryPath += ".tmp";
	{
		std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
		std::filesystem::permissions(temporaryPath, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
			error);
		Writer writer(file);
		writer.Bytes(kStart);
		writer.Value(static_cast<uint32_t>(results.size()));
		for (const SavedResult& result : results)
			WriteResult(writer, result);
		writer.Bytes(kEnd);
		file.close();
		if (!file || error) {
			std::filesystem::remove(temporaryPath, error);
			return false;
		}
	}
	std::filesystem::rename(temporaryPath, path, error);
	return !error;
}


void
ResultsStore::Delete(std::string_view connectionId)
{
	Save(connectionId, {}, NextTicket());
}


void
ResultsStore::DeleteExcept(const std::vector<std::string>& connectionIds)
{
	const std::lock_guard lock(fMutex);
	fMinTicket = NextTicket();
	std::vector<std::filesystem::path> kept;
	for (const std::string& id : connectionIds)
		kept.push_back(PathFor(id));

	// Only the store's own files, also those that a crash left half written
	std::error_code error;
	std::vector<std::filesystem::path> unneeded;
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(fDirectory, error)) {
		const std::string extension = entry.path().extension().string();
		if ((extension == ".results" && std::find(kept.begin(), kept.end(), entry.path()) == kept.end()) || extension == ".tmp")
			unneeded.push_back(entry.path());
	}
	for (const std::filesystem::path& path : unneeded)
		std::filesystem::remove(path, error);
}


std::filesystem::path
ResultsStore::PathFor(std::string_view connectionId) const
{
	return (fDirectory / JsonFile::NameForId(connectionId)).replace_extension(".results");
}

} // namespace spyhop
