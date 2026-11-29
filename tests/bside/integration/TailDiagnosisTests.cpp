// Diagnosis of the reported tail (docs/architecture.md 8.23): how long each factory program really sounds after its last
// note-off, which stage still has energy when the reported tail ends, and prototypes of a rule computed from the parameters
// and from quantities of the committed table. Hidden tags only; nothing here gates a build, nothing under source/ changes.
//
//   [.tail-diagnosis]  all 64 programs, one key held 1 s and the category phrase: the reported tail, the prototype
//                      rules R1 and R2, the measured times to -80 and -60 dBFS, and per render the times (after the note-off)
//                      of the last gate, the last envelope counter above 0, the last voice that had not entered idle, the
//                      last voice in the sum. Pins: exactly the fourteen of 8.23 overrun on the held key (and five more on
//                      the phrase); no gate after any note-off; the cause of each overrun; R1 and R2 never shorter than
//                      what sounds; R2 within the upper bound of 8.23 for every program (R1's excesses are printed).
//   [.tail-trace]      one program (TAIL_SLOT = slot index, TAIL_NOTE): voices, gates, envelope counters every 5 ms after the
//                      note-off, and the level and mean of every 10 ms window (prints only)
//   [.tail-cases]      user-built cases outside the bank (the general cases of the diagnosis): each prints its figures and
//                      pins what today's rule misses, or that a suspected case is not one
//   [.tail-moved]      B1, C2, C3, C6, C8 and D7 rendered (phrase, repeats, a replayed chord) into BSIDE_TAIL_DUMP, for a
//                      comparison with the same case built on the engine before 8.23 (at the end of this file)
//
// Findings (2026-11-28, arm64 Release, 48 kHz):
//   1. At the note-off sample every gate goes off and the table can no longer raise it (ProgramEngine::effControl: gate =
//      held && ...): release sections, tick rates, loops and short notes never hold or re-raise a gate.
//   2. The envelope's real release from 255 is 756 rate periods (= the nominal time) plus up to one turn of the rate counter
//      (32 768 cycles, the delay quirk) per change of rate; 3 x nominal covers it from release 1 up, not release 0 (C4).
//   3. A table adsr row with a longer release than the parameter is not counted (C2, D1, D2, D3, D5, H5; C7 in part), nor
//      an oscillator the table alone enables, nor an adsr row that runs after the note-off.
//   4. After its envelopes reach 0, a voice whose wave lanes have ended enters idle; the board high-pass (1.196 Hz,
//      tau 0.133 s) still holds the note's DC, so the voice is not quiet (-120 dB) and leaves by the 500 ms rule with a 3 ms
//      fade: that fade of the remaining DC (about -72 dB) is the last sound (A6, A7, E5 .. F1, C7; on the phrase also C4,
//      D4, D6, E1, H8). A voice whose wave lanes run on (a loop) is never idle before the 30 s rule: nothing cuts its DC,
//      whose slope stays above -80 dB for up to 0.81 s after the envelopes (16 keys, velocity 127, Model A, pulse width 0).
//
// The measurement: a sample counts as sounding when |x - m| > 1e-4 (-80 dBFS) on either channel, m being the mean of the
// 10 ms window (from the note-off on) that holds it. "Measured" is the time of the last such sample after the last note-off.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "BankSound.h"

#include "bside/chip/ChipTypes.h"
#include "bside/program/Program.h"
#include "bside/program/TableReader.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace bsbank;
namespace prog = vs::bside::program;

