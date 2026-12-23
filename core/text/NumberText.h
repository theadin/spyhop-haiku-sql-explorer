#pragma once

#include <cstdint>
#include <string>

// Numbers written the way people read them, the same in every locale
namespace spyhop::NumberText {

// "1,572,864"
std::string WithThousands(uint64_t number);

// A number of zero or more with this many decimals and thousands separators: "1,234.50"
std::string Fixed(double number, int decimals);

} // namespace spyhop::NumberText
