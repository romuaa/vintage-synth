#include "bside/params/CutoffText.h"

#include <algorithm>
#include <cmath>

#include "bside/chip/Filter.h"
#include "bside/params/PartMappings.h"

// The text functions of the two cutoff parameters (docs/architecture.md 9.9.5). Text functions can run on any thread of a
// host: nothing here locks, nothing is static and mutable, and the only allocation is the juce::String that is returned.
namespace bs
{
static_assert (std::atomic<const std::atomic<float>*>::is_always_lock_free, "the cutoff text is read from any thread");

namespace
{
using vs::bside::chip::Filter;
using vs::bside::chip::Model;

constexpr float kRegisterMax = static_cast<float> (map::kCutoffMax);

struct Number
{
    bool found = false;
    double value = 0.0; // may be infinite ("1e999"): the caller decides
    int end = 0;        // index just after the number
};

bool isDigit (juce::juce_wchar c) noexcept { return c >= '0' && c <= '9'; }

/** The number that starts at `from` (after spaces): an optional sign, digits with one "." or "," as decimal mark, an optional
    exponent. A locale-free hand parser (strtod follows the C locale of the host process). */
Number numberAt (const juce::String& t, int from) noexcept
{
    Number n;
    const int len = t.length();
    int i = from;
    while (i < len && juce::CharacterFunctions::isWhitespace (t[i]))
        ++i;
    bool negative = false;
    if (i < len && (t[i] == '-' || t[i] == '+'))
    {
        negative = t[i] == '-';
        ++i;
    }
    double mantissa = 0.0;
    int digits = 0, fractionDigits = 0;
    bool afterMark = false;
    for (; i < len; ++i)
    {
        const auto c = t[i];
        if (isDigit (c))
        {
            mantissa = mantissa * 10.0 + static_cast<double> (c - '0');
            ++digits;
            if (afterMark)
                ++fractionDigits;
        }
        else if ((c == '.' || c == ',') && ! afterMark && i + 1 < len && isDigit (t[i + 1]) )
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
        return n;
    int exponent = 0;
    if (i < len && (t[i] == 'e' || t[i] == 'E'))
    {
        int j = i + 1;
        bool expNegative = false;
        if (j < len && (t[j] == '-' || t[j] == '+'))
        {
            expNegative = t[j] == '-';
            ++j;
        }
        if (j < len && isDigit (t[j]))
        {
            int e = 0;
            for (; j < len && isDigit (t[j]); ++j)
                e = std::min (e * 10 + static_cast<int> (t[j] - '0'), 100000);
            exponent = expNegative ? -e : e;
            i = j;
        }
    }
    const int scale = exponent - fractionDigits;
    double v = mantissa;
    if (scale != 0 && mantissa > 0.0)
        v = scale > 400 ? HUGE_VAL : (scale < -800 ? 0.0 : mantissa * std::pow (10.0, scale));
    n.found = true;
    n.value = negative ? -v : v;
    n.end = i;
    return n;
}

/** The unit after a number: 1 = kHz ("khz", or "k" not followed by a letter), 0 = Hz ("hz"), -1 = none. */
int unitAt (const juce::String& t, int from) noexcept
{
    const int len = t.length();
    int i = from;
    while (i < len && juce::CharacterFunctions::isWhitespace (t[i]))
        ++i;
    auto lower = [&] (int k) { return k < len ? static_cast<juce::juce_wchar> (juce::CharacterFunctions::toLowerCase (t[k])) : juce::juce_wchar (0); };
    if (lower (i) == 'k')
    {
        if (lower (i + 1) == 'h' && lower (i + 2) == 'z')
            return 1;
        const auto next = lower (i + 1);
        return juce::CharacterFunctions::isLetter (next) ? -1 : 1;
    }
    if (lower (i) == 'h' && lower (i + 1) == 'z')
        return 0;
    return -1;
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
    // The Hz are those of the register shown in parentheses (the value rounded to an integer, as the chip stores it), so that the
    // text of a value between two registers reads back to the register and shows the same text again.
    const int shown = juce::roundToInt (v);
    const double hz = Filter::cutoffCurveHz (mv.model == 0 ? Model::A : Model::B, static_cast<double> (shown), mv.variationPercent / 100.0);
    return hzText (hz) + " (" + juce::String (shown) + ")";
}

float CutoffParameter::getValueForText (const juce::String& text) const
{
    const float def = static_cast<const juce::AudioProcessorParameter&> (*this).getDefaultValue(); // public there, private in AudioParameterFloat
    // Text that names nan or infinity has no usable value (decisions.md "M8 release hardening: typed parameter text").
    if (text.containsIgnoreCase ("nan") || text.containsIgnoreCase ("inf"))
        return def;

    double registerValue = 0.0;
    // (1) a number inside parentheses is a register value
    Number n;
    const int open = text.indexOfChar ('(');
    if (open >= 0)
        n = numberAt (text, open + 1);
    if (n.found)
        registerValue = n.value;
    else
    {
        n = numberAt (text, 0);
        // the first number may sit after other text ("abc 12"): look for the first digit
        for (int i = 0; ! n.found && i < text.length(); ++i)
            if (isDigit (text[i]))
            {
                // include a sign directly in front of the digit
                n = numberAt (text, i > 0 && (text[i - 1] == '-' || text[i - 1] == '+') ? i - 1 : i);
                break;
            }
        if (! n.found)
            return def;
        if (! std::isfinite (n.value))
            return def;
        const int unit = unitAt (text, n.end);
        if (unit < 0)
            registerValue = n.value; // (3) a bare number is a register value
        else
        {
            const double hz = n.value * (unit == 1 ? 1000.0 : 1.0);
            if (! std::isfinite (hz))
                return def;
            const auto mv = currentModelAndVariation();
            registerValue = map::cutoffRegisterForHz (mv.model == 0 ? Model::A : Model::B, mv.variationPercent / 100.0, hz);
        }
    }
    if (! std::isfinite (registerValue))
        return def;
    return convertTo0to1 (static_cast<float> (std::clamp (registerValue, 0.0, static_cast<double> (kRegisterMax))));
}
} // namespace bs