namespace
{
int slotOf (const char* label) { return (label[0] - 'A') * 8 + (label[1] - '1'); }

// ---- the measurement --------------------------------------------------------------------------------------------------

struct Level
{
    double ac80 = 0.0, ac60 = 0.0;   // last sample above -80 / -60 dBFS, mean of its 10 ms window removed (s after the note-off)
    double abs80 = 0.0, abs60 = 0.0; // the same without removing the mean
};

Level levelAfter (const Stereo& out, int from)
{
    Level r;
    const size_t w = static_cast<size_t> (at (0.01));
    const size_t n = out.l.size();
    for (size_t i0 = static_cast<size_t> (from); i0 < n; i0 += w)
    {
        const size_t i1 = std::min (n, i0 + w);
        double ml = 0.0, mr = 0.0;
        for (size_t i = i0; i < i1; ++i)
        {
            ml += out.l[i];
            mr += out.r[i];
        }
        ml /= static_cast<double> (i1 - i0);
        mr /= static_cast<double> (i1 - i0);
        for (size_t i = i0; i < i1; ++i)
        {
            const double t = static_cast<double> (static_cast<int> (i) - from) / kFs;
            const double ac = std::max (std::abs (out.l[i] - ml), std::abs (out.r[i] - mr));
            const double ab = std::max (std::abs (static_cast<double> (out.l[i])), std::abs (static_cast<double> (out.r[i])));
            if (ac > 1.0e-4) r.ac80 = t;
            if (ac > 1.0e-3) r.ac60 = t;
            if (ab > 1.0e-4) r.abs80 = t;
            if (ab > 1.0e-3) r.abs60 = t;
        }
    }
    return r;
}

/** What the voices of both parts do after the last note-off, read after every 1 ms block (s after the note-off; 0 = never). */
struct States
{
    double lastGate = 0.0;   // a gate bit of a sounding oscillator still set
    double lastEnv = 0.0;    // an envelope counter above 0
    double lastBusy = 0.0;   // an active voice that has not entered idle (envelopes not all 0 in release, or a wave lane runs)
    double lastActive = 0.0; // a voice in the sum (it leaves when quiet, at most 500 ms after idle plus the 3 ms fade)
    int maxReleaseNibble = -1; // the largest release register (low nibble of SR) of an oscillator whose counter fell after the note-off
    int lanesRunningAtEnv0 = 0; // voices whose wave lanes still ran when their envelopes had reached 0
};

void observe (const bs::BSideProcessor& proc, double t, States& s)
{
    if (t <= 0.0)
        return;
    for (int part = 0; part < 2; ++part)
    {
        const auto& p = part == 0 ? proc.getLowerPart() : proc.getUpperPart();
        for (int i = 0; i < bs::Part::kVoices; ++i)
        {
            const auto& v = p.getVoice (i);
            if (! v.active)
                continue;
            s.lastActive = t;
            if (! v.idleSent)
                s.lastBusy = t;
            const auto& c = v.chain.chip();
            bool anyEnv = false;
            for (int n = 0; n < 3; ++n)
            {
                if (c.registerValue (static_cast<std::uint8_t> (n * 7 + 4)) & 1)
                    s.lastGate = t;
                if (c.envelope (n) > 0)
                {
                    anyEnv = true;
                    s.lastEnv = t;
                    s.maxReleaseNibble = std::max (s.maxReleaseNibble, c.registerValue (static_cast<std::uint8_t> (n * 7 + 6)) & 15);
                }
            }
            if (! anyEnv && ! v.idleSent && v.engine.anyWaveLaneRunning())
                ++s.lanesRunningAtEnv0;
        }
    }
}

struct Run
{
    Level level;
    States states;
    double reported = 0.0; // getTailLengthSeconds today
};

Run play (Rig& rig, const Performance& perf, double seconds)
{
    Run r;
    r.reported = rig.proc.getTailLengthSeconds();
    long long pos = rig.now;
    const long long off = rig.now + perf.lastOff;
    const auto out = rig.render (perf.lastOff + at (seconds), perf.midi, 48, {}, [&] (int len) {
        pos += len;
        observe (rig.proc, static_cast<double> (pos - off) / kFs, r.states);
    });
    r.level = levelAfter (out, perf.lastOff);
    return r;
}

// ---- the prototype rule: per committed table, worked out off the audio thread ---------------------------------------------

/** What one wave lane contributes after the note-off. The gate is no question: at the note-off sample every gate goes off and
    the table can no longer raise it (ProgramEngine::effControl: gate = held && ...), whatever the release section, the tick
    rate or the lane's position. What a lane can still do is write the envelope registers: an adsr row that runs after the
    note-off (in the release section, or later on the lane's one trajectory) sets the release rate, and each write of a
    different rate can cost one turn of the rate counter (the delay quirk). */
struct LaneTail
{
    bool used = false;           // the lane has rows
    bool writesWave = false;     // it writes a waveform (so its oscillator can sound with the parameter at Off)
    int maxRelease = -1;         // the largest release nibble of its adsr rows (-1: none)
    int adsrAfterNoteOff = 0;    // adsr writes that can run after the note-off (bounded case)
    bool adsrRecurs = false;     // an adsr row lies on a loop that runs after the note-off: rate writes without end
    int endTicks = 0;            // ticks after the note-off until the lane has ended at the latest (kForever: it loops)
};
constexpr int kForever = 1 << 30;

/** The adsr writes of one wave lane run from `startRow` (repeat counters 0: the most iterations), per tick, until it stops,
    repeats a state, or `maxTicks`. */
struct AdsrRun
{
    std::vector<std::pair<int, int>> writes; // (tick, release nibble)
    bool cycled = false;                     // a state repeated: the lane loops for ever from `cycleStart`
    int cycleStart = 0;
    int length = 0;                          // ticks until it ended (when not cycled); 0: in its first burst
};

AdsrRun runWaveLane (const prog::Program& p, int lane, int startRow, int maxTicks = 1 << 16)
{
    AdsrRun g;
    const auto& li = p.lanes[lane];
    int row = startRow, wait = 0;
    std::vector<int> repeats (prog::kMaxRowsPerLane, 0);
    std::map<std::vector<int>, int> seen;
    for (int t = 0; t < maxTicks; ++t)
    {
        std::vector<int> key { row, wait };
        key.insert (key.end(), repeats.begin(), repeats.end());
        if (auto it = seen.find (key); it != seen.end())
        {
            g.cycled = true;
            g.cycleStart = it->second;
            return g;
        }
        seen.emplace (std::move (key), t);
        if (wait > 0)
        {
            --wait;
            continue;
        }
        bool stopped = false;
        for (int burst = 0; burst < 2 * prog::kMaxRowsPerLane; ++burst)
        {
            if (row >= li.numRows)
            {
                stopped = true;
                break;
            }
            const auto& r = p.rows[li.firstRow + row];
            int next = row + 1;
            for (int c = 0; c < r.numCmds; ++c)
            {
                const auto& cmd = p.cmds[r.firstCmd + c];
                const auto op = static_cast<prog::Op> (cmd.op);
                if (op == prog::Op::adsr)
                    g.writes.emplace_back (t, cmd.b & 15);
                else if (op == prog::Op::jump)
                    next = cmd.a;
                else if (op == prog::Op::repeat)
                {
                    if (repeats[static_cast<size_t> (row)] < cmd.b)
                    {
                        ++repeats[static_cast<size_t> (row)];
                        next = cmd.a;
                    }
                    else
                        repeats[static_cast<size_t> (row)] = 0;
                }
                else if (op == prog::Op::end)
                    stopped = true;
            }
            if (stopped)
                break;
            row = next;
            if (r.delay >= 1)
            {
                wait = r.delay - 1;
                break;
            }
        }
        if (stopped)
        {
            g.length = t;
            return g;
        }
    }
    g.cycled = true; // not resolved within the bound: counted as recurring
    g.cycleStart = 0;
    return g;
}

LaneTail laneTail (const prog::Program& p, int lane)
{
    LaneTail lt;
    const auto& li = p.lanes[lane];
    lt.used = li.numRows > 0;
    if (! lt.used)
        return lt;
    for (int r = 0; r < li.numRows; ++r)
    {
        const auto& row = p.rows[li.firstRow + r];
        for (int c = 0; c < row.numCmds; ++c)
        {
            const auto& cmd = p.cmds[row.firstCmd + c];
            if (static_cast<prog::Op> (cmd.op) == prog::Op::adsr)
                lt.maxRelease = std::max (lt.maxRelease, cmd.b & 15);
            if (static_cast<prog::Op> (cmd.op) == prog::Op::wave && (cmd.u0 & 0xf0) != 0)
                lt.writesWave = true;
        }
    }
    // with a release label the lane jumps there at the note-off sample (its tick 0 here); without one it goes on from wherever
    // it is on its one trajectory from the note-on, and a note-off can come after any tick's rows (tick 0's included)
    const bool rel = li.release != prog::kNoRelease;
    const auto g = runWaveLane (p, lane, rel ? li.release : 0);
    std::set<int> inCycle;
    for (const auto& [t, r] : g.writes)
    {
        if (rel || t >= 1)
            ++lt.adsrAfterNoteOff;
        if (g.cycled && t >= g.cycleStart)
            inCycle.insert (r);
    }
    // a loop that writes one and the same rate again changes nothing after its first pass; two different rates on a loop
    // can turn the rate counter at every write
    lt.adsrRecurs = inCycle.size() > 1;
    lt.endTicks = g.cycled ? kForever : g.length; // without a release label: a note-off at tick 0, the most ticks left
    if (g.cycled && inCycle.size() == 1)
        lt.adsrAfterNoteOff = std::min (lt.adsrAfterNoteOff, 1 + static_cast<int> (g.writes.size()));
    return lt;
}

/** The chip's real release time from counter 255 to 0 at release setting r: 756 rate periods of the piecewise-exponential
    counter (162 x 1 + 39 x 2 + 28 x 4 + 12 x 8 + 8 x 16 + 6 x 30, 8.15.4), plus one full turn of the 15-bit rate counter for
    each change of rate that can happen after the note-off (the delay quirk: a rate written below the counter's position waits
    for the wrap; the note-off's own decay-to-release change is the first). Rate writes without end (adsrRecurs): every step
    can wait for a turn. */
double releaseSeconds (int r, int rateChanges, bool recurs, double clockHz)
{
    const double period = static_cast<double> (vs::bside::chip::kRatePeriods[static_cast<size_t> (std::clamp (r, 0, 15))]) + 1.0;
    if (recurs)
        return 756.0 * (period + 32768.0) / clockHz;
    return (756.0 * period + 32768.0 * static_cast<double> (rateChanges)) / clockHz;
}

/** After the last envelope reaches 0 (8.21.1 "Idle"; Part.h, OutputStage.h):
    - a voice whose wave lanes have all ended enters idle and renders on until quiet (-120 dB) or for at most 500 ms
      (Part::kLeaveSeconds), then fades in 3 ms. The board high-pass (1.196 Hz, tau = 0.1331 s) still holds the DC the note
      put into it, so the voice is rarely quiet: the 3 ms fade of what is left of that DC is the last sound. kLeaveTail adds
      one control interval (1 ms) to notice, the part's latency (a few samples) and the measurement's 10 ms window.
    - a voice whose wave lanes run on is not idle (until the 30 s rule) and does not leave: its output is that DC decaying.
      In 10 ms windows with their mean removed, an exponential D e^(-t/tau) shows about D x 0.005 / tau, so it falls below
      -80 dBFS at tau ln (D x 0.0376 / 1e-4) (kSlope), and a fade of it would be heard until tau ln (D / 1e-4) (kFadeAudible).
      kDcSum: twice the worst DC sum measured ([.tail-cases]: 16 keys at velocity 127, Model A, pulse width 0, release 0;
      1.2 at master -6 dB, so 2.4 at 0 dB), times the part's level and the master volume (parameters). */
constexpr double kTau = 0.1331;
constexpr double kLeaveTail = bs::Part::kLeaveSeconds + bs::Part::kFadeSeconds + 0.001 + 0.002 + 0.010;
double dcSum (Rig& rig, const juce::String& pre)
{
    return 2.0 * 2.4 * std::pow (10.0, (rig.get (pre + "mix.level") + rig.get ("master.volume")) / 20.0);
}
double slopeSeconds (double d) { return kTau * std::log (std::max (1.0, d * (0.005 / kTau) / 1.0e-4)); }
double fadeAudibleSeconds (double d) { return kTau * std::log (std::max (1.0, d / 1.0e-4)); }

struct RuleResult
{
    double seconds = 0.0;       // rule R1: no audio-thread change
    double withIdleFix = 0.0;   // rule R2: if the idle rule stopped waiting for the wave lanes after the note-off
    bool recurs = false;
    std::string why;            // the term that decides R1
};

RuleResult prototypeRule (Rig& rig)
{
    // the table a block has committed (ProgramHandover: a publish becomes inUse at the next block); the real rule takes the
    // per-table quantities when the table is published, inside the hold (BSideTables::publishTable)
    rig.render (kBlock, {});
    RuleResult res;
    const bool whole = rig.get ("key.mode") < 0.5f;
    const double clock = rig.get ("chip.clock") < 0.5f ? 985248.0 : 1022727.0;
    for (int part = 0; part < (whole ? 1 : 2); ++part)
    {
        const juce::String pre = part == 0 ? "lower." : "upper.";
        const auto& table = rig.proc.tableHandover (part).inUse();
        // E: the longest real release of the oscillators that can sound
        double env = 0.0;
        std::string why;
        int endTicks = 0;
        for (int n = 0; n < 3; ++n)
        {
            const juce::String o = pre + "osc" + juce::String (n + 1) + ".";
            const auto lt = laneTail (table, n);
            endTicks = std::max (endTicks, lt.endTicks); // every wave lane counts for idle, sounding or not
            const bool sounds = rig.get (o + "wave") > 0.5f || lt.writesWave;
            if (! sounds)
                continue;
            const int rPar = static_cast<int> (rig.get (o + "release"));
            const int r = std::max (rPar, lt.maxRelease);
            const double t = releaseSeconds (r, 1 + lt.adsrAfterNoteOff, lt.adsrRecurs, clock);
            res.recurs = res.recurs || lt.adsrRecurs;
            if (t > env)
            {
                env = t;
                char b[160];
                std::snprintf (b, sizeof b, "%s osc%d R%d%s, %d rate change(s)%s", part == 0 ? "L" : "U", n + 1, r, lt.maxRelease > rPar ? " (table)" : "",
                               1 + lt.adsrAfterNoteOff, lt.adsrRecurs ? ", recurring" : "");
                why = b;
            }
        }
        // L: when the wave lanes have ended after the note-off (tick period from the parameters; Tempo: unknown, the host's
        // tempo is not an atomic the rule may read)
        const int rate = static_cast<int> (rig.get (pre + "tick.rate"));
        const double mult = rig.get (pre + "tick.mult");
        const double tick = rate == 0 ? (clock < 1.0e6 ? 19656.0 : 17095.0) / clock / mult : rate == 1 ? 1.0 / (rig.get (pre + "tick.free_hz") * mult) : -1.0;
        const double lanesEnd = endTicks == 0 ? 0.0 : (endTicks >= kForever || tick < 0.0) ? 1.0e9 : endTicks * tick;
        const double d = dcSum (rig, pre);
        const double slope = slopeSeconds (d), fade = fadeAudibleSeconds (d);
        double t = 0.0;
        if (lanesEnd <= env)
            t = env + kLeaveTail; // idle at envelope 0, gone 500 ms later at the latest
        else if (lanesEnd >= 1.0e9 && endTicks < kForever)
            t = env + std::max (slope, fade + kLeaveTail - bs::Part::kLeaveSeconds); // unknown end (Tempo): the worst of both
        else if (lanesEnd >= env + fade - bs::Part::kLeaveSeconds)
            t = env + slope; // the lanes end so late that the leave fade comes after the DC has gone
        else
            t = std::max (env + slope, lanesEnd + kLeaveTail);
        if (t > res.seconds)
        {
            res.seconds = t;
            res.why = why + (lanesEnd <= env ? ", lanes end" : endTicks >= kForever ? ", lanes run on" : ", lanes end late");
        }
        res.withIdleFix = std::max (res.withIdleFix, std::max (env, bs::Part::kLaneWaitSeconds) + kLeaveTail); // as amended (0.3 s)
    }
    return res;
}

/** The keys a program is probed with (the hidden [.bank64-tail] case's keys): each distinct note once. */
std::vector<int> probeNotes (int slot, const juce::String& cat)
{
    if (slot == kH7 || slot == slotOf ("H8"))
        return { 36, 60 };
    if (cat == "Bass")
        return { 36 };
    if (cat == "Percussion")
        return { 48 };
    return { 60 };
}

// Pinned at commit c7c369f (before 8.23's fix): the fourteen of 8.23 overran on the held key (A6, A7, E5, E6, E7, E8, F1,
// C7, D2, C2, D1, D3, D5, H5) and C4, D4, D6, E1, H8 as well on the phrase. Cause 1, the leave fade of the board high-pass's
// DC 500 ms after an idle voice's envelopes: A6, A7, E5 .. F1, C7 (and the five on the phrase). Cause 2, a table adsr release
// longer than the parameter: C2, D1, D2, D3, D5, H5 (C7 in part).
} // namespace

