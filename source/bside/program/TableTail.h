#pragma once

// What a compiled table contributes to the reported tail (docs/architecture.md 8.23, "Per table, computed once" and "After
// the independent review"): per wave lane, whether it has rows (the engine then counts its oscillator as active whatever the
// parameter says), the largest release an `adsr` row writes, how many changes of rate `adsr` writes can make after the
// note-off, whether a loop after the note-off writes two different rates, and whether the lane writes a waveform. Worked out
// where a table is prepared (off the audio thread) and published with the table as one 64-bit word per part; the reported
// tail reads that word, never the table. JUCE-free, allocation-free, bounded work (each run of a lane is tick by tick with
// cycle detection, at most kMaxTicks ticks; see tableTail).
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
    std::uint8_t adsrAfterNoteOff = 0;  // changes of rate adsr writes can make after the note-off (capped at kMaxAdsrCount)
    bool ratesRecur = false;            // a loop that runs after the note-off writes two different releases (or the analysis
                                        // did not resolve within its bounds): the envelope can stall until the 30 s rule
    bool writesWave = false;            // the lane writes a waveform
    bool hasRows = false;               // the lane has rows: its oscillator is active even with the parameter at Off
};

struct TableTail
{
    LaneTail wave[3];
};

/** Ticks one run of a lane takes at most; a run that has neither ended nor repeated a state by then counts as ratesRecur. */
constexpr std::uint32_t kMaxTicks = 1u << 16;
/** A lane with a release label keeps its repeat counters at the note-off: the distinct counter states (of the repeat rows
    reachable from the label) it can carry are collected from its held run, at most this many, and the release section is
    run from each, all runs together at most kReleaseRunBudget ticks. Beyond either bound: ratesRecur. */
constexpr std::uint32_t kMaxCarriedStates = 64;
constexpr std::uint32_t kReleaseRunBudget = 2 * kMaxTicks;
constexpr std::uint8_t kMaxAdsrCount = 255;

/** The tail quantities of a program that validate() accepts (any other program gives a result too, never a fault). Worst
    case per lane: one held run (kMaxTicks) and release runs of kReleaseRunBudget ticks. */
TableTail tableTail (const Program& p) noexcept;

/** One word per table: 16 bits per wave lane (bits 0..3 release, 4 has-adsr, 5 recur, 6 waveform, 7 has rows, 8..15 count). */
std::uint64_t packTableTail (const TableTail& t) noexcept;
TableTail unpackTableTail (std::uint64_t word) noexcept;
} // namespace vs::bside::program
