#pragma once

// Oscillator scope model (docs/architecture.md 9.9.4.1). JUCE-free; message thread only, never on the audio thread.
//
// Two cycles of oscillator N's 12-bit digital output, 512 points, through the engine's own path: a chip::Chip prepared
// with the part's model, the chip clock and the resolution (again only when one of these changes: the first prepare
// in a process builds the shape tables), a ChipProgramSink on it and a ProgramEngine set from hostInputsAtRest
// (params, 60, 1.0), note-on with the empty program under Clean. The registers are then the engine's own (frequency
// with its rounding and limits, pulse width with the PW offset, control, envelope).
//
// Then the chip runs for a settling time of 4 periods of the slowest oscillator that has a frequency (rounded up to a
// whole cycle), and is read 512 times: read k is Chip::output (N - 1) after t_k = floor (k x 2 x period / 512)
// = floor (k x 2^48 / increment) cycles from the end of the settling time (period = 2^24 / increment, the increment
// in the chip's 32.32 fixed point), with advanceCycles in between. No rotation; nothing is read from 0x1B. Noise comes
// out the same every time: the chip is reset (power-on) before every computation. An oscillator without a frequency
// (Off and nobody's sync or ring source) is read 512 times at the same cycle.
//
// The engine's later ticks are not run: at rest, with the empty program, a tick writes nothing (every register already
// holds the host value), so the chip's state is the same with or without them.
//
// Cost: the settling time is at most 4 periods of a note 60 - 24 semitones - 1 (fine) at the slower clock, about
// 70 000 cycles, plus two periods of oscillator N; the fast path (Chip::advanceCycles) covers that in well under a
// millisecond (measured by the hidden "[.uibench]" case of tests/bside/ui/OscillatorsTests.cpp).

#include "bside/chip/Chip.h"
#include "bside/engine/ChipProgramSink.h"
#include "bside/engine/ProgramEngine.h"
#include "bside/params/PartParamList.h"

#include <array>
#include <cstdint>

namespace bs::ui::model
{
class ChipScopeModel
{
public:
    static constexpr int kPoints = 512;

    ChipScopeModel() noexcept;
    ChipScopeModel (const ChipScopeModel&) = delete;
    ChipScopeModel& operator= (const ChipScopeModel&) = delete;

    /** Recomputes the picture of oscillator `osc` (0 ... 2) for these parameters at the chip clock `clockHz`
        (Part::kClockHz [chip.clock]). Message thread only. */
    void update (const PartParams& params, std::uint32_t clockHz, int osc);

    /** The picture: the 12-bit output mapped to -1 ... +1 ((out - 2048) / 2048). */
    const std::array<float, kPoints>& samples() const noexcept { return points; }
    /** The 12-bit outputs themselves (Chip::output). */
    const std::array<std::uint16_t, kPoints>& outputs() const noexcept { return raw; }
    /** The pulse width the chip compares with (Chip::pulseWidthSmooth: the engine's value, PW offset included). */
    float pulseWidth() const noexcept { return width; }
    /** How many times update ran. */
    int computations() const noexcept { return count; }

    // ---- test aids (docs/architecture.md 9.9.4.1, tests (a) to (c)) ----
    /** The chip's digital state right after the note-on (the engine's writes). */
    const vs::bside::chip::DigitalState& noteOnState() const noexcept { return atNoteOn; }
    /** The settling time in cycles (after the note-on) and the cycle offset t_k of read k after it. */
    std::uint64_t settleCycles() const noexcept { return settle; }
    std::uint64_t readOffset (int k) const noexcept { return offsets[static_cast<std::size_t> (k)]; }
    /** Oscillator N's accumulator at read k, and one cycle before it (what the pulse comparison of that read used). */
    std::uint32_t accumulatorAt (int k) const noexcept { return acc[static_cast<std::size_t> (k)]; }
    std::uint32_t accumulatorBefore (int k) const noexcept { return accPrev[static_cast<std::size_t> (k)]; }
    /** Oscillator N's increment (32.32) during the reads. */
    std::uint64_t increment() const noexcept { return inc; }

private:
    vs::bside::chip::Chip chip;
    vs::bside::engine::ChipProgramSink sink;
    vs::bside::engine::ProgramEngine engine;
    bool prepared = false;
    vs::bside::chip::Config config;

    std::array<float, kPoints> points {};
    std::array<std::uint16_t, kPoints> raw {};
    std::array<std::uint64_t, kPoints> offsets {};
    std::array<std::uint32_t, kPoints> acc {}, accPrev {};
    vs::bside::chip::DigitalState atNoteOn {};
    std::uint64_t settle = 0, inc = 0;
    float width = 0.0f;
    int count = 0;
};
} // namespace bs::ui::model
