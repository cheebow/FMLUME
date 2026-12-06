// Numbers typed as text: value boxes of the editor and the text a host hands to a parameter.
//
// A text is a number only when all of it is one number: "loud" is not 0 and "12abc34" is neither
// 1234 nor 12. The caller keeps its current value when nothing is returned. The decimal point is
// always '.', whatever locale the host set for the process. No JUCE dependency (LEGACY-004).
// Since Kit stage 6F-4 (docs/DECISIONS.md D-072) these call CheebowAudioKit's strict number parsing
// (cheebow::audio::strict, the Kit's default Policy), which has the same rules; the declarations and their meaning are unchanged.
#pragma once
#include <optional>
#include <string_view>

namespace fmlume::text
{
// The whole text is one decimal number ([+-] digits [. digits] [e [+-] digits], at least one digit
// before the exponent) and fits a double. Spaces, "inf", "nan" and hex are not numbers; neither is
// a magnitude a double cannot hold ("1e999"): no infinity, no wrapped value.
std::optional<double> parseDecimal (std::string_view text);

// parseDecimal, limited to what a float can hold.
std::optional<float> parseDecimalFloat (std::string_view text);

// A typed value: a number and, optionally, its unit ("-6", "-6 dB", "-6db", " 120 ms "). Leading and
// trailing spaces and spaces before the unit are allowed; the unit is not case sensitive.
// Anything else is no value.
std::optional<double> parseValueText (std::string_view text, std::string_view unit);
} // namespace fmlume::text
