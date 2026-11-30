#pragma once

// The filter mode choice as three bits (docs/architecture.md 9.9.4.6, 8.21.1). JUCE-free. The three toggles of the Filter +
// Chip page flip one bit each and write the resulting choice in one gesture; the tests run all 8 x 3 flips.

#include "common/ui/models/SegmentModel.h"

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

/** The bits of a choice (any int is taken modulo 8). */
constexpr int filterModeBitsOfChoice (int choice) noexcept
{
    return kFilterModeBitsOfChoice[static_cast<std::size_t> (choice & 7)];
}

/** Whether toggle `bit` (0 low, 1 band, 2 high) is on in `choice`. */
constexpr bool filterModeHasBit (int choice, int bit) noexcept
{
    return (filterModeBitsOfChoice (choice) & (1 << (bit < 0 ? 0 : bit % 3))) != 0;
}

/** The choice after toggle `bit` (0 low, 1 band, 2 high) of choice `choice` is flipped. */
constexpr int filterModeChoiceAfterFlip (int choice, int bit) noexcept
{
    return filterModeChoiceOfBits (filterModeBitsOfChoice (choice) ^ (1 << (bit < 0 ? 0 : bit % 3)));
}

/** The interaction of the three toggles: a press flips one bit of the choice the parameter has NOW and writes the new
    choice; one press is one gesture (begin at the press, one value, end at the release), as a segmented switch's. */
class FilterModeToggleModel
{
public:
    explicit FilterModeToggleModel (vs::ui::ParamTarget& target) noexcept : segments (target, 8) {}

    /** The choice the parameter has now (0 ... 7). */
    int choice() const noexcept { return segments.index(); }
    bool isOn (int bit) const noexcept { return filterModeHasBit (choice(), bit); }
    void press (int bit) { segments.press (filterModeChoiceAfterFlip (choice(), bit)); }
    void release() { segments.release(); }
    void cancel() { segments.cancel(); }
    bool isInGesture() const noexcept { return segments.isInGesture(); }

private:
    vs::ui::model::SegmentModel segments;
};
} // namespace bs::ui::model
