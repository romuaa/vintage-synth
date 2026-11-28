// Independent review of bside/tail (docs/architecture.md 8.23): the per-table analysis (program/TableTail) against the real
// ProgramEngine, its worst-case work, the envelope's rate counter under recurring rate writes, and the reported tail
// against what the processor renders for programs outside the bank. The checks that hold are visible; the probes that
// only print are hidden ([.tail-review-*]). Every case is hidden: the ones marked "fails on bafb64d" document the review's
// findings (run them with their tag), the others are slow probes whose checks hold.
#include <catch2/catch_test_macros.hpp>

#include "../integration/BankSound.h"

#include "bside/chip/Chip.h"
#include "bside/chip/ChipTypes.h"
#include "bside/engine/ProgramEngine.h"
#include "bside/engine/ProgramSink.h"
#include "bside/program/TableReader.h"
#include "bside/program/TableTail.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace vs::bside;

namespace
{
// ---- the engine's envelope writes, recorded ------------------------------------------------------------------------

struct EnvWrite
{
    std::uint64_t cycle;
    int osc;
    std::uint8_t ad, sr;
};

struct EnvRecorder final : engine::ProgramSink
{
    std::vector<EnvWrite> writes;
    void frequency (std::uint64_t, int, double) noexcept override {}
    void pulseWidth (std::uint64_t, int, double) noexcept override {}
    void control (std::uint64_t, int, std::uint8_t) noexcept override {}
    void envelope (std::uint64_t cycle, int osc, std::uint8_t ad, std::uint8_t sr) noexcept override { writes.push_back ({ cycle, osc, ad, sr }); }
    void cutoff (std::uint64_t, double) noexcept override {}
    void resonanceRouting (std::uint64_t, std::uint8_t) noexcept override {}
    void modeVolume (std::uint64_t, std::uint8_t) noexcept override {}
    void clearEnvelopeTimers (std::uint64_t) noexcept override {}
    void resetChip (std::uint64_t) noexcept override {}
};

struct EngineRun
{
    int changes[3] {};  // changes of the release nibble after the note-off (against the rate in force at the note-off)
    int maxRelease[3] { -1, -1, -1 }; // the largest release nibble written after the note-off
    bool ended = false; // every wave lane ended within the run
};

/** Note-on, `ticksBefore` more ticks, a note-off one cycle before the next tick, then up to `ticksAfter` ticks. */
EngineRun runEngine (const program::Program& prog, int ticksBefore, int ticksAfter, engine::RestartPolicy policy)
{
    engine::ProgramEngine e;
    e.prepare ({});
    e.setTickPeriod (256);
    engine::HostInputs h;
    for (auto& o : h.osc)
    {
        o.enabled = true;
        o.waveBits = 0x40;
        o.attackDecay = 0x00;
        o.sustainRelease = 0xf0;
    }
    e.setHost (h);
    EnvRecorder rec;
    e.noteOn (0, prog, policy, false, rec);
    for (int i = 0; i < ticksBefore; ++i)
        e.runTick (rec);
    int rate[3] { 0, 0, 0 };
    for (const auto& w : rec.writes)
        rate[w.osc] = w.sr & 15;
    const std::size_t mark = rec.writes.size();
    e.noteOff (e.nextTickCycle() - 1, rec);
    EngineRun r;
    for (int i = 0; i < ticksAfter && e.anyWaveLaneRunning(); ++i)
    {
        e.runTick (rec);
        if (rec.writes.size() > 100000)
            break;
    }
    r.ended = ! e.anyWaveLaneRunning();
    for (std::size_t i = mark; i < rec.writes.size(); ++i)
    {
        const auto& w = rec.writes[i];
        const int nib = w.sr & 15;
        if (nib != rate[w.osc])
            ++r.changes[w.osc];
        rate[w.osc] = nib;
        r.maxRelease[w.osc] = std::max (r.maxRelease[w.osc], nib);
    }
    return r;
}

/** A random table text: wave lanes with adsr, pitch, wave and gate rows, labels, jumps, repeats, ends, ticks, release
    labels in some lanes only, optionally a restart section with firstwave. */
std::string randomTable (std::mt19937& rng, bool& firstwave)
{
    auto pick = [&] (int n) { return static_cast<int> (rng() % static_cast<unsigned> (n)); };
    std::string t = "bside-table 1\n";
    firstwave = pick (4) == 0;
    if (firstwave)
        t += "[restart]\nmode classic\nfirstwave pulse\n";
    const char* hex = "0123456789abcdef";
    for (int lane = 0; lane < 3; ++lane)
    {
        if (pick (10) < 3)
            continue;
        t += "[wave" + std::to_string (lane + 1) + "]\n";
        const int rows = 1 + pick (10);
        const int releaseRow = pick (2) == 0 ? pick (rows) : -1;
        for (int r = 0; r < rows; ++r)
        {
            if (r == releaseRow)
                t += "release:\n";
            else
                t += "l" + std::to_string (r) + ":\n";
            std::string row;
            const int cmds = 1 + pick (3);
            for (int c = 0; c < cmds; ++c)
            {
                if (! row.empty())
                    row += ", ";
                switch (pick (5))
                {
                    case 0:
                    case 1: row += std::string ("adsr 0 0 f ") + hex[pick (16)]; break;
                    case 2: row += "pitch +" + std::to_string (pick (12)); break;
                    case 3: row += "wave pulse+gate +0"; break;
                    default: row += pick (2) == 0 ? "gate off" : "gate on"; break;
                }
            }
            const int flow = pick (10);
            auto label = [&] (int k) { return k == releaseRow ? std::string ("release") : "l" + std::to_string (k); };
            if (flow == 0)
                row += ", jump " + label (pick (rows));
            else if (flow == 1)
                row += ", repeat " + label (pick (rows)) + " " + std::to_string (1 + pick (4));
            else if (flow == 2 && r == rows - 1)
                row += ", end";
            else if (pick (3) == 0)
                row += " ticks " + std::to_string (pick (4));
            t += "    " + row + "\n";
        }
    }
    return t;
}

// ---- the plugin, at any host rate ---------------------------------------------------------------------------------

/** BankSound's Rig at a chosen host rate and offline flag (the oversampling factor follows: 8.4.4). */
struct RateRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    bsbank::TempDir temp;
    double fs;
    explicit RateRig (double rate, bool offline = false, int slot = 0) : fs (rate)
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        proc.setNonRealtime (offline);
        proc.setPlayConfigDetails (0, 2, fs, 512);
        proc.prepareToPlay (fs, 512);
        REQUIRE (proc.getPresets().selectProgram (slot));
        set ("master.limiter", 0.0f);
    }
    void set (const juce::String& id, float plain)
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getState().getParameter (id));
        REQUIRE (p != nullptr);
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
    }
    int at (double s) const { return static_cast<int> (std::lround (s * fs)); }
    /** Renders `n` samples with note events at absolute sample positions (pos, note, velocity; velocity 0 = off). */
    bsbank::Stereo render (int n, std::vector<std::tuple<int, int, int>> ev, int block = 256)
    {
        std::stable_sort (ev.begin(), ev.end(), [] (const auto& a, const auto& b) { return std::get<0> (a) < std::get<0> (b); });
        bsbank::Stereo out;
        out.l.assign (static_cast<size_t> (n), 0.0f);
        out.r.assign (static_cast<size_t> (n), 0.0f);
        juce::AudioBuffer<float> buf (2, block);
        size_t next = 0;
        for (int pos = 0; pos < n;)
        {
            const int len = std::min (block, n - pos);
            juce::MidiBuffer mb;
            while (next < ev.size() && std::get<0> (ev[next]) < pos + len)
            {
                const auto& [p, note, vel] = ev[next];
                mb.addEvent (vel > 0 ? juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (vel)) : juce::MidiMessage::noteOff (1, note), p - pos);
                ++next;
            }
            buf.setSize (2, len, false, false, true);
            buf.clear();
            proc.processBlock (buf, mb);
            std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + len, out.l.begin() + pos);
            std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + len, out.r.begin() + pos);
            pos += len;
        }
        return out;
    }
    /** The measure of BankSound's lastSoundingSeconds at this rate (10 ms windows from `from`, mean removed, -80 dBFS). */
    double lastSounding (const bsbank::Stereo& s, int from) const
    {
        const double threshold = std::pow (10.0, -80.0 / 20.0);
        const size_t w = static_cast<size_t> (at (0.01));
        const size_t n = s.l.size();
        double last = 0.0;
        for (size_t i0 = static_cast<size_t> (from); i0 < n; i0 += w)
        {
            const size_t i1 = std::min (n, i0 + w);
            double ml = 0.0, mr = 0.0;
            for (size_t i = i0; i < i1; ++i)
            {
                ml += s.l[i];
                mr += s.r[i];
            }
            ml /= static_cast<double> (i1 - i0);
            mr /= static_cast<double> (i1 - i0);
            for (size_t i = i0; i < i1; ++i)
                if (std::max (std::abs (s.l[i] - ml), std::abs (s.r[i] - mr)) > threshold)
                    last = static_cast<double> (static_cast<int> (i) - from) / fs;
        }
        return last;
    }
};

