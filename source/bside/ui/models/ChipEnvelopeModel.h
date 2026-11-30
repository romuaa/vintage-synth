#pragma once

// Loudness envelope model (docs/architecture.md 9.9.4.2). JUCE-free. STUB (E1c): declares the interface; E3 reads the
// chip's own envelope through the scope's engine path.

#include "bside/params/PartParamList.h"

#include <array>

namespace bs::ui::model
{
class ChipEnvelopeModel
{
public:
    static constexpr int kPointsPerSegment = 256;

    /** Recomputes the curve of oscillator `osc` (0 ... 2): its level over time, attack, decay, sustain and release as
        fractions of the view (0 ... 1). Message thread only. The stub writes a flat line at the sustain level. */
    void update (const PartParams& params, int osc);
    const std::array<float, 3 * kPointsPerSegment>& levels() const noexcept { return curve; }

private:
    std::array<float, 3 * kPointsPerSegment> curve {};
};
} // namespace bs::ui::model
