#include "bside/params/CutoffText.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "bside/chip/Filter.h"
#include "bside/params/PartMappings.h"

// The text functions of the two cutoff parameters (docs/architecture.md 9.9.5). Text functions can run on any thread of a
// host: nothing here locks, nothing is static and mutable, and the only allocation is the juce::String that is returned.
//
// Typed text is classified by hand on ASCII and a few named space characters. The wide-character C functions (iswspace,
// iswalpha, towlower: also JUCE's isWhitespace and isLetter, which call them) depend on LC_CTYPE, which a host may set, so
// they are not used: the same text gives the same value under every locale.
namespace bs
{
static_assert (std::atomic<const std::atomic<float>*>::is_always_lock_free, "the cutoff text is read from any thread");

namespace
{
using vs::bside::chip::Filter;
using vs::bside::chip::Model;
using Char = juce::juce_wchar;

constexpr float kRegisterMax = static_cast<float> (map::kCutoffMax);
constexpr int kMaxTypedChars = 256; // longer input is not a cutoff: the default, without scanning it

/** The typed text as code points on the stack (no allocation); `n < 0` when it is longer than kMaxTypedChars. */
struct Typed
{
    std::array<Char, kMaxTypedChars + 1> c {};
    int n = 0;
    Char at (int i) const noexcept { return i >= 0 && i < n ? c[static_cast<size_t> (i)] : Char (0); }
};

Typed typedFrom (const juce::String& text) noexcept
{
    Typed t;
    auto p = text.getCharPointer();
    while (! p.isEmpty())
    {
        if (t.n >= kMaxTypedChars)
        {
            t.n = -1;
            return t;
        }
        t.c[static_cast<size_t> (t.n++)] = p.getAndAdvance();
    }
    return t;
}

bool isDigit (Char c) noexcept { return c >= '0' && c <= '9'; }
bool isAsciiLetter (Char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
Char lower (Char c) noexcept { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
/** Space, tab, line ends, no-break space (U+00A0), thin space (U+2009), narrow no-break space (U+202F). */
bool isSpace (Char c) noexcept { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x00A0 || c == 0x2009 || c == 0x202F; }

bool containsWord (const Typed& t, const char* word) noexcept
{
    const int len = static_cast<int> (std::char_traits<char>::length (word));
    for (int i = 0; i + len <= t.n; ++i)
    {
        int k = 0;
        while (k < len && lower (t.c[static_cast<size_t> (i + k)]) == static_cast<Char> (word[k]))
            ++k;
        if (k == len)
            return true;
    }
    return false;
}

bool wordAt (const Typed& t, int i, const char* word) noexcept
{
    for (int k = 0; word[k] != 0; ++k)
        if (lower (t.at (i + k)) != static_cast<Char> (word[k]))
            return false;
    return true;
}

int skipSpaces (const Typed& t, int i) noexcept
{
    while (i < t.n && isSpace (t.at (i)))
        ++i;
    return i;
}

/** The unit after a number (spaces allowed before it): 1 = kHz ("kilohertz", "khz", or "k" not followed by a letter, so "12k5" is
    12 kHz), 0 = Hz ("hertz", "hz"), -1 = none (so "5 MHz" is not a frequency: the bare register 5). Any case, ASCII. */
int unitAt (const Typed& t, int from) noexcept
{
    const int i = skipSpaces (t, from);
    if (wordAt (t, i, "kilohertz") || wordAt (t, i, "khz"))
        return 1;
    if (wordAt (t, i, "hertz") || wordAt (t, i, "hz"))
        return 0;
    if (lower (t.at (i)) == 'k')
        return isAsciiLetter (t.at (i + 1)) ? -1 : 1;
    return -1;
}

struct Number
{
    bool found = false;
    double value = 0.0; // may be infinite ("1e999"): the caller decides
    int unit = -1;      // see unitAt
};

/** The number that starts at `from` (after spaces) and the unit after it. An optional sign, digits with one "." or "," as the
    decimal mark (so "2,400 Hz" is 2.4 Hz: no comma thousands separator), an optional exponent. Digits grouped by ONE space
    character and exactly three digits, followed by a unit, are one number ("12 000 Hz" is 12 kHz); nothing like that for a bare
    number ("12 000" is 12). A hand parser, locale-free (strtod follows the C locale of the host process). */
Number numberAt (const Typed& t, int from) noexcept
{
    Number r;
    int i = skipSpaces (t, from);
    bool negative = false;
    if (t.at (i) == '-' || t.at (i) == '+')
    {
        negative = t.at (i) == '-';
        ++i;
    }
    double mantissa = 0.0;
    int digits = 0, fractionDigits = 0;
    bool afterMark = false;
    for (; i < t.n; ++i)
    {
        const auto c = t.at (i);
        if (isDigit (c))
        {
            mantissa = mantissa * 10.0 + static_cast<double> (c - '0');
            ++digits;
            if (afterMark)
                ++fractionDigits;
        }
        else if ((c == '.' || c == ',') && ! afterMark && isDigit (t.at (i + 1)))
            afterMark = true;
        else if ((c == '.' || c == ',') && ! afterMark && digits > 0) // "5." : the mark ends the number
        {
            ++i;
            break;
        }
        else
            break;
    }
    if (digits == 0)
        return r;
    int exponent = 0;
    bool hasExponent = false;
    if (lower (t.at (i)) == 'e')
    {
        int j = i + 1;
        bool expNegative = false;
        if (t.at (j) == '-' || t.at (j) == '+')
        {
            expNegative = t.at (j) == '-';
            ++j;
        }
        if (isDigit (t.at (j)))
        {
            int e = 0;
            for (; isDigit (t.at (j)); ++j)
                e = std::min (e * 10 + static_cast<int> (t.at (j) - '0'), 100000);
            exponent = expNegative ? -e : e;
            hasExponent = true;
            i = j;
        }
    }
    if (! afterMark && ! hasExponent && ! isDigit (t.at (i)))
    {
        // space-grouped thousands before a unit: digits, one space, exactly three digits ("12 000 Hz")
        int j = i, groups = 0;
        double grouped = mantissa;
        while (isSpace (t.at (j)) && ! isSpace (t.at (j + 1)) && isDigit (t.at (j + 1)) && isDigit (t.at (j + 2)) && isDigit (t.at (j + 3))
               && ! isDigit (t.at (j + 4)))
        {
            grouped = grouped * 1000.0 + static_cast<double> ((t.at (j + 1) - '0') * 100 + (t.at (j + 2) - '0') * 10 + (t.at (j + 3) - '0'));
            j += 4;
            ++groups;
        }
        if (groups > 0 && unitAt (t, j) >= 0)
        {
            mantissa = grouped;
            i = j;
        }
    }
    const int scale = exponent - fractionDigits;
    double v = mantissa;
    if (scale != 0 && mantissa > 0.0)
        v = scale > 400 ? HUGE_VAL : (scale < -800 ? 0.0 : mantissa * std::pow (10.0, scale));
    r.found = true;
    r.value = negative ? -v : v;
    r.unit = unitAt (t, i);
    return r;
}

/** "460 Hz", "2.41 kHz", "14.6 kHz": the unit is chosen after rounding. */
juce::String hzText (double hz)
{
    if (! std::isfinite (hz) || hz < 0.0)
        hz = 0.0;
    const auto whole = static_cast<long long> (std::floor (hz + 0.5));
    if (whole < 1000)
        return juce::String (static_cast<int> (whole)) + " Hz";
    const auto hundredths = static_cast<long long> (std::floor (hz / 10.0 + 0.5)); // kHz with two decimals
    if (hundredths < 1000)
    {
        const auto frac = static_cast<int> (hundredths % 100);
        return juce::String (static_cast<int> (hundredths / 100)) + "." + (frac < 10 ? "0" : "") + juce::String (frac) + " kHz";
    }
    const auto tenths = static_cast<long long> (std::floor (hz / 100.0 + 0.5)); // one decimal
    return juce::String (static_cast<int> (tenths / 10)) + "." + juce::String (static_cast<int> (tenths % 10)) + " kHz";
}
} // namespace

juce::String CutoffParameter::getText (float normalised, int) const
{
    if (textOverride)
        return textOverride (normalised);
    const float v = std::isfinite (normalised) ? convertFrom0to1 (std::clamp (normalised, 0.0f, 1.0f)) : 0.0f;
    const auto mv = currentModelAndVariation();
    // The Hz are those of the value itself (the engine plays fractional registers in Smooth resolution); only the number in
    // parentheses is rounded, half up as the engine's Authentic resolution rounds.
    const double hz = Filter::cutoffCurveHz (mv.model == 0 ? Model::A : Model::B, static_cast<double> (v), mv.variationPercent / 100.0);
    return hzText (hz) + " (" + juce::String (static_cast<int> (std::floor (static_cast<double> (v) + 0.5))) + ")";
}

float CutoffParameter::getValueForText (const juce::String& text) const
{
    const float def = static_cast<const juce::AudioProcessorParameter&> (*this).getDefaultValue(); // public there, private in AudioParameterFloat
    const Typed t = typedFrom (text);
    if (t.n < 0)
        return def;
    // Text that names nan or infinity has no usable value (decisions.md "M8 release hardening: typed parameter text").
    if (containsWord (t, "nan") || containsWord (t, "inf"))
        return def;

    int open = -1;
    for (int i = 0; i < t.n && open < 0; ++i)
        if (t.at (i) == '(')
            open = i;

    // (1) a number inside parentheses is a register value, unless a unit follows it inside them ("(2.4 kHz)")
    Number n;
    if (open >= 0)
        n = numberAt (t, open + 1);
    if (! n.found)
    {
        // (2), (3) the first number of the text (a sign directly in front of its first digit belongs to it)
        for (int i = 0; ! n.found && i < t.n; ++i)
            if (isDigit (t.at (i)))
                n = numberAt (t, i > 0 && (t.at (i - 1) == '-' || t.at (i - 1) == '+') ? i - 1 : i);
        if (! n.found)
            return def;
    }
    if (! std::isfinite (n.value))
        return def;

    double registerValue = n.value; // a bare number is a register value
    if (n.unit >= 0)
    {
        const double hz = n.value * (n.unit == 1 ? 1000.0 : 1.0);
        if (! std::isfinite (hz))
            return def;
        const auto mv = currentModelAndVariation();
        registerValue = map::cutoffRegisterForHz (mv.model == 0 ? Model::A : Model::B, mv.variationPercent / 100.0, hz);
    }
    if (! std::isfinite (registerValue))
        return def;
    return convertTo0to1 (static_cast<float> (std::clamp (registerValue, 0.0, static_cast<double> (kRegisterMax))));
}
} // namespace bs