TEST_CASE ("Tail diagnosis: the 64 programs, measured against today's tail and the prototype rule", "[.tail-diagnosis]")
{
    const auto& bank = factoryBank();
    {
        Rig rig (0, false);
        std::printf ("part latency at 48 kHz: %d samples\n", rig.proc.getLatencySamples());
    }
    std::printf ("slot name                   | today  R1     R2    | key: ac80  ac60  abs80 | gate   env0   busy   left  Rpar Reff | phrase: ac80  ac60 | rule term\n");
    for (int slot = 0; slot < kBankSize; ++slot)
    {
        const auto& p = bank.programs[static_cast<size_t> (slot)];
        Rig info (slot, false);
        const auto label = info.presets().positionName (slot).toStdString();
        const auto rule = prototypeRule (info);
        const double today = info.proc.getTailLengthSeconds();
        const double renderFor = std::max ({ today, rule.seconds, 3.0 }) + 1.0;

        // one key held 1 s (each probe note in its own render; the worst one is kept)
        Run key;
        for (int note : probeNotes (slot, p.meta.category))
        {
            Rig rig (slot, false);
            Performance perf;
            addNote (perf, 0.05, 1.05, note, kVelocity);
            finish (perf);
            const auto r = play (rig, perf, renderFor);
            if (r.level.ac80 >= key.level.ac80)
                key = r;
        }
        // the category phrase (H7: both halves' percussion phrases)
        Run phr;
        for (const auto& perf : levelPhrases (slot, p.meta.category))
        {
            Rig rig (slot, false);
            const auto r = play (rig, perf, renderFor);
            if (r.level.ac80 >= phr.level.ac80)
                phr = r;
        }
        int rPar = 0;
        for (int n = 1; n <= 3; ++n)
            for (const char* pre : { "lower.", "upper." })
                if (info.get (juce::String (pre) + "osc" + juce::String (n) + ".wave") > 0.5f)
                    rPar = std::max (rPar, static_cast<int> (info.get (juce::String (pre) + "osc" + juce::String (n) + ".release")));
        const auto& s = key.states;
        const double measured = std::max (key.level.ac80, phr.level.ac80);
        std::printf ("%-4s %-22s | %5.2f %6.2f%s %5.2f | %9.2f %5.2f %5.2f | %5.2f %6.2f %6.2f %6.2f %4d %4d | %12.2f %5.2f | %s%s%s%s\n", label.c_str(),
                     p.meta.name.toRawUTF8(), today, rule.seconds, rule.recurs ? "!" : " ", rule.withIdleFix, key.level.ac80, key.level.ac60, key.level.abs80, s.lastGate,
                     s.lastEnv, s.lastBusy, s.lastActive, rPar, s.maxReleaseNibble, phr.level.ac80, phr.level.ac60, rule.why.c_str(),
                     key.level.ac80 > today || phr.level.ac80 > today ? "   PAST TODAY'S TAIL" : "", "",
                     s.lanesRunningAtEnv0 > 0 ? "   (lanes run on at envelope 0)" : "");

        // finding 1: no gate after the note-off
        CHECK (s.lastGate < 0.002);
        CHECK (phr.states.lastGate < 0.002);
        // The defect and its causes (the fourteen, the five more on the phrase, the leave fade, the table releases) were pinned
        // on the code before 8.23's fix, at commit c7c369f: the idle rule has changed since, so they are not pinned here. The
        // reported tail is now R2 itself:
        CHECK (today == Catch::Approx (rule.withIdleFix).margin (1.0e-9));
        // the prototype rule: never shorter than the measured time, and within max (1 s, x2) of it (8.23)
        CHECK (rule.seconds >= measured);
        CHECK (rule.withIdleFix >= measured);
        const double bound = std::max (measured + 1.0, 2.0 * measured);
        if (rule.seconds > bound)
            std::printf ("     ^ R1 exceeds the upper bound (%.2f s > %.2f s)\n", rule.seconds, bound);
        CHECK (rule.withIdleFix <= bound);
    }
}

