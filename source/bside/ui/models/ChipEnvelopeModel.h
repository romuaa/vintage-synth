#pragma once

// Loudness envelope model (docs/architecture.md 9.9.4.2). JUCE-free; message thread only, never on the audio thread.
//
// The curve is the chip's own envelope, through the scope's engine path: a chip::Chip with a ChipProgramSink and a
// ProgramEngine set from hostInputsAtRest (params, 60, 1.0), note-on with the empty program under Clean (the
// envelope bytes and the gate are the engine's writes). The chip first runs kPreRollCycles from power-on, so the
// power-on envelope (0xAA, releasing) has reached 0 and the note starts from silence as on a voice that has been idle.
// Then chip.envelope (N - 1) is followed with advanceCycles:
//   - attack: from the note-on to the first cycle at which the counter is 0xFF;
//   - decay: to the first cycle at which the phase is decay/sustain and the counter equals the sustain level
//     (setting x 0x11); the gate is cleared there (engine.noteOff), or 24 s of chip time after the end of the attack
//     (the longest decay, from full level to 0, takes about 24 s: the cap is a guard, so every decay reaches its level);
//   - release: from the gate-off to the first cycle at which the counter is 0, at most kReleaseCapCycles.
// Each segment's end is found exactly from the chip at the segment's start: a jump to an estimate safely below it (the
// rate periods the segment takes, less a margin), then a doubling search with bisection on copies of the chip (Chip is
// trivially copyable). Then a copy of the chip at the segment's start reads the counter 257 times, at i / 256 of the
// segment (i = 0 ... 256, rounded down to whole cycles), and ends where the search ended: one run, the EnvelopeShape
// that EnvelopeView draws (level = counter / 255).
//
// Only the envelope bytes and the gate matter (the envelope generators read nothing of the oscillators, Chip.h), so:
//   - an oscillator whose wave is Off is run as Triangle (the engine then writes its envelope bytes and its gate): the
//     picture shows what its four settings do; the page dims it as the contract's inactive rule says;
//   - after the note-on the three frequency registers are written 0, so the fast path need not follow the oscillators'
//     accumulators and noise over up to 56 s of chip time (the test against the processor's voice, whose oscillators
//     run, proves the envelope unchanged).
// The clock is not an input (it scales time only; the view's x axis is the sliders' scale): the chip runs at its
// default clock (chip::Config {}.clockHz, the 50 Hz system's).

#include "bside/chip/Chip.h"
#include "bside/engine/ChipProgramSink.h"
#include "bside/engine/ProgramEngine.h"
#include "bside/params/PartParamList.h"
#include "common/ui/models/EnvelopeModel.h"

#include <cstdint>

namespace bs::ui::model
{
class ChipEnvelopeModel
{
public:
    static constexpr int kPointsPerSegment = vs::ui::model::EnvelopeShape::kSteps;
    /** Chip time from power-on before the note-on (the power-on release reaches 0 in about 6 000 cycles). */
    static constexpr std::uint64_t kPreRollCycles = 65536;
    /** The gate is cleared at the latest this long after the end of the attack, and the release is followed at most this long. */
    static constexpr double kGateCapSeconds = 24.0, kReleaseCapSeconds = 36.0;

    /** Where the segments end, in chip cycles after the note-on. */
    struct Segments
    {
        std::uint64_t attackEnd = 0, decayEnd = 0, gateOff = 0, releaseEnd = 0;
        bool decayReached = false, releaseReached = false;
    };

    ChipEnvelopeModel() noexcept;
    ChipEnvelopeModel (const ChipEnvelopeModel&) = delete;
    ChipEnvelopeModel& operator= (const ChipEnvelopeModel&) = delete;

    /** Recomputes the curve of oscillator `osc` (0 ... 2) for these parameters (its attack, decay, sustain and
        release settings are the ones drawn). Message thread only. */
    void update (const PartParams& params, int osc);

    const vs::ui::model::EnvelopeShape& shape() const noexcept { return curve; }
    const Segments& segments() const noexcept { return seg; }
    /** The chip clock the run uses (cycles per second). */
    std::uint32_t clockHz() const noexcept { return clock; }
    /** The envelope counter right before the note-on (0 once the pre-roll has done its job). */
    std::uint8_t counterBeforeNoteOn() const noexcept { return startCounter; }
    /** How many times update ran. */
    int computations() const noexcept { return count; }

private:
    /** Power-on, pre-roll, the engine's note-on, the frequencies cleared. */
    void start (const PartParams& params, int osc);
    template <class Done>
    std::uint64_t advanceUntil (Done done, std::uint64_t maxCycles, std::uint64_t firstStep, std::uint64_t jump);

    vs::bside::chip::Chip chip;
    vs::bside::engine::ChipProgramSink sink;
    vs::bside::engine::ProgramEngine engine;
    std::uint32_t clock = vs::bside::chip::Config {}.clockHz;
    vs::ui::model::EnvelopeShape curve;
    Segments seg;
    std::uint8_t startCounter = 0;
    int count = 0;
};
} // namespace bs::ui::model
