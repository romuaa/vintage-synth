#pragma once

// The filter mode choice as three bits (docs/architecture.md 9.9.4.6, 8.21.1). JUCE-free. E4 uses it for the three
// toggles and tests it over all 8 x 3 flips.

#include <array>
#include <cstddef>

namespace bs::ui::model
{
/** The bits (1 low, 2 band, 4 high) of each `filter.mode` choice: Off, Low, Band, High, Low+Band, Band+High, Low+High, All. */
inline constexpr std::array<int, 8> kFilterModeBitsOfChoice { 0, 1, 2, 4, 3, 6, 5, 7 };

/** The choice index whose bits are `bits` (0 ... 7). */
constexpr int filterModeChoiceOfBits (int bits) noexcept
{
    for (int c = 0; c < 8; ++c)
        if (kFilterModeBitsOfChoice[static_cast<std::size_t> (c)] == bits)
            return c;
    return 0;
}

/** The choice after toggle `bit` (0 low, 1 band, 2 high) of choice `choice` is flipped. */
constexpr int filterModeChoiceAfterFlip (int choice, int bit) noexcept
{
    return filterModeChoiceOfBits (kFilterModeBitsOfChoice[static_cast<std::size_t> (choice & 7)] ^ (1 << (bit < 0 ? 0 : bit % 3)));
}
} // namespace bs::ui::model
