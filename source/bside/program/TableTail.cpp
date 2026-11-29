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

struct RunResult
{
    std::uint32_t changes = 0; // changes of rate counted (from tick `countFrom` of the run on)
    std::uint32_t ticks = 0;   // ticks the run took (the work)
    bool recur = false;        // the run loops, and its loop writes two different releases
    bool unresolved = false;   // neither ended nor repeated a state within `maxTicks`
};

/** Runs one lane tick by tick from `start` (tick 0 of the run is the first stepTick), counting the changes of rate from tick
    `countFrom` on. The run is a sequence of states; Brent's method finds whether it loops: when the tortoise meets the hare,
    the hare has passed the whole lead-in and at least one whole loop, so (a) `visit` has seen every state the endless run is
    ever in (it is called with `start` and with the state after every tick) and (b) the changes of rate counted along the
    hare's path cover every change the endless run can make, unless the loop itself writes two different releases (recur),
    which it then repeats for ever. */
template <typename Visit>
RunResult runLane (const Program& p, int lane, const LaneState& start, std::uint32_t countFrom, std::uint32_t maxTicks, Visit&& visit) noexcept
{
    RunResult res;
    LaneState hare = start;
    visit (hare);
    TickWrites w;
    int last = -1;
    std::uint32_t tick = 0;
    auto advance = [&] (LaneState& s) noexcept {
        stepTick (p, lane, s, w);
        if (tick >= countFrom)
            countChanges (w, last, res.changes);
        ++tick;
        visit (s);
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
        if (tick >= maxTicks)
        {
            res.unresolved = true;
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
        tick += length;
        int distinct = 0;
        for (int r = 0; r < 16; ++r)
            distinct += (mask >> r) & 1;
        res.recur = distinct > 1;
    }
    res.ticks = tick;
    return res;
}

/** The rows a lane can reach from `from` along any flow (the next row, a jump target, both ways of a repeat), whatever the
    repeat counters: bit r for row r. Bounded by the lane's rows (at most 64), no recursion. */
std::uint64_t reachableRows (const Program& p, int lane, int from) noexcept
{
    const LaneInfo& li = p.lanes[lane];
    const int rows = std::min<int> (li.numRows, kMaxRowsPerLane);
    std::uint64_t seen = 0, todo = 0;
    if (from >= 0 && from < rows)
        todo = std::uint64_t { 1 } << from;
    while (todo != 0)
    {
        int r = 0;
        while (((todo >> r) & 1u) == 0)
            ++r;
        todo &= ~(std::uint64_t { 1 } << r);
        seen |= std::uint64_t { 1 } << r;
        if (li.firstRow + r >= kMaxRows)
            continue;
        const Row& row = p.rows[li.firstRow + r];
        bool fallThrough = true;
        auto add = [&] (int t) noexcept {
            if (t >= 0 && t < rows && ((seen >> t) & 1u) == 0)
                todo |= std::uint64_t { 1 } << t;
        };
        for (int c = 0; c < row.numCmds && row.firstCmd + c < kMaxCommands; ++c)
        {
            const Cmd& cmd = p.cmds[row.firstCmd + c];
            switch (static_cast<Op> (cmd.op))
            {
                case Op::jump:
                    add (cmd.a);
                    fallThrough = false;
                    break;
                case Op::repeat: add (cmd.a); break;
                case Op::end: fallThrough = false; break;
                case Op::none:
                case Op::wave:
                case Op::pitch:
                case Op::gateOn:
                case Op::gateOff:
                case Op::adsr:
                case Op::pulseSet:
                case Op::pulseSweep:
                case Op::pulsePingPong:
                case Op::cutoff:
                case Op::cutoffSweep:
                case Op::res:
                case Op::volume:
                case Op::mode:
                case Op::route:
                case Op::count_: break;
            }
        }
        if (fallThrough)
            add (r + 1);
    }
    return seen;
}

/** The distinct repeat-counter states (restricted to the repeat rows reachable from the release label) a lane can carry into
    its release section, at most kMaxCarriedStates of them. */
struct CarriedStates
{
    std::uint8_t keep[kMaxRowsPerLane] = {}; // 0xff for a repeat row reachable from the release label, else 0
    std::uint8_t states[kMaxCarriedStates][kMaxRowsPerLane] = {};
    std::uint32_t count = 0;
    std::uint32_t lastIndex = 0;
    bool overflow = false;

    void add (const std::uint8_t (&repeats)[kMaxRowsPerLane]) noexcept
    {
        std::uint8_t s[kMaxRowsPerLane];
        for (int i = 0; i < kMaxRowsPerLane; ++i)
            s[i] = static_cast<std::uint8_t> (repeats[i] & keep[i]);
        if (count > 0 && std::memcmp (states[lastIndex], s, sizeof s) == 0)
            return; // the common case: the same as the state before
        for (std::uint32_t k = 0; k < count; ++k)
            if (std::memcmp (states[k], s, sizeof s) == 0)
            {
                lastIndex = k;
                return;
            }
        if (count == kMaxCarriedStates)
        {
            overflow = true;
            return;
        }
        std::memcpy (states[count], s, sizeof s);
        lastIndex = count++;
    }
};

LaneTail laneTail (const Program& p, int lane) noexcept
{
    LaneTail lt;
    const LaneInfo& li = p.lanes[lane];
    if (li.numRows == 0)
        return lt;
    lt.hasRows = true; // ProgramEngine::oscActive: a lane with rows makes its oscillator active whatever the parameter says
    std::uint64_t repeatRows = 0;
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
            if (static_cast<Op> (cmd.op) == Op::repeat)
                repeatRows |= std::uint64_t { 1 } << r;
        }
    }

    // After the note-off. Without a release label the lane goes on from wherever it is on its one trajectory from the
    // note-on (repeat counters included: they are part of that trajectory), and the note-off can come after any tick's rows:
    // the writes from tick 1 on count (a note-off right after tick 0 leaves the most to run). With `firstwave` (restart on)
    // each wave lane waits one tick and row 0 runs at tick 1, after the note-off of a note released before tick 1: then the
    // writes from the lane's first burst on count.
    auto ignore = [] (const LaneState&) noexcept {};
    if (li.release == kNoRelease)
    {
        const bool firstwave = p.restart.mode != static_cast<std::uint8_t> (RestartMode::off) && p.restart.hasFirstWave != 0;
        const auto r = runLane (p, lane, LaneState {}, firstwave ? 0u : 1u, kMaxTicks, ignore);
        lt.ratesRecur = r.recur || r.unresolved || r.changes > kMaxAdsrCount; // more than 255 changes: "rates recur"
        lt.adsrAfterNoteOff = static_cast<std::uint8_t> (std::min<std::uint32_t> (r.changes, kMaxAdsrCount));
        return lt;
    }

    // With a release label the lane jumps there at the note-off sample and runs its burst there (tick 0 of the run counts),
    // and it keeps its repeat counters (ProgramEngine::noteOff): the rows it reaches depend on the counters it carries. Only
    // the counters of repeat rows reachable from the label matter. Every state the lane can be in at a note-off is a state of
    // its held trajectory from the note-on (after any tick, or ended), so that trajectory is run once and the distinct
    // carried counter states are collected (all zero included); the release section is then run from each. Exact, and
    // bounded: more than kMaxCarriedStates distinct states, a held trajectory that does not resolve within kMaxTicks, or
    // release runs that together exceed kReleaseRunBudget ticks give the conservative answer (ratesRecur).
    CarriedStates carried;
    const std::uint64_t relevant = reachableRows (p, lane, li.release) & repeatRows;
    for (int i = 0; i < kMaxRowsPerLane; ++i)
        carried.keep[i] = ((relevant >> i) & 1u) != 0 ? std::uint8_t { 0xff } : std::uint8_t { 0 };
    const std::uint8_t zero[kMaxRowsPerLane] = {};
    carried.add (zero);
    if (relevant != 0)
    {
        const auto held = runLane (p, lane, LaneState {}, kMaxTicks, kMaxTicks, [&carried] (const LaneState& s) noexcept { carried.add (s.repeats); });
        if (held.unresolved || carried.overflow)
        {
            lt.ratesRecur = true;
            return lt;
        }
    }
    std::uint32_t budget = kReleaseRunBudget, changes = 0;
    for (std::uint32_t k = 0; k < carried.count; ++k)
    {
        LaneState start;
        start.row = li.release;
        std::memcpy (start.repeats, carried.states[k], sizeof start.repeats);
        const auto r = runLane (p, lane, start, 0u, std::min (kMaxTicks, budget), ignore);
        budget -= std::min (budget, r.ticks);
        changes = std::max (changes, r.changes);
        if (r.recur || r.unresolved)
        {
            lt.ratesRecur = true;
            break;
        }
    }
    if (changes > kMaxAdsrCount)
        lt.ratesRecur = true; // more than 255 changes: "rates recur"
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
        if (l.hasRows)
            v |= 0x80u;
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
        l.hasRows = (v & 0x80u) != 0;
        l.adsrAfterNoteOff = static_cast<std::uint8_t> ((v >> 8) & 0xffu);
    }
    return t;
}
} // namespace vs::bside::program