TEST_CASE ("Tail diagnosis: one program traced", "[.tail-trace]")
{
    // the environment through JUCE (MSVC rejects the C library call, C4996: docs/engineering-notes.md)
    const auto slotEnv = juce::SystemStats::getEnvironmentVariable ("TAIL_SLOT", {});
    const auto noteEnv = juce::SystemStats::getEnvironmentVariable ("TAIL_NOTE", {});
    const int slot = slotEnv.isNotEmpty() ? slotEnv.getIntValue() : 6;
    const int note = noteEnv.isNotEmpty() ? noteEnv.getIntValue() : 60;
    Rig rig (slot, false);
    Performance perf;
    addNote (perf, 0.05, 1.05, note, kVelocity);
    finish (perf);
    long long pos = 0;
    const auto out = rig.render (perf.lastOff + at (2.0), perf.midi, 48, {}, [&] (int len) {
        pos += len;
        const double t = static_cast<double> (pos - perf.lastOff) / kFs;
        if (t < -0.02 || static_cast<int> (std::lround (t * 1000)) % 5 != 0)
            return;
        std::string line;
        char b[256];
        for (int part = 0; part < 2; ++part)
        {
            const auto& p = part == 0 ? rig.proc.getLowerPart() : rig.proc.getUpperPart();
            for (int i = 0; i < bs::Part::kVoices; ++i)
            {
                const auto& v = p.getVoice (i);
                if (! v.active)
                    continue;
                const auto& c = v.chain.chip();
                std::snprintf (b, sizeof b, " %c%d[idle%d lanes%d tick%llu e%3d %3d %3d ctl %02x %02x %02x sr %02x %02x %02x]", part == 0 ? 'L' : 'U', i, v.idleSent,
                               v.engine.anyWaveLaneRunning(), static_cast<unsigned long long> (v.engine.tickIndex()), c.envelope (0), c.envelope (1), c.envelope (2),
                               c.registerValue (4), c.registerValue (11), c.registerValue (18), c.registerValue (6), c.registerValue (13), c.registerValue (20));
                line += b;
            }
        }
        std::printf ("t=%+.3f%s\n", t, line.c_str());
    });
    const size_t w = static_cast<size_t> (at (0.01));
    for (size_t i0 = static_cast<size_t> (perf.lastOff); i0 + w <= out.l.size(); i0 += w)
    {
        double m = 0.0, pk = 0.0;
        for (size_t i = i0; i < i0 + w; ++i)
            m += out.l[i];
        m /= static_cast<double> (w);
        for (size_t i = i0; i < i0 + w; ++i)
            pk = std::max (pk, std::abs (static_cast<double> (out.l[i]) - m));
        std::printf ("window %.2f s: peak - mean %.1f dB, mean %.2e\n", static_cast<double> (static_cast<int> (i0) - perf.lastOff) / kFs, dbOf (pk), m);
    }
}