struct Probe
{
    double reported = 0.0, sounds = 0.0;
};

/** Keys held `hold` s from 0.05 s, then the reported tail + `extra` s: the reported tail and the last sounding time. */
Probe probeTail (RateRig& rig, const std::vector<int>& keys, double hold, int velocity = 127, double extra = 1.0)
{
    rig.render (256, {}); // the table and the parameters are committed by the first block
    Probe p;
    p.reported = rig.proc.getTailLengthSeconds();
    std::vector<std::tuple<int, int, int>> ev;
    const int on = rig.at (0.05), off = rig.at (0.05 + hold);
    for (int k : keys)
    {
        ev.emplace_back (on, k, velocity);
        ev.emplace_back (off, k, 0);
    }
    const auto out = rig.render (off + rig.at (p.reported + extra), ev);
    p.sounds = rig.lastSounding (out, off);
    return p;
}

std::vector<std::string> lines (const std::string& text)
{
    std::vector<std::string> out;
    size_t a = 0;
    while (a <= text.size())
    {
        const size_t b = text.find ('\n', a);
        out.push_back (text.substr (a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos)
            break;
        a = b + 1;
    }
    return out;
}

void initPatch (RateRig& rig)
{
    for (int n = 1; n <= 3; ++n)
        rig.set ("lower.osc" + juce::String (n) + ".release", 0.0f);
}
} // namespace

