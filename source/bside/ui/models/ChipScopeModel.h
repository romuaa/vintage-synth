#pragma once

// Oscillator scope model (docs/architecture.md 9.9.4.1). JUCE-free. STUB (E1c): declares the interface; E3 computes the
// picture through the engine's own path (a chip::Chip, a ChipProgramSink and a ProgramEngine).

#include "bside/params/PartParamList.h"

#include <array>

namespace bs::ui::model
{
class ChipScopeModel
{
public:
    static constexpr int kPoints = 512;

    /** Recomputes the picture of oscillator `osc` (0 ... 2) for these parameters and the chip clock choice (0 or 1).
        Message thread only; never on the audio thread. The stub writes a flat line. */
    void update (const PartParams& params, int clockChoice, int osc);
    const std::array<float, kPoints>& samples() const noexcept { return points; }

private:
    std::array<float, kPoints> points {};
};
} // namespace bs::ui::model
