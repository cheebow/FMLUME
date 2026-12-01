#include "Core/NumberText.h"
#include <cfloat>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>

namespace fmlume::text
{
namespace
{
bool isDigit (char c) noexcept { return c >= '0' && c <= '9'; }
bool isSpace (char c) noexcept { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
char lowered (char c) noexcept { return c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c; }

std::string_view trimmed (std::string_view text) noexcept
{
    while (! text.empty() && isSpace (text.front())) text.remove_prefix (1);
    while (! text.empty() && isSpace (text.back())) text.remove_suffix (1);
    return text;
}

// Length of the decimal number at the start of `text`; 0 if it does not start with one.
std::size_t numberLength (std::string_view text) noexcept
{
    std::size_t i = 0;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) ++i;
    std::size_t digits = 0;
    for (; i < text.size() && isDigit (text[i]); ++i) ++digits;
    if (i < text.size() && text[i] == '.')
        for (++i; i < text.size() && isDigit (text[i]); ++i) ++digits;
    if (digits == 0) return 0;
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E'))
    {
        std::size_t j = i + 1;
        if (j < text.size() && (text[j] == '+' || text[j] == '-')) ++j;
        const std::size_t firstDigit = j;
        while (j < text.size() && isDigit (text[j])) ++j;
        if (j > firstDigit)
        {
            // A double's exponent has at most three digits; anything longer is refused here,
            // whatever a parser would make of it.
            std::size_t significant = firstDigit;
            while (significant < j && text[significant] == '0') ++significant;
            if (j - significant > 4) return 0;
            i = j;
        }
        // otherwise this 'e' is not part of the number
    }
    return i;
}

bool sameIgnoringCase (std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lowered (a[i]) != lowered (b[i])) return false;
    return true;
}
} // namespace

std::optional<double> parseDecimal (std::string_view text)
{
    if (text.empty() || numberLength (text) != text.size()) return std::nullopt;
    // Known to be a plain decimal number. Only the decimal point depends on the locale, so it is
    // read in the "C" locale. A value outside the range of a double makes the stream fail.
    std::istringstream stream { std::string (text) };
    stream.imbue (std::locale::classic());
    double value = 0.0;
    stream >> value;
    if (stream.fail() || ! std::isfinite (value)) return std::nullopt;
    return value;
}

std::optional<float> parseDecimalFloat (std::string_view text)
{
    const auto value = parseDecimal (text);
    if (! value.has_value() || std::fabs (*value) > (double) FLT_MAX) return std::nullopt;
    return (float) *value;
}

std::optional<double> parseValueText (std::string_view text, std::string_view unit)
{
    text = trimmed (text);
    const std::size_t length = numberLength (text);
    if (length == 0) return std::nullopt;
    const auto rest = trimmed (text.substr (length));
    if (! rest.empty() && (trimmed (unit).empty() || ! sameIgnoringCase (rest, trimmed (unit)))) return std::nullopt;
    return parseDecimal (text.substr (0, length));
}
} // namespace fmlume::text
