#pragma once

// What a compiled table writes, per lane (docs/architecture.md 9.9.7): the summary the editor's "Set by table" marks read.
// JUCE-free and allocation-free: one pass over each lane's commands, the pattern of TableTail. STUB (E1c): the types
// and the function are declared and the function reports nothing; E5 writes the pass.

#include "bside/program/Program.h"

namespace vs::bside::program
{
/** The command kinds one lane contains. */
struct LaneMarks
{
    bool wave = false;          // a `wave` command
    bool adsr = false;
    bool absolutePitch = false; // a `wave` or `pitch` command with an absolute pitch (=note)
    bool pulseSet = false, pulseSweep = false, pulsePingPong = false;
    bool cutoff = false, cutoffSweep = false;
    bool res = false, mode = false, route = false, volume = false;
};

struct TableMarks
{
    LaneMarks lanes[kNumLanes];
};

/** The summary of a compiled table (message thread, editor only). The stub: nothing is marked. */
TableMarks tableMarks (const Program& program) noexcept;
} // namespace vs::bside::program
