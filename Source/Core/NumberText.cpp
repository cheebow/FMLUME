#include "Core/NumberText.h"
#include <cheebow/audio/StrictNumberText.h>

// A thin layer over the strict number parsing of CheebowAudioKit (cheebow::audio::strict, SDK 0.8.0), with the
// Kit's default Policy (an exponent of five digits or more is refused). The rules are those of FMLUME's own
// implementation up to 0.1.1: the Kit's strict parsing was made from it and from POLYBRISK's and FXtend's, and
// gives the same bits (CheebowAudioKit K-8, its D-058; Kit stage 6F-4, docs/DECISIONS.md D-072).
namespace fmlume::text
{
namespace strict = cheebow::audio::strict;

std::optional<double> parseDecimal (std::string_view text) { return strict::parseDecimal (text); }
std::optional<float> parseDecimalFloat (std::string_view text) { return strict::parseDecimalFloat (text); }
std::optional<double> parseValueText (std::string_view text, std::string_view unit) { return strict::parseValueText (text, unit); }
} // namespace fmlume::text