// =====================================================================================================================
// 1. TableTail against the real engine
// =====================================================================================================================

TEST_CASE ("Tail review: the table analysis bounds what the real engine writes after a note-off (random tables)", "[.tail-review-fuzz][slow]")
{
    std::mt19937 rng (20261128u);
    int accepted = 0, underCount = 0, underRelease = 0, firstwaveMiss = 0, printed = 0;
    for (int iter = 0; iter < 20000; ++iter)
    {
        bool fw = false;
        const std::string text = randomTable (rng, fw);
        const auto r = program::readTable (text);
        if (! r.ok)
            continue;
        ++accepted;
        const auto tail = program::tableTail (r.program);
        for (int before : { 0, 1, 2, 3, 5, 8, 13, 30 })
            for (auto policy : { engine::RestartPolicy::clean, engine::RestartPolicy::authentic })
            {
                const auto run = runEngine (r.program, before, 70000, policy);
                for (int n = 0; n < 3; ++n)
                {
                    const auto& l = tail.wave[n];
                    if (run.maxRelease[n] > std::max<int> (l.maxRelease, 0) && r.program.lanes[n].numRows > 0)
                        ++underRelease;
                    if (! l.ratesRecur && run.changes[n] > l.adsrAfterNoteOff)
                    {
                        ++underCount;
                        if (fw)
                            ++firstwaveMiss;
                        if (! fw && printed++ < 6)
                            std::printf ("UNDERCOUNT lane %d: engine %d changes, analysis %d (recur %d), ticks before the note-off %d, policy %d\n%s\n", n + 1,
                                         run.changes[n], l.adsrAfterNoteOff, l.ratesRecur ? 1 : 0, before, static_cast<int> (policy), text.c_str());
                    }
                }
            }
    }
    std::printf ("accepted %d tables; undercounted changes %d (of them with firstwave %d); undercounted release %d\n", accepted, underCount, firstwaveMiss, underRelease);
    CHECK (accepted > 1000);
    CHECK (underRelease == 0);
    CHECK (underCount == 0);
}

