#pragma once

// What a compiled table contributes to the reported tail (docs/architecture.md 8.23, "Per table, computed once"): per wave
// lane, the largest release an `adsr` row writes, how many `adsr` writes can run after the note-off, whether a loop after the
// note-off writes two different rates, and whether the lane writes a waveform. Worked out where a table is prepared (off the
// audio thread) and published with the table as one 64-bit word per part; the reported tail reads that word, never the
// table. JUCE-free, allocation-free, bounded work (a lane is run tick by tick with cycle detection, at most kMaxTicks ticks).
//
// Why only the envelope registers matter: once a note is off the engine can no longer raise its gate (ProgramEngine's
// control: the gate is "held and ..."), so after the note-off a lane can only change the release rate, and each change of
// rate can cost one turn of the rate counter (the delay quirk).

#include "bside/program/Program.h"

#include <cstdint>

namespace vs::bside::program
{
struct LaneTail
{
    std::int8_t maxRelease = -1;        // the largest release (0..15) of the lane's adsr rows; -1: none
    std::uint8_t adsrAfterNoteOff = 0;  // adsr writes that can run after the note-off (capped at kMaxAdsrCount)
    bool ratesRecur = false;            // a loop that runs after the note-off writes two different releases (or the run
                                        // did not resolve within kMaxTicks)
    bool writesWave = false;            // the lane writes a waveform: its oscillator can sound with the parameter at Off
};

struct TableTail
{
    LaneTail wave[3];
};

/** Ticks one lane is run for at most; a lane that has neither ended nor repeated a state by then counts as ratesRecur. */
constexpr std::uint32_t kMaxTicks = 1u << 16;
constexpr std::uint8_t kMaxAdsrCount = 255;

/** The tail quantities of a program that validate() accepts (any other program gives a result too, never a fault). */
TableTail tableTail (const Program& p) noexcept;

/** One word per table: 16 bits per wave lane (bits 0..3 release, 4 has-adsr, 5 recur, 6 waveform, 8..15 count). */
std::uint64_t packTableTail (const TableTail& t) noexcept;
TableTail unpackTableTail (std::uint64_t word) noexcept;
} // namespace vs::bside::program