// ---- user-built cases ------------------------------------------------------------------------------------------------------

namespace
{
std::vector<std::string> lines (std::initializer_list<const char*> l) { return { l.begin(), l.end() }; }

std::unique_ptr<Rig> initWith (const std::vector<std::string>& table)
{
    auto rig = std::make_unique<Rig> (0, false); // A1 Init: osc 1 pulse, release 6
    if (! table.empty())
        REQUIRE (rig->presets().setTable (0, table).isEmpty());
    return rig;
}

Run held (Rig& rig, double hold, double seconds, std::initializer_list<int> notes = { 60 })
{
    Performance perf;
    for (int n : notes)
        addNote (perf, 0.05, 0.05 + hold, n, kVelocity);
    finish (perf);
    return play (rig, perf, seconds);
}

void report (const char* what, const Run& r, const RuleResult& rule)
{
    std::printf ("%-58s today %5.2f s, R1 %5.2f s, R2 %5.2f%s%s | measured ac80 %6.2f ac60 %5.2f abs80 %5.2f | gate %5.2f env %5.2f busy %5.2f left %5.2f R %d\n", what,
                 r.reported, rule.seconds, rule.withIdleFix, rule.recurs ? " (recurring rate writes)" : "", "", r.level.ac80, r.level.ac60,
                 r.level.abs80, r.states.lastGate, r.states.lastEnv, r.states.lastBusy, r.states.lastActive, r.states.maxReleaseNibble);
}
} // namespace