TEST_CASE ("Tail review: a firstwave table's row 0 runs after a note-off that comes before tick 1, and its change of rate is not counted",
           "[.tail-review-firstwave]")
{
    const auto r = program::readTable ("bside-table 1\n[restart]\nmode classic\nfirstwave pulse\n[wave1]\n    adsr 0 0 f c, wave pulse+gate +0\n    end\n");
    REQUIRE (r.ok);
    const auto tail = program::tableTail (r.program);
    const auto run = runEngine (r.program, 0, 100, engine::RestartPolicy::clean);
    std::printf ("analysis: adsr after note-off %d; engine: %d changes after a note-off before tick 1\n", tail.wave[0].adsrAfterNoteOff, run.changes[0]);
    CHECK (run.changes[0] <= tail.wave[0].adsrAfterNoteOff);
}

TEST_CASE ("Tail review: the worst table for the analysis's work", "[.tail-review-time]")
{
    // every lane: nested repeats to the tick bound, each tick runs a burst of many delay-0 rows with many commands
    std::string t = "bside-table 1\n";
    for (int lane = 1; lane <= 3; ++lane)
    {
        t += "[wave" + std::to_string (lane) + "]\n";
        t += "a:\n    pitch +0\nb:\n    pitch +1\nc:\n";
        // a chain of rows with ticks 0 (one tick runs them all), adsr rows of two releases
        for (int k = 0; k < 40; ++k)
            t += std::string ("    adsr 0 0 f ") + (k % 2 == 0 ? "3" : "3") + ", pitch +1, pitch +2, gate on ticks 0\n";
        t += "    adsr 0 0 f 4 ticks 1\n    repeat c 255\n    repeat b 255\n    repeat a 255\n    end\n";
    }
    const auto r = program::readTable (t);
    INFO (r.message());
    REQUIRE (r.ok);
    double worst = 0.0;
    for (int i = 0; i < 5; ++i)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto tail = program::tableTail (r.program);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
        worst = std::max (worst, ms);
        CHECK (tail.wave[0].ratesRecur);
    }
    std::printf ("worst tableTail time: %.2f ms (text %zu bytes)\n", worst, t.size());
    CHECK (worst < 500.0);
}

// =====================================================================================================================
// 2. The rate counter under recurring rate writes (chip level): is 756 x (P + 1 + 32 768) a bound?
// =====================================================================================================================

