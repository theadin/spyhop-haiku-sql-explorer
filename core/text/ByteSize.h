#pragma once

#include <cstdint>
#include <string>

// Writes a byte count the way people read it
namespace spyhop::ByteSize {

// The size in the largest fitting unit followed by the exact count: "1.5 MB (1,572,864 bytes)"
std::string Format(uint64_t bytes);

// The size in the largest fitting unit only, for places where space is tight: "1.5 MB", "512 B"
std::string FormatShort(uint64_t bytes);

} // namespace spyhop::ByteSize