TEST_CASE ("Tail diagnosis: user-built cases", "[.tail-cases]")
{
    SECTION ("a long table release under a short release parameter")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    adsr 0 0 f d, wave pulse+gate +0", "    end" }));
        rig->set ("lower.osc1.release", 0.0f);
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 12.0);
        report ("table release d, parameter release 0", r, rule);
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("a release section that writes a longer release after the note-off")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "release:", "    adsr 0 0 f c", "    end" }));
        rig->set ("lower.osc1.release", 0.0f);
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 6.0);
        report ("release: adsr 0 0 f c, parameter release 0", r, rule);
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("a release section that waits 20 ticks under Tempo at 20 bpm, 6 per beat: the gate still ends at the note-off")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "release:", "    pitch +12 ticks 20", "    gate off", "    end" }));
        rig->set ("lower.osc1.release", 0.0f);
        rig->set ("lower.tick.rate", 2.0f);
        rig->set ("lower.tick.sync", 0.0f);
        rig->set ("arp.tempo", 20.0f);
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 12.0);
        report ("release: 20 ticks, Tempo 20 bpm / 6 (0.5 s per tick)", r, rule);
        CHECK (r.states.lastGate < 0.002); // no gate after the note-off: the table cannot hold it
        CHECK (r.states.lastBusy < 0.31);  // idle 0.3 s after the note-off at the latest (8.23's bound; checked at 1 ms control points)
        CHECK (r.level.ac80 < 0.05);
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("a table that sets the gate again inside a loop, no release label: it cannot after the note-off")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "loop:", "    wave pulse+gate +0 ticks 4", "    wave pulse +0 ticks 4", "    jump loop" }));
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 3.0);
        report ("loop that sets the gate, no release label", r, rule);
        CHECK (r.states.lastGate < 0.002);
        CHECK (r.states.lastBusy < 0.3); // idle when its envelope is at 0 (8.23), the lane still running
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("short notes on tables that set the gate after tick 0 (A4 at tick 10, D3 at tick 1): no hang")
    {
        for (const auto& [label, hold] : { std::pair { "A4", 0.1 }, std::pair { "D3", 0.005 }, std::pair { "C1", 0.005 } })
        {
            Rig rig (slotOf (label), false);
            const auto rule = prototypeRule (rig);
            const auto r = held (rig, hold, 3.0);
            report ((std::string (label) + " released after " + std::to_string (hold) + " s").c_str(), r, rule);
            CHECK (r.states.lastGate < 0.002);
            CHECK (rule.seconds >= r.level.ac80);
        }
    }
    SECTION ("a looping table without a release label: the lane never ends, the voice is never idle (30 s rule)")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "vib:", "    pitch +0.2", "    pitch -0.2", "    jump vib" }));
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 3.0);
        report ("vibrato loop, no release label", r, rule);
        CHECK (r.states.lastBusy < 0.3); // before 8.23: not idle until the 30 s rule
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("the board high-pass's DC after the envelopes, lanes running on (no leave): worst sums")
    {
        // 16 keys at velocity 127, release 0, a loop that never ends (the voices never go idle, so nothing cuts the DC), each
        // model, pulse width 0 % (the most DC a waveform holds), 5 %, and a sawtooth, filter routing off and on
        for (const float model : { 0.0f, 1.0f })
            for (const char* wave : { "pulse+gate", "saw+gate" })
                for (const char* pw : { "0", "5%" })
                    for (const float filt : { 0.0f, 1.0f })
                    {
                        if (std::string (wave) == "saw+gate" && std::string (pw) == "5%")
                            continue;
                        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", (std::string ("    wave ") + wave + " +0").c_str(), "vib:", "    pitch +0.2",
                                                      "    pitch -0.2", "    jump vib", "[pulse1]", (std::string ("    set ") + pw).c_str() }));
                        rig->set ("lower.chip.model", model);
                        rig->set ("lower.osc1.release", 0.0f);
                        rig->set ("lower.osc1.filter", filt);
                        rig->set ("lower.vel.volume", 0.0f);
                        const auto rule = prototypeRule (*rig);
                        Performance perf;
                        for (int k = 0; k < 16; ++k)
                            addNote (perf, 0.05, 1.05, 36 + 3 * k, 127);
                        finish (perf);
                        const auto r = play (*rig, perf, 3.0);
                        char what[128];
                        std::snprintf (what, sizeof what, "Model %s, 16 keys, %s pw %s, filter %s", model < 0.5f ? "A" : "B", wave, pw, filt > 0.5f ? "on" : "off");
                        report (what, r, rule);
                        CHECK (rule.seconds >= r.level.ac80);
                    }
    }
    SECTION ("rate writes on a loop after the note-off (two release rates alternating every tick)")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "release:", "r:", "    adsr 0 0 f 9", "    adsr 0 0 f 0",
                                      "    jump r" }));
        rig->set ("lower.osc1.release", 0.0f);
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 30.0);
        report ("release: loop of adsr ... 9 / adsr ... 0", r, rule);
        CHECK (rule.recurs);
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("an oscillator enabled only by the table, its parameter Off")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave2]", "    wave saw+gate +0", "    end" }));
        rig->set ("lower.osc1.release", 0.0f);
        rig->set ("lower.osc2.release", 11.0f);
        REQUIRE (rig->get ("lower.osc2.wave") < 0.5f);
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 6.0);
        report ("osc 2 by the table only (parameter Off), its release 11", r, rule);
        CHECK (rule.seconds >= r.level.ac80);
    }
    SECTION ("a long table release on the Upper part in Split")
    {
        auto rig = std::make_unique<Rig> (slotOf ("H8"), false);
        REQUIRE (rig->presets().setTable (1, lines ({ "bside-table 1", "[wave1]", "    adsr 0 0 f c, wave pulse+gate +0", "    end" })).isEmpty());
        for (int n = 1; n <= 3; ++n)
            rig->set ("upper.osc" + juce::String (n) + ".release", 0.0f);
        const auto rule = prototypeRule (*rig);
        const auto r = held (*rig, 1.0, 6.0, { 72 });
        report ("H8 Split, Upper table release c", r, rule);
        CHECK (rule.seconds >= r.level.ac80);
    }
}