TEST_CASE ("Tail review: alternating release writes can hold the envelope far longer than the recurring-rates formula", "[.tail-review-stall]")
{
    // The envelope at its sustain level 255, then the release written as rate a at the note-off and rate b / rate a
    // alternately every T cycles (what a release-section loop of two adsr rows writes at a tick period T). The time to 0 is
    // compared with 8.23's recurring-rates E = 756 x (P[max] + 1 + 32 768) / clock.
    const double clock = 985248.0;
    struct Pair
    {
        int a, b;
    };
    for (const Pair pr : { Pair { 0, 10 }, Pair { 0, 15 }, Pair { 3, 11 }, Pair { 0, 4 } })
        for (const std::uint32_t T : { 1024u, 2048u, 4096u, 16384u, 19656u })
        {
            const int R = std::max (pr.a, pr.b);
            const double eRecur = 756.0 * (chip::kRatePeriods[static_cast<size_t> (R)] + 1.0 + 32768.0) / clock;
            double worst = 0.0;
            int worstD = -1;
            for (std::uint32_t d = 0; d < T; d += std::max (1u, T / 256))
            {
                chip::Chip c;
                c.write (0x05, 0x0f); // attack 0, decay 15 (the counter at the note-off anywhere in 0 .. 31 251)
                c.write (0x06, 0xf0 | static_cast<std::uint8_t> (pr.a));
                c.write (0x04, 0x41);
                c.advanceCycles (20000 + d);
                c.write (0x04, 0x40);
                c.write (0x06, static_cast<std::uint8_t> (0xf0 | pr.a));
                const std::uint64_t limit = static_cast<std::uint64_t> (60.0 * clock);
                std::uint64_t t = 0;
                bool useB = true;
                // first tick after the note-off at T - (d mod T) so that d moves the note-off against the tick grid
                std::uint64_t step = T - (d % T);
                while (t < limit && c.envelope (0) != 0)
                {
                    c.advanceCycles (step);
                    t += step;
                    c.write (0x06, static_cast<std::uint8_t> (0xf0 | (useB ? pr.b : pr.a)));
                    useB = ! useB;
                    step = T;
                }
                const double secs = static_cast<double> (t) / clock;
                if (secs > worst)
                {
                    worst = secs;
                    worstD = static_cast<int> (d);
                }
            }
            std::printf ("rates %2d/%2d, T %5u: worst time to 0 %7.2f s (d %d); recurring E %6.2f s%s\n", pr.a, pr.b, T, worst, worstD, eRecur,
                         worst > eRecur ? "   <-- exceeds" : "");
            // fails on bafb64d for T = 1024 .. 16 384: the envelope can stall for as long as the writes go on. The formula it was
            // checked against is withdrawn (8.23, after the independent review: "rates recur" reports the 30 s rule plus E, which
            // the shell caps); the processor-level cases ([.tail-review-stall-plugin], TailTests) check the rule in force, so
            // this chip-level probe only prints.
        }
}

// =====================================================================================================================
// 3. The reported tail against the processor's output
// =====================================================================================================================

