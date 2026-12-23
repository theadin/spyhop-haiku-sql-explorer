// Ported from ByteSizeTests.cs in the C# app.
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <utility>

#include "core/text/ByteSize.h"

using namespace spyhop;

TEST_CASE("Byte size: the largest fitting unit with the exact count")
{
	const std::pair<uint64_t, const char*> cases[] = {
		// Below 1 KB only the exact count
		{ 0, "0 bytes" },
		{ 1, "1 byte" },
		{ 512, "512 bytes" },
		{ 1023, "1,023 bytes" },
		{ 1024, "1 KB (1,024 bytes)" },
		{ 1536, "1.5 KB (1,536 bytes)" },
		{ 16384, "16 KB (16,384 bytes)" },
		{ 1572864, "1.5 MB (1,572,864 bytes)" },
		{ 1073741824, "1 GB (1,073,741,824 bytes)" },
		{ 5497558138880, "5 TB (5,497,558,138,880 bytes)" },
		// A count that rounds up to 1024 moves to the next unit
		{ 1048575, "1 MB (1,048,575 bytes)" },
		// One decimal is kept only when it is not zero
		{ 1126, "1.1 KB (1,126 bytes)" },
		{ 2048, "2 KB (2,048 bytes)" },
	};
	for (const auto& [bytes, expected] : cases)
		CHECK(ByteSize::Format(bytes) == expected);
	CHECK(ByteSize::Format(9007199254740992).starts_with("8 PB"));
}

TEST_CASE("Byte size: the short form has the unit only")
{
	const std::pair<uint64_t, const char*> cases[] = {
		{ 0, "0 B" },
		{ 512, "512 B" },
		{ 1536, "1.5 KB" },
		{ 1572864, "1.5 MB" },
		{ 1048575, "1 MB" },
		{ 5497558138880, "5 TB" },
	};
	for (const auto& [bytes, expected] : cases)
		CHECK(ByteSize::FormatShort(bytes) == expected);
}