// ---- how long the wave lanes run after a note-off (the 0.3 s of 8.23's idle rule) ----------------------------------------

TEST_CASE ("Tail diagnosis: how long each factory table's wave lanes run after a note-off", "[.tail-lanes]")
{
    // per program: the longest of its wave lanes' run after the note-off, for a note-off right after tick 0 (the worst) and for
    // one held 1 s; "loops" = the lane never ends. Tick period from the parameters (Tempo at arp.tempo, the transport stopped).
    const auto& bank = factoryBank();
    for (int slot = 0; slot < kBankSize; ++slot)
    {
        Rig rig (slot, false);
        rig.render (kBlock, {});
        const auto label = rig.presets().positionName (slot).toStdString();
        std::string row;
        for (int part = 0; part < 2; ++part)
        {
            const juce::String pre = part == 0 ? "lower." : "upper.";
            const auto& table = rig.proc.tableHandover (part).inUse();
            const int rate = static_cast<int> (rig.get (pre + "tick.rate"));
            const double mult = rig.get (pre + "tick.mult");
            const double syncs[] { 6, 12, 24, 48 };
            const double tick = rate == 0 ? 19656.0 / 985248.0 / mult
                                : rate == 1 ? 1.0 / (rig.get (pre + "tick.free_hz") * mult)
                                            : 60.0 / (rig.get ("arp.tempo") * syncs[static_cast<int> (rig.get (pre + "tick.sync"))] * mult);
            double worst = 0.0, held = 0.0;
            bool loops = false;
            for (int n = 0; n < 3; ++n)
            {
                const auto& li = table.lanes[n];
                if (li.numRows == 0)
                    continue;
                const bool rel = li.release != prog::kNoRelease;
                const auto lt = laneTail (table, n);
                if (lt.endTicks >= kForever)
                {
                    loops = true;
                    continue;
                }
                const double all = lt.endTicks * tick;
                worst = std::max (worst, all);
                held = std::max (held, rel ? all : std::max (0.0, all - 1.0));
            }
            if (worst > 0.0 || loops)
            {
                char b[160];
                std::snprintf (b, sizeof b, "  %s: %s, worst %.3f s, after 1 s held %.3f s (tick %.1f ms)", part == 0 ? "lower" : "upper", loops ? "a lane LOOPS" : "lanes end",
                               worst, held, tick * 1000.0);
                row += b;
            }
        }
        if (! row.empty())
            std::printf ("%-4s %-22s%s\n", label.c_str(), bank.programs[static_cast<size_t> (slot)].meta.name.toRawUTF8(), row.c_str());
    }
}

// ---- the cut of the 0.3 s bound on the programs whose lanes run longer (8.23: B1, G8, H4) -------------------------------