TEST_CASE ("Tail review: latency at every host rate and oversampling configuration", "[.tail-review-latency]")
{
    for (double fs : { 22050.0, 32000.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (bool offline : { false, true })
        {
            RateRig rig (fs, offline);
            std::printf ("host %6.0f Hz offline %d: latency %d samples = %.3f ms\n", fs, offline ? 1 : 0, rig.proc.getLatencySamples(),
                         1000.0 * rig.proc.getLatencySamples() / fs);
            CHECK (1000.0 * rig.proc.getLatencySamples() / fs <= 2.0); // the leave term allows 2 ms
        }
}

TEST_CASE ("Tail review: an oscillator whose parameter is Off but whose wave lane raises its gate without a waveform", "[.tail-review-gateonly]")
{
    for (int model : { 0, 1 })
        for (int dc : { 0, 1 })
            for (int rel : { 9, 12 })
            {
                RateRig rig (48000.0);
                initPatch (rig);
                rig.set ("lower.chip.model", static_cast<float> (model));
                rig.set ("lower.chip.volume_dc", static_cast<float> (dc));
                rig.set ("lower.osc2.release", static_cast<float> (rel));
                REQUIRE (rig.proc.getPresets().setTable (0, lines ("bside-table 1\n[wave1]\n    wave pulse+gate +0\n    end\n[wave2]\n    gate on\n    end")).isEmpty());
                const auto p = probeTail (rig, { 48, 55, 60 }, 1.0, 127, 4.0);
                std::printf ("model %c, volume DC %d, osc 2 release %2d: reported %.3f s, sounds until %.3f s%s\n", model == 0 ? 'A' : 'B', dc, rel, p.reported,
                             p.sounds, p.sounds > p.reported ? "   <-- after the tail" : "");
                CHECK (p.sounds <= p.reported); // fails on bafb64d for release 12: the oscillator is not counted
            }
}

TEST_CASE ("Tail review: recurring release writes in a release section, Free tick rate at 1024 cycles", "[.tail-review-stall-plugin]")
{
    RateRig rig (48000.0);
    initPatch (rig);
    rig.set ("lower.osc1.decay", 15.0f);
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.mult", 8.0f);
    rig.set ("lower.tick.free_hz", static_cast<float> (985248.0 / (8.0 * 1024.0)));
    REQUIRE (rig.proc.getPresets().setTable (0, lines ("bside-table 1\n[wave1]\n    wave pulse+gate +0\n    end\nrelease:\nr:\n    adsr 0 f f 0\n    adsr 0 f f a\n    jump r")).isEmpty());
    rig.render (256, {});
    const double reported = rig.proc.getTailLengthSeconds();
    std::printf ("reported %.3f s\n", reported);
    for (double offAt : { 0.30, 0.3011, 0.3023, 0.3037 })
    {
        const int on = rig.at (0.05), off = rig.at (offAt);
        const auto out = rig.render (off + rig.at (reported + 6.0), { { on, 60, 127 }, { off, 60, 0 } });
        std::printf ("note-off at %.4f s: sounds until %.3f s after it%s\n", offAt, rig.lastSounding (out, off), rig.lastSounding (out, off) > reported ? "   <-- after the tail" : "");
        // fails on bafb64d: the envelope stalls until the 30 s rule. The rule in force (8.23 after the review): the synth's tail
        // covers the 30 s rule and the shell reports its cap
        CHECK (rig.lastSounding (out, off) <= rig.proc.synthTailSeconds());
    }
    CHECK (std::abs (reported - 30.0) < 1.0e-9);
}

TEST_CASE ("Tail review: a repeat counter carried into the release section reaches a loop the analysis does not see", "[.tail-review-carried]")
{
    // tick 1 (before the note-off) runs the release row once: its repeat counter is 1 and the lane ends at `done`. At the
    // note-off the lane jumps to the release row again with that counter, falls through and loops over two rates for ever.
    // The analysis starts the release row with every counter at 0 and sees only the jump to `done`.
    const std::string table = "bside-table 1\n[wave1]\n    wave pulse+gate +0\nrelease:\n    adsr 0 f f 0, repeat done 1\nloop:\n    adsr 0 f f 0\n    adsr 0 f f a\n    jump loop\ndone:\n    end";
    const auto r = program::readTable (table);
    REQUIRE (r.ok);
    const auto t = program::tableTail (r.program);
    std::printf ("analysis: max release %d, adsr after note-off %d, recur %d\n", t.wave[0].maxRelease, t.wave[0].adsrAfterNoteOff, t.wave[0].ratesRecur ? 1 : 0);
    const auto run = runEngine (r.program, 2, 2000, engine::RestartPolicy::clean);
    std::printf ("engine after a note-off at tick 2: %d changes of rate within 2000 ticks, lanes ended %d\n", run.changes[0], run.ended ? 1 : 0);
    CHECK (t.wave[0].ratesRecur); // fails on bafb64d: the analysis starts the release row's repeat counter at 0

    RateRig rig (48000.0);
    initPatch (rig);
    rig.set ("lower.osc1.decay", 15.0f);
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.free_hz", static_cast<float> (985248.0 / 4096.0));
    REQUIRE (rig.proc.getPresets().setTable (0, lines (table)).isEmpty());
    rig.render (256, {});
    const double reported = rig.proc.getTailLengthSeconds();
    for (double offAt : { 0.30, 0.3013 })
    {
        const int on = rig.at (0.05), off = rig.at (offAt);
        const auto out = rig.render (off + rig.at (34.0), { { on, 60, 127 }, { off, 60, 0 } });
        const double s = rig.lastSounding (out, off);
        std::printf ("reported %.3f s; note-off at %.4f s: sounds until %.3f s after it%s\n", reported, offAt, s, s > reported ? "   <-- after the tail" : "");
        CHECK (s <= rig.proc.synthTailSeconds()); // fails on bafb64d: 2.08 s reported, 30 s sounding
    }
    CHECK (std::abs (reported - 30.0) < 1.0e-9); // rates recur after the note-off: the shell's cap (8.23 after the review)
}

TEST_CASE ("Tail review: margins of the leave term around the author's two thinnest cases", "[.tail-review-margins][slow]")
{
    struct Cfg
    {
        double fs;
        bool offline;
        int model, clock, dc;
        float level, master;
        float pw; // pulse width register for the looping table, or -1: C8 itself
    };
    double worstMargin = 1.0e9;
    const std::string loop = "bside-table 1\n[wave1]\n    wave pulse+gate +0\nvib:\n    pitch +0.2\n    pitch -0.2\n    jump vib\n[pulse1]\n    set ";
    for (int kind = 0; kind < 2; ++kind)
        for (double fs : { 44100.0, 48000.0, 96000.0 })
            for (bool offline : { false, true })
                for (int model : { 0, 1 })
                    for (int clock : { 0, 1 })
                        for (int dc : { 0, 1 })
                            for (float level : { 0.0f, 6.0f })
                                for (float pw : { 0.0f, 4095.0f, 2048.0f })
                                {
                                    if (kind == 1 && pw > 0.0f)
                                        continue; // C8: its own table, one run per configuration
                                    RateRig rig (fs, offline, kind == 0 ? 0 : 23);
                                    rig.set ("master.volume", 6.0f);
                                    rig.set ("lower.mix.level", level);
                                    rig.set ("lower.chip.model", static_cast<float> (model));
                                    rig.set ("lower.chip.volume_dc", static_cast<float> (dc));
                                    rig.set ("chip.clock", static_cast<float> (clock));
                                    std::vector<int> keys;
                                    if (kind == 0)
                                    {
                                        initPatch (rig);
                                        rig.set ("lower.vel.volume", 0.0f);
                                        REQUIRE (rig.proc.getPresets().setTable (0, lines (loop + std::to_string (static_cast<int> (pw)))).isEmpty());
                                        for (int k = 0; k < 16; ++k)
                                            keys.push_back (36 + 3 * k);
                                    }
                                    else
                                        keys = { 36, 48, 60, 72, 84 };
                                    const auto p = probeTail (rig, keys, 1.0, 127, 0.6);
                                    const double margin = p.reported - p.sounds;
                                    worstMargin = std::min (worstMargin, margin);
                                    if (margin < 0.02)
                                        std::printf ("%s fs %.0f off %d model %c clock %d dc %d level %+.0f pw %.0f: reported %.4f sounds %.4f margin %+.4f%s\n",
                                                     kind == 0 ? "loop16" : "C8", fs, offline ? 1 : 0, model == 0 ? 'A' : 'B', clock, dc, level, pw, p.reported, p.sounds,
                                                     margin, margin < 0.0 ? "  <-- AFTER THE TAIL" : "");
                                }
    std::printf ("worst margin %.4f s\n", worstMargin);
    CHECK (worstMargin >= 0.0);
}

TEST_CASE ("Tail review: a late (stolen-voice) note released with the others, release 9, 44.1 kHz: the leave term has no room for its delay",
           "[.tail-review-late][slow]")
{
    // 8.23's leave is 0.5 + 0.003 + 0.001 + 0.002 + 0.010 s. A note that lands on a stolen voice starts 3 ms late and is
    // released 3 ms late (Part::execute, Release of a late note). With E nearly tight (the note-off's turn of the rate
    // counter almost a whole turn) and the 10 ms window of the measure just behind a boundary, the last window that sounds
    // can end after the reported tail. Release 9 at the 50 Hz system: tail 1.29969 s.
    for (int shared : { 0, 1 })
        for (int steal : { 0, 1 })
        {
            int violations = 0, runs = 0;
            double worst = -1.0, reported = 0.0;
            for (int k = 0; k < 150; k += 1)
            {
                RateRig rig (44100.0);
                initPatch (rig);
                REQUIRE (rig.proc.getPresets().setTable (0, {}).isEmpty());
                rig.set ("lower.osc1.release", 9.0f);
                rig.set ("lower.osc1.decay", 11.0f);
                rig.set ("lower.osc1.attack", 0.0f);
                rig.set ("lower.osc1.sustain", 15.0f);
                rig.set ("lower.filter.topology", static_cast<float> (shared));
                rig.set ("lower.osc1.pw", 3.0f); // a narrow pulse: DC in the board's high-pass, the voice leaves by the 500 ms rule
                rig.set ("lower.chip.model", 0.0f);
                rig.render (256, {});
                reported = rig.proc.getTailLengthSeconds();
                std::vector<std::tuple<int, int, int>> ev;
                const int off = rig.at (1.0) + k;
                for (int n = 0; n < 16; ++n)
                {
                    ev.emplace_back (rig.at (0.05), 40 + n, 100);
                    ev.emplace_back (off, 40 + n, 0);
                }
                if (steal == 1)
                    for (int n = 0; n < 16; ++n) // every voice stolen: sixteen notes start (and are released) 3 ms late
                    {
                        ev.emplace_back (rig.at (0.3), 60 + n, 100);
                        ev.emplace_back (off, 60 + n, 0);
                    }
                const auto out = rig.render (off + rig.at (reported + 0.3), ev);
                const double s = rig.lastSounding (out, off);
                ++runs;
                worst = std::max (worst, s);
                if (s > reported)
                    ++violations;
            }
            std::printf ("%s, %s: reported %.5f s, worst last sounding %.5f s, %d of %d note-off offsets after the tail\n", shared ? "Shared" : "Per Note",
                         steal ? "16 more notes steal every voice" : "16 notes", reported, worst, violations, runs);
            CHECK (violations == 0);
        }
}

TEST_CASE ("Tail review: the 0.3 s bound with late notes, Shared and Per Note, at 44.1 kHz", "[.tail-review-late-bound][slow]")
{
    const std::string loop = "bside-table 1\n[wave1]\n    wave pulse+gate +0\nvib:\n    pitch +0.2\n    pitch -0.2\n    jump vib\n[pulse1]\n    set 0";
    for (int shared : { 0, 1 })
        for (int steal : { 0, 1 })
            for (int model : { 0, 1 })
            {
                double worst = -1.0, reported = 0.0;
                for (int k = 0; k < 48; k += 3)
                {
                    RateRig rig (44100.0);
                    initPatch (rig);
                    rig.set ("lower.vel.volume", 0.0f);
                    rig.set ("lower.chip.model", static_cast<float> (model));
                    rig.set ("lower.filter.topology", static_cast<float> (shared));
                    rig.set ("master.volume", 6.0f);
                    rig.set ("lower.mix.level", 6.0f);
                    REQUIRE (rig.proc.getPresets().setTable (0, lines (loop)).isEmpty());
                    rig.render (256, {});
                    reported = rig.proc.getTailLengthSeconds();
                    std::vector<std::tuple<int, int, int>> ev;
                    const int off = rig.at (1.0) + k;
                    for (int n = 0; n < 16; ++n)
                    {
                        ev.emplace_back (rig.at (0.05), 36 + 3 * n, 127);
                        ev.emplace_back (off, 36 + 3 * n, 0);
                        if (steal == 1)
                        {
                            ev.emplace_back (rig.at (0.5), 37 + 3 * n, 127);
                            ev.emplace_back (off, 37 + 3 * n, 0);
                        }
                    }
                    const auto out = rig.render (off + rig.at (reported + 0.3), ev);
                    worst = std::max (worst, rig.lastSounding (out, off));
                }
                std::printf ("%s, %s, model %c: reported %.4f s, worst last sounding %.4f s%s\n", shared ? "Shared" : "Per Note", steal ? "all late" : "on time",
                             model == 0 ? 'A' : 'B', reported, worst, worst > reported ? "  <-- AFTER THE TAIL" : "");
                CHECK (worst <= reported);
            }
}
