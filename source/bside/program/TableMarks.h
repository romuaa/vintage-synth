#pragma once

// What a compiled table writes, per lane (docs/architecture.md 9.9.7): the summary the editor's "Set by table" marks read.
// JUCE-free and allocation-free: one pass over each lane's rows and their commands, the pattern of TableTail, bounded by the
// lane's rows (at most kMaxRowsPerLane rows of at most 255 commands; kMaxCommands in all).
//
// A static scan: every row of a lane counts, whether the lane reaches it or not (a row after an `end`, a row only a release
// section reaches, a row no jump leads to). Whether and when a run reaches it is the timeline's to say (9.9.7: "set later by the
// table"); the summary only says which commands the lane contains. A command of another lane's kind (impossible after
// program::validate) is not counted, as ProgramEngine ignores it. The restart section (`firstwave` included) marks nothing.

#include "bside/program/Program.h"

#include <cstdint>

namespace vs::bside::program
{
/** The command kinds one lane contains. */
struct LaneMarks
{
    bool wave = false;          // a `wave` command (wave lanes)
    bool adsr = false;          // an `adsr` command (wave lanes)
    bool absolutePitch = false; // a `wave` or `pitch` command with an absolute pitch (=note) (wave lanes)
    std::uint8_t waveBits = 0;  // the waveform bits (0x10 tri ... 0x80 noise) of every `wave` command, or-ed (wave lanes)
    bool pulseSet = false, pulseSweep = false, pulsePingPong = false; // `set`, `sweep`, `pingpong` (pulse lanes)
    bool cutoff = false, cutoffSweep = false;                         // `cutoff`, `sweep` (filter lane)
    bool res = false, mode = false, route = false, volume = false;    // filter lane
};

struct TableMarks
{
    LaneMarks lanes[kNumLanes];
    /** Rows the pass looked at (the bounded-work check: at most kMaxRows). */
    int rowsScanned = 0;
};

/** The summary of a compiled table (message thread, editor only). Any program gives a result (never a fault): the indices are
    bounds-checked as ProgramEngine checks them. */
TableMarks tableMarks (const Program& program) noexcept;

/** Whether any pulse lane sweeps or ping-pongs, or the filter lane sweeps: what macro.sweep_depth scales (the Table page dims
    the Sweep depth without one, 9.9.3.3). */
bool hasSweep (const TableMarks& marks) noexcept;
/** Whether the filter lane writes the routing (`route`): the Filter + Chip page's inactive rule (9.9.3.2). */
inline bool hasRoute (const TableMarks& marks) noexcept { return marks.lanes[Filter].route; }

/** The caption kind of a marked control (9.9.7's caption column). */
enum class MarkCaption : std::uint8_t
{
    writtenValue, // the value the table writes (the waveform, sync, ring, pulse width, cutoff, resonance, mode, routing, volume)
    adsr,         // "Table at each note: A ..., D ..., S ..., R ..."
    notePitch,    // the note name of an absolute pitch: "table: C5, fixed pitch"
    noEffect      // "no effect: the table sets the cutoff" (key follow, velocity to cutoff, with a `cutoff` command; F25)
};

/** One control the table owns: the parameter ID without the part prefix ("osc1.wave"), the lane that owns it and the caption. */
struct MarkedControl
{
    const char* suffix = "";
    int lane = 0;
    MarkCaption caption = MarkCaption::writtenValue;
};

/** Every parameter suffix the mapping table can mark: 3 x (wave, sync, ring, attack, decay, sustain, release, coarse, fine,
    pw) + cutoff, key follow, velocity to cutoff, resonance, mode, 3 routings, volume. */
constexpr int kMaxMarkedControls = 3 * 10 + 9;

/** The controls `marks` marks, exactly per 9.9.7's mapping table, in lane order (wave1 ... filter); returns how many were written
    to `out` (at most `capacity`, never more than kMaxMarkedControls). */
int markedControls (const TableMarks& marks, MarkedControl* out, int capacity) noexcept;
} // namespace vs::bside::program
