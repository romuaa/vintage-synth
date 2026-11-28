#include "bside/program/TableTail.h"

#include <algorithm>
#include <cstring>

namespace vs::bside::program
{
namespace
{
/** The flow state of one wave lane between ticks, exactly what ProgramEngine keeps for it (row, wait, repeat counters). */
struct LaneState
{
    std::uint16_t row = 0;
    std::uint16_t wait = 0;
    std::uint8_t repeats[kMaxRowsPerLane] = {};
    bool stopped = false;
};

bool sameState (const LaneState& a, const LaneState& b) noexcept
{
    return a.row == b.row && a.wait == b.wait && a.stopped == b.stopped && std::memcmp (a.repeats, b.repeats, sizeof a.repeats) == 0;
}

/** The release nibbles (bit r for release r) the adsr writes of one tick wrote, in order of execution: `seq` holds them. */
struct TickWrites
{
    std::uint8_t seq[2 * kMaxRowsPerLane * 4] = {};
    std::uint32_t count = 0;
};

/** One tick of a wave lane as ProgramEngine::tickLane / execBurst run it (only the flow and the adsr writes matter here; the
    other commands change no flow). The burst cap is the engine's (2 x kMaxRowsPerTick rows). */
void stepTick (const Program& p, int lane, LaneState& s, TickWrites& w) noexcept
{
    w.count = 0;
    if (s.stopped)
        return;
    if (s.wait > 0)
    {
        --s.wait;
        return;
    }
    const LaneInfo& li = p.lanes[lane];
    for (int executed = 0; executed < 2 * kMaxRowsPerTick; ++executed)
    {
        if (s.row >= li.numRows || s.row >= kMaxRowsPerLane || li.firstRow + s.row >= kMaxRows)
        {
            s.stopped = true;
            return;
        }
        const std::uint16_t rowIndex = s.row;
        const Row& row = p.rows[li.firstRow + rowIndex];
        if (row.numCmds == 0 || row.firstCmd + row.numCmds > kMaxCommands)
        {
            s.stopped = true;
            return;
        }
        std::uint16_t next = static_cast<std::uint16_t> (rowIndex + 1);
        bool end = false;
        for (int c = 0; c < row.numCmds; ++c)
        {
            const Cmd& cmd = p.cmds[row.firstCmd + c];
            switch (static_cast<Op> (cmd.op))
            {
                case Op::adsr:
                    if (w.count < sizeof w.seq)
                        w.seq[w.count++] = static_cast<std::uint8_t> (cmd.b & 15);
                    break;
                case Op::jump: next = static_cast<std::uint16_t> (cmd.a); break;
                case Op::repeat:
                    if (s.repeats[rowIndex] < cmd.b)
                    {
                        ++s.repeats[rowIndex];
                        next = static_cast<std::uint16_t> (cmd.a);
                    }
                    else
                        s.repeats[rowIndex] = 0;
                    break;
                case Op::end: end = true; break;
                case Op::none:
                case Op::wave:
                case Op::pitch:
                case Op::gateOn:
                case Op::gateOff:
                case Op::pulseSet:
                case Op::pulseSweep:
                case Op::pulsePingPong:
                case Op::cutoff:
                case Op::cutoffSweep:
                case Op::res:
                case Op::volume:
                case Op::mode:
                case Op::route:
                case Op::count_: break; // no flow; a command of another lane kind is ignored by the engine as well
            }
        }
        if (end)
        {
            s.stopped = true;
            return;
        }
        s.row = next;
        if (row.delay >= 1)
        {
            s.wait = static_cast<std::uint16_t> (row.delay - 1);
            return;
        }
    }
    // the engine's backstop: the lane resumes at this row on the next tick
}

/** Counts the changes of release among the writes (`last` = the release written before, -1 = not known). */
void countChanges (const TickWrites& w, int& last, std::uint32_t& changes) noexcept
{
    for (std::uint32_t i = 0; i < w.count; ++i)
    {
        if (static_cast<int> (w.seq[i]) != last)
            ++changes;
        last = w.seq[i];
    }
}

LaneTail laneTail (const Program& p, int lane) noexcept
{
    LaneTail lt;
    const LaneInfo& li = p.lanes[lane];
    if (li.numRows == 0)
        return lt;
    for (int r = 0; r < li.numRows && r < kMaxRowsPerLane && li.firstRow + r < kMaxRows; ++r)
    {
        const Row& row = p.rows[li.firstRow + r];
        for (int c = 0; c < row.numCmds && row.firstCmd + c < kMaxCommands; ++c)
        {
            const Cmd& cmd = p.cmds[row.firstCmd + c];
            if (static_cast<Op> (cmd.op) == Op::adsr)
                lt.maxRelease = static_cast<std::int8_t> (std::max (static_cast<int> (lt.maxRelease), cmd.b & 15));
            if (static_cast<Op> (cmd.op) == Op::wave && (cmd.u0 & 0xf0) != 0)
                lt.writesWave = true;
        }
    }

    // After the note-off. With a release label the lane jumps there at the note-off sample and runs its burst there (tick 0
    // of this run counts). Without one it goes on from wherever it is on its one trajectory from the note-on, and the note-off
    // can come after any tick's rows: the writes from tick 1 on count (a note-off right after tick 0 leaves the most to run).
    // Repeat counters start at 0 (the most iterations). The run is a sequence of states; Brent's method finds whether it
    // loops: when the tortoise meets the hare, the hare has passed the whole lead-in and at least one whole loop, so the
    // changes of rate counted along the hare's path cover every change the endless run can make, unless the loop itself
    // writes two different releases (ratesRecur), which it then repeats for ever.
    const bool hasRelease = li.release != kNoRelease;
    LaneState hare;
    hare.row = hasRelease ? li.release : 0;
    TickWrites w;
    int last = -1;
    std::uint32_t changes = 0;
    std::uint32_t tick = 0;
    auto advance = [&] (LaneState& s) noexcept {
        stepTick (p, lane, s, w);
        if (hasRelease || tick >= 1)
            countChanges (w, last, changes);
        ++tick;
    };
    LaneState tortoise = hare;
    advance (hare);
    std::uint32_t power = 1, length = 1;
    bool looped = false;
    while (! hare.stopped)
    {
        if (sameState (tortoise, hare))
        {
            looped = true;
            break;
        }
        if (tick >= kMaxTicks)
        {
            lt.ratesRecur = true; // not resolved within the bound: the conservative answer
            break;
        }
        if (power == length)
        {
            tortoise = hare;
            power *= 2;
            length = 0;
        }
        advance (hare);
        ++length;
    }
    if (looped)
    {
        // the releases the loop writes: one more pass of `length` ticks from the hare (which is on the loop)
        std::uint16_t mask = 0;
        LaneState s = hare;
        for (std::uint32_t i = 0; i < length; ++i)
        {
            stepTick (p, lane, s, w);
            for (std::uint32_t k = 0; k < w.count; ++k)
                mask = static_cast<std::uint16_t> (mask | (1u << w.seq[k]));
        }
        int distinct = 0;
        for (int r = 0; r < 16; ++r)
            distinct += (mask >> r) & 1;
        lt.ratesRecur = lt.ratesRecur || distinct > 1;
    }
    lt.adsrAfterNoteOff = static_cast<std::uint8_t> (std::min<std::uint32_t> (changes, kMaxAdsrCount));
    return lt;
}
} // namespace

TableTail tableTail (const Program& p) noexcept
{
    TableTail t;
    for (int n = 0; n < 3; ++n)
        t.wave[n] = laneTail (p, n);
    return t;
}

std::uint64_t packTableTail (const TableTail& t) noexcept
{
    std::uint64_t word = 0;
    for (int n = 0; n < 3; ++n)
    {
        const LaneTail& l = t.wave[n];
        std::uint64_t v = 0;
        if (l.maxRelease >= 0)
            v |= static_cast<std::uint64_t> (l.maxRelease & 15) | 0x10u;
        if (l.ratesRecur)
            v |= 0x20u;
        if (l.writesWave)
            v |= 0x40u;
        v |= static_cast<std::uint64_t> (l.adsrAfterNoteOff) << 8;
        word |= v << (16 * n);
    }
    return word;
}

TableTail unpackTableTail (std::uint64_t word) noexcept
{
    TableTail t;
    for (int n = 0; n < 3; ++n)
    {
        const auto v = static_cast<std::uint32_t> ((word >> (16 * n)) & 0xffffu);
        LaneTail& l = t.wave[n];
        l.maxRelease = (v & 0x10u) != 0 ? static_cast<std::int8_t> (v & 15u) : std::int8_t { -1 };
        l.ratesRecur = (v & 0x20u) != 0;
        l.writesWave = (v & 0x40u) != 0;
        l.adsrAfterNoteOff = static_cast<std::uint8_t> ((v >> 8) & 0xffu);
    }
    return t;
}
} // namespace vs::bside::program