TEST_CASE ("Tail diagnosis: B1 at long hit spacings; G8 and H4 with a 30 ms note twice", "[.tail-spacing]")
{
    // B1 Short Kick: eight hits of C3, each held 0.2 s (the percussion phrase's hold), at each spacing: onset spread, peak
    // spread, mean onset (hitTimings: first sample at -30 dB of the hit's peak) and the voice each hit starts on
    for (const double spacing : { 0.5, 0.75, 1.0, 1.5, 2.0, 3.0 })
    {
        Rig rig (slotOf ("B1"), false);
        const auto perf = percussionPhrase (48, spacing);
        std::vector<int> voiceAt;
        std::uint64_t lastOrder = 0;
        const auto& part = rig.proc.getLowerPart();
        const auto out = rig.render (perf.lastOff + at (0.5), perf.midi, 48, {}, [&] (int) {
            for (int i = 0; i < bs::Part::kVoices; ++i)
            {
                const auto& v = part.getVoice (i);
                if (v.active && v.startOrder > lastOrder)
                {
                    lastOrder = v.startOrder;
                    voiceAt.push_back (i);
                }
            }
        });
        const auto hits = hitTimings (out, perf);
        double lo = 1e9, hi = -1e9, plo = 1e9, phi = -1e9, sum = 0.0;
        std::string voices;
        for (size_t h = 0; h < hits.size(); ++h)
        {
            lo = std::min (lo, hits[h].onsetMs);
            hi = std::max (hi, hits[h].onsetMs);
            plo = std::min (plo, hits[h].peakDb);
            phi = std::max (phi, hits[h].peakDb);
            sum += hits[h].onsetMs;
            voices += " v" + std::to_string (h < voiceAt.size() ? voiceAt[h] : -1);
        }
        std::printf ("B1 spacing %.2f s: onset spread %.3f ms, peak spread %.3f dB, mean onset %.3f ms, voices%s\n", spacing, hi - lo, phi - plo,
                     sum / static_cast<double> (hits.size()), voices.c_str());
    }
    // G8 and H4: a 30 ms note, then the same note 0.5 s later: the second note's peak, RMS and octave bands over 0.5 s
    for (const char* label : { "G8", "H4" })
    {
        Rig rig (slotOf (label), false);
        Performance perf;
        addNote (perf, 0.05, 0.08, 60, kVelocity);
        addNote (perf, 0.55, 0.58, 60, kVelocity);
        finish (perf);
        const auto out = rig.render (at (1.05), perf.midi);
        Performance second;
        second.firstOn = at (0.55);
        second.lastOff = at (1.05);
        const auto m = measure (out, second);
        const double peak = std::max (peakAbs (out.l, static_cast<size_t> (second.firstOn), out.l.size()), peakAbs (out.r, static_cast<size_t> (second.firstOn), out.r.size()));
        std::printf ("%s second note: peak %.3f dBFS, RMS %.3f dB, bands", label, dbOf (peak), m.rmsDb);
        for (int b = 0; b < kBands; ++b)
            std::printf (" %.2f", m.bandDb[b]);
        std::printf ("\n");
    }
}

// ---- what moved on the six programs whose later notes land on voices freed by the 0.3 s bound (8.23, after the review) ----
// Renders B1, C2, C3, C6, C8 and D7 (the category phrase; one key repeated at 0.4, 0.6, 0.9 and 1.5 s, each hit held 0.2 s;
// a 16-note chord held 0.3 s and replayed 0.4 s after its release) and writes each render (float32, L then R) and its
// note-on positions to the directory named by BSIDE_TAIL_DUMP. The same case, built on the engine before 8.23, gives the
// other side of the comparison (the figures are in docs/bside-factory-sounds.md, "The reported tail (8.23)").
namespace
{
void movedDump (const juce::File& dir, const std::string& name, const bsbank::Stereo& s, const bsbank::Performance& perf)
{
    // files through JUCE (MSVC rejects the C library call, C4996: docs/engineering-notes.md)
    juce::MemoryBlock samples;
    samples.append (s.l.data(), s.l.size() * sizeof (float));
    samples.append (s.r.data(), s.r.size() * sizeof (float));
    dir.getChildFile (juce::String (name) + ".f32").replaceWithData (samples.getData(), samples.getSize());

    juce::String notes;
    for (const auto& m : perf.midi)
        if (m.msg.isNoteOn())
            notes << juce::String (m.pos) << " " << juce::String (m.msg.getNoteNumber()) << "\n";
    notes << "end " << juce::String (perf.lastOff) << "\n";
    dir.getChildFile (juce::String (name) + ".on").replaceWithText (notes, false, false, "\n");
}
} // namespace

TEST_CASE ("Tail: what moved on B1, C2, C3, C6, C8 and D7 (renders dumped for a comparison with the engine before 8.23)", "[.tail-moved]")
{
    using namespace bsbank;
    const auto dirEnv = juce::SystemStats::getEnvironmentVariable ("BSIDE_TAIL_DUMP", {});
    REQUIRE (juce::File::isAbsolutePath (dirEnv)); // an absolute folder that exists
    const juce::File dir (dirEnv);
    REQUIRE (dir.isDirectory());
    const auto& bank = factoryBank();
    for (const char* label : { "B1", "C2", "C3", "C6", "C8", "D7" })
    {
        const int slot = (label[0] - 'A') * 8 + (label[1] - '1');
        const auto& program = bank.programs[static_cast<size_t> (slot)];
        const juce::String category = program.meta.category;
        const int key = category == "Bass" ? 36 : category == "Percussion" ? 48 : 60;
        int k = 0;
        for (const auto& perf : levelPhrases (slot, category))
        {
            Rig rig (slot, false);
            movedDump (dir, std::string (label) + "_phrase" + std::to_string (k++), rig.play (perf, 1.5), perf);
        }
        for (double spacing : { 0.4, 0.6, 0.9, 1.5 })
        {
            Performance perf;
            for (int i = 0; i < 6; ++i)
                addNote (perf, 0.05 + spacing * i, 0.05 + spacing * i + 0.2, key, kVelocity);
            finish (perf);
            Rig rig (slot, false);
            char name[64];
            std::snprintf (name, sizeof name, "%s_repeat%.1f", label, spacing);
            movedDump (dir, name, rig.play (perf, 1.5), perf);
        }
        {
            Performance perf;
            for (int i = 0; i < 16; ++i)
            {
                addNote (perf, 0.05, 0.35, key - 12 + 2 * i, kVelocity);
                addNote (perf, 0.75, 1.05, key - 12 + 2 * i, kVelocity);
            }
            finish (perf);
            Rig rig (slot, false);
            movedDump (dir, std::string (label) + "_chord", rig.play (perf, 1.5), perf);
        }
    }
}
