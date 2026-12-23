#pragma once

#include <cstddef>
#include <vector>

namespace spyhop {

// The kinds of coloured text in the read-only viewers of a cell (JSON, XML, Decode, Hex). The app maps each kind to a
// colour, so the core knows nothing about colours.
enum class CodeColor {
	Bracket,			// JSON { } [ ]
	PropertyName,		// the name of a JSON property or of a decoded parameter
	String,				// a JSON string, an XML attribute value, the characters of a hex dump
	Number,
	Literal,			// JSON true, false and null; an XML entity such as &amp;
	Punctuation,		// JSON : and , - XML < > / = - the offsets of a hex dump
	XmlElement,
	XmlAttribute,
	Comment				// an XML comment, a heading in a decoded value
};

// One coloured stretch of text, in bytes
struct ColorSpan {
	CodeColor color = CodeColor::String;
	size_t start = 0;
	size_t length = 0;

	bool operator==(const ColorSpan&) const = default;
};

} // namespace spyhop
