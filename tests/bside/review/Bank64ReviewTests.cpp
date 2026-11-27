// Independent review of the bank of 64 (docs/architecture.md 8.22 on top of 8.21.2): programs C1 to H8. Written from the
// contract and the program files, not from the authors' tests. The probe reads the chip's registers of the part's newest voice
// after every 1 ms block (BankSound.h's Rig/probe, checked by the reviewer: tick = ProgramEngine::tickIndex() - 1, the registers
// after the tick's writes).
//
//   [.bank64-dump]     hidden: per program, the registers per tick (prints only)
//   [.bank64-spread]   hidden: noise drums' hit-to-hit peak spread across hit spacings and the noise register at each hit
//   [.bank64-tail]     hidden: when each program's output really falls silent after its last note-off, against the reported tail
//   [.bank64-timing]   hidden: the in-time gate read on the contract's phrase for every drum (no isolated-hit substitute)
//   [.bank64-legato]   hidden: whether a legato note restarts the table of the Solo leads; G2's frequency registers
//   [bank64-review]    default/slow: row checks of C1 to H8 that the authors' tests do not make (each able to fail)
#include <catch2/catch_test_macros.hpp>

#include "../integration/BankSound.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <tuple>
#include <vector>

using namespace bsbank;

namespace
{
double hzNote (double n) { return 440.0 * std::exp2 ((n - 69.0) / 12.0); }
double semis (double hz, int key) { return hz > 0.0 ? 12.0 * std::log2 (hz / hzNote (key)) : -99.0; }
double midiOf (double hz) { return hz > 0.0 ? 69.0 + 12.0 * std::log2 (hz / 440.0) : -99.0; }

int slotOf (const char* label)
{
    return (label[0] - 'A') * 8 + (label[1] - '1');
}

struct Played
{
    int part, note;
};

/** Which part(s) and key a program is probed on. */
std::vector<Played> probeKeys (int slot, const juce::String& cat)
{
    if (slot == kH7)
        return { { 0, 36 }, { 1, 60 } };
    if (slot == slotOf ("H8"))
        return { { 0, 36 }, { 1, 60 } };
    if (cat == "Dual")
        return { { 0, 60 }, { 1, 60 } };
    if (cat == "Bass")
        return { { 0, 36 } };
    if (cat == "Percussion")
        return { { 0, 48 } };
    return { { 0, 60 } };
}

std::vector<RegisterSample> ticksOf (int slot, int part, int note, int ticks, int velocity = kVelocity, double hold = 1.0)
{
    Rig rig (slot, false);
    const auto p = probe (rig, part, { note }, hold, 0.2, velocity);
    return tickSamples (p.samples, ticks);
}

std::string tickLine (const RegisterSample& s, int key)
{
    char buf[512];
    std::string line;
    if (! s.voiceFound)
        return " (not seen)";
    for (int n = 0; n < 3; ++n)
    {
        const int c = control (s, n);
        if (c == 0 && s.env[n] == 0)
            continue;
        std::snprintf (buf, sizeof buf, " o%d c%02X %+7.2f st (=%6.2f) pw%4d e%3d ad%02X sr%02X |", n + 1, c, semis (freqHz (s, n), key), midiOf (freqHz (s, n)),
                       pulseWidth (s, n), s.env[n], osc (s, n, 5), osc (s, n, 6));
        line += buf;
    }
    std::snprintf (buf, sizeof buf, " fc%4d r%2d rt%d m%d", cutoffRegister (s), resonance (s), routing (s), filterMode (s));
    return line + buf;
}
} // namespace

// ---- hidden: the dump -------------------------------------------------------------------------------------------------

TEST_CASE ("Bank64 review: register dump of C1 to H8", "[.bank64-dump]")
{
    const auto& bank = factoryBank();
    for (int slot = kFirstSixteen; slot < kBankSize; ++slot)
    {
        const auto& prog = bank.programs[static_cast<size_t> (slot)];
        Rig info (slot, false);
        std::printf ("\n===== %s %s [%s] key.mode %.0f split %.0f tail %.2f s\n", info.presets().positionName (slot).toRawUTF8(), prog.meta.name.toRawUTF8(),
                     prog.meta.category.toRawUTF8(), info.get ("key.mode"), info.get ("key.split_point"), info.proc.getTailLengthSeconds());
        for (const auto& k : probeKeys (slot, prog.meta.category))
        {
            const juce::String pre = k.part == 0 ? "lower." : "upper.";
            std::printf ("  part %d key %d: model %s assign %.0f restart %.0f tick.rate %.0f mult %.0f vel.cutoff %.2f key_follow %.0f porta %.2f level %.1f pan %.2f\n",
                         k.part, k.note, info.get (pre + "chip.model") > 0.5f ? "B" : "A", info.get (pre + "assign.mode"), info.get (pre + "restart.policy"),
                         info.get (pre + "tick.rate"), info.get (pre + "tick.mult"), info.get (pre + "vel.cutoff"), info.get (pre + "filter.key_follow"),
                         info.get (pre + "porta.time"), info.get (pre + "mix.level"), info.get (pre + "mix.pan"));
            const auto t = ticksOf (slot, k.part, k.note, 26);
            const auto t2 = ticksOf (slot, k.part, k.note + 7, 26);
            if (t[0].voiceFound)
                std::printf ("    tick period %u cycles (%.2f ms)\n", t[0].tickPeriod, 1000.0 * t[0].tickPeriod / 985248.0);
            for (int i = 0; i < 26; ++i)
                std::printf ("    t%02d%s   [key+7: o1 %+.2f st]\n", i, tickLine (t[static_cast<size_t> (i)], k.note).c_str(),
                             t2[static_cast<size_t> (i)].voiceFound ? semis (freqHz (t2[static_cast<size_t> (i)], 0), k.note) : -99.0);
        }
    }
}

// ---- hidden: noise drums across hit spacings ---------------------------------------------------------------------------

namespace
{
struct SpreadRun
{
    double spreadDb = 0.0;
    std::string row;
};

/** Eight hits on `note` at `spacing`, held min(0.2, 0.8 x spacing); the peak of every hit and the voice and noise registers it starts on. */
SpreadRun spreadAt (int slot, int note, double spacing, int part = 0, bool solo = false)
{
    Rig rig (slot, false);
    if (solo)
        rig.set (part == 0 ? "lower.assign.mode" : "upper.assign.mode", 2.0f);
    Performance perf;
    const double hold = std::min (0.2, 0.8 * spacing);
    for (int i = 0; i < 8; ++i)
        addNote (perf, 0.05 + spacing * i, 0.05 + spacing * i + hold, note, kVelocity);
    finish (perf);
    // the voice each hit starts on, and its noise registers when its tick 0 has run
    std::vector<int> voiceAt;
    std::vector<std::uint32_t> noiseAt;
    std::uint64_t lastOrder = 0;
    const auto& p = part == 0 ? rig.proc.getLowerPart() : rig.proc.getUpperPart();
    const auto out = rig.render (perf.lastOff + at (0.5), perf.midi, 48, {}, [&] (int) {
        for (int i = 0; i < bs::Part::kVoices; ++i)
        {
            const auto& v = p.getVoice (i);
            if (v.active && v.startOrder > lastOrder)
            {
                lastOrder = v.startOrder;
                voiceAt.push_back (i);
                noiseAt.push_back (v.chain.chip().noiseRegister (0));
            }
        }
    });
    const auto hits = hitTimings (out, perf);
    double lo = 1e9, hi = -1e9;
    SpreadRun r;
    for (size_t h = 0; h < hits.size(); ++h)
    {
        lo = std::min (lo, hits[h].peakDb);
        hi = std::max (hi, hits[h].peakDb);
        char buf[96];
        std::snprintf (buf, sizeof buf, " %.2f(v%d,%06x)", hits[h].peakDb, h < voiceAt.size() ? voiceAt[h] : -1, h < noiseAt.size() ? static_cast<unsigned> (noiseAt[h]) : 0u);
        r.row += buf;
    }
    r.spreadDb = hi - lo;
    return r;
}
} // namespace

TEST_CASE ("Bank64 review: noise drums, peak spread across hit spacings, voice and noise register per hit", "[.bank64-spread]")
{
    for (const char* d : { "B3", "F4", "F7", "G2" })
        for (const bool solo : { false, true })
            for (const double sp : { 0.125, 0.15, 0.2, 0.25, 0.35, 0.5, 0.7, 1.0, 1.5 })
            {
                const auto r = spreadAt (slotOf (d), 48, sp, 0, solo);
                std::printf ("%s %s spacing %.3f s: spread %.2f dB |%s\n", d, solo ? "Solo" : "Poly", sp, r.spreadDb, r.row.c_str());
            }
}

// ---- hidden: real tail against the reported tail -----------------------------------------------------------------------

TEST_CASE ("Bank64 review: when the output falls silent after the last note-off, against the reported tail", "[.bank64-tail]")
{
    const auto& bank = factoryBank();
    for (int slot = 1; slot < kBankSize; ++slot)
    {
        const auto& prog = bank.programs[static_cast<size_t> (slot)];
        // one key held 1 s (the key the dump uses), released, then 12 s
        for (const auto& k : probeKeys (slot, prog.meta.category))
        {
            Rig rig (slot, false);
            Performance perf;
            addNote (perf, 0.05, 1.05, k.note, kVelocity);
            finish (perf);
            const auto out = rig.play (perf, 12.0);
            const double tail = rig.proc.getTailLengthSeconds();
            // the last sample above -80 dBFS and above -60 dBFS after the note-off; and the same with the mean of 10 ms windows removed
            double last80 = 0.0, last60 = 0.0, lastAc80 = 0.0;
            for (size_t i = static_cast<size_t> (perf.lastOff); i < out.l.size(); ++i)
            {
                const double a = std::max (std::abs (static_cast<double> (out.l[i])), std::abs (static_cast<double> (out.r[i])));
                const double t = static_cast<double> (static_cast<int> (i) - perf.lastOff) / kFs;
                if (a > 1.0e-4)
                    last80 = t;
                if (a > 1.0e-3)
                    last60 = t;
            }
            const size_t w = static_cast<size_t> (at (0.01));
            for (size_t i0 = static_cast<size_t> (perf.lastOff); i0 + w < out.l.size(); i0 += w)
            {
                double m = 0.0;
                for (size_t i = i0; i < i0 + w; ++i)
                    m += out.l[i];
                m /= static_cast<double> (w);
                double pk = 0.0;
                for (size_t i = i0; i < i0 + w; ++i)
                    pk = std::max (pk, std::abs (static_cast<double> (out.l[i]) - m));
                if (pk > 1.0e-4)
                    lastAc80 = static_cast<double> (static_cast<int> (i0) - perf.lastOff) / kFs;
            }
            std::printf ("%s %-20s part %d: reported tail %.2f s; last above -60 dBFS %.2f s, above -80 dBFS %.2f s, AC above -80 dB %.2f s%s\n",
                         rig.presets().positionName (slot).toRawUTF8(), prog.meta.name.toRawUTF8(), k.part, tail, last60, last80, lastAc80,
                         lastAc80 > tail ? "   RINGS PAST THE REPORTED TAIL" : "");
        }
    }
}

// ---- hidden: the in-time gate on the contract's phrase ------------------------------------------------------------------

TEST_CASE ("Bank64 review: onset spread on the contract's phrase (0.25 s) for every drum, and restart-policy probes", "[.bank64-timing]")
{
    struct D
    {
        const char* label;
        int slot, note;
    };
    const D drums[] { { "B1", 8, 48 }, { "B2", 9, 48 }, { "B3", 10, 48 }, { "F3", 42, 48 }, { "F4", 43, 48 }, { "F5", 44, 48 }, { "F6", 45, 48 }, { "F7", 46, 48 },
                      { "F8", 47, 48 }, { "G1", 48, 48 }, { "G2", 49, 48 }, { "G3", 50, 48 }, { "H7k", 62, 36 }, { "H7s", 62, 60 } };
    for (const char* policy : { "Clean", "Precondition", "Authentic" })
        for (const auto& d : drums)
        {
            Rig rig (d.slot, false);
            const float pol = std::string (policy) == "Clean" ? 0.0f : std::string (policy) == "Precondition" ? 1.0f : 2.0f;
            rig.set (d.note < 48 || d.slot != 62 ? "lower.restart.policy" : "upper.restart.policy", pol);
            if (d.slot == 62 && d.note >= 48)
                rig.set ("upper.restart.policy", pol);
            const auto perf = percussionPhrase (d.note);
            const auto out = rig.play (perf, 0.5);
            const auto hits = hitTimings (out, perf);
            const auto res = residualBeforeHitsDb (out, perf);
            double lo = 1e9, hi = -1e9, plo = 1e9, phi = -1e9, worst = -200.0;
            std::string row;
            for (size_t h = 0; h < hits.size(); ++h)
            {
                lo = std::min (lo, hits[h].onsetMs);
                hi = std::max (hi, hits[h].onsetMs);
                plo = std::min (plo, hits[h].peakDb);
                phi = std::max (phi, hits[h].peakDb);
                worst = std::max (worst, res[h]);
                row += juce::String (hits[h].onsetMs, 2).toStdString() + " ";
            }
            std::printf ("%-12s %-4s onsets(ms) %s| onset spread %.2f ms, peak spread %.2f dB, worst residual %.1f dB\n", policy, d.label, row.c_str(), hi - lo, phi - plo, worst);
        }
}

// ---- default: row checks of C1 to H8 ------------------------------------------------------------------------------------

namespace
{
constexpr int kNoise = 0x80, kPulse = 0x40, kSaw = 0x20, kTri = 0x10, kRing = 0x04, kSync = 0x02;
int wave (const RegisterSample& s, int n) { return control (s, n) & 0xf0; }
double st (const RegisterSample& s, int n, int key) { return semis (freqHz (s, n), key); }
} // namespace

TEST_CASE ("Bank64 review: wave-lane sequences of C1 to H8 per tick (waveform bits, pitch courses, absolute against relative)", "[bank64-review][slow]")
{
    // C1: tick 0 noise at a fixed pitch, then a pulse at the key
    {
        const auto a = ticksOf (slotOf ("C1"), 0, 60, 4), b = ticksOf (slotOf ("C1"), 0, 72, 4);
        CHECK (wave (a[0], 0) == kNoise);
        CHECK (std::abs (freqHz (a[0], 0) - freqHz (b[0], 0)) < 0.01); // the noise tick is at a fixed pitch
        for (int i = 1; i < 4; ++i)
        {
            CHECK (wave (a[static_cast<size_t> (i)], 0) == kPulse);
            CHECK (std::abs (st (a[static_cast<size_t> (i)], 0, 60)) < 0.05);
        }
    }
    // C7: triangle + sync + ring, oscillator 1 falling from +19 to +12 over the attack, source oscillator 3 at the key
    {
        const auto a = ticksOf (slotOf ("C7"), 0, 60, 8);
        const double want[] { 19, 17, 15, 13, 12, 12, 12, 12 };
        for (int i = 0; i < 8; ++i)
        {
            const auto& s = a[static_cast<size_t> (i)];
            CHECK ((control (s, 0) & (kTri | kSync | kRing)) == (kTri | kSync | kRing));
            CHECK (std::abs (st (s, 0, 60) - want[i]) < 0.05);
            CHECK (std::abs (st (s, 2, 60)) < 0.05); // the source
        }
        CHECK (a[0].env[0] < a[4].env[0]); // the attack is still rising while the interval falls
    }
    // C8 above, D7 below: the octave alternates every tick
    for (const auto& [label, key, oct] : { std::tuple { "C8", 60, 12.0 }, std::tuple { "D7", 36, -12.0 } })
    {
        const auto a = ticksOf (slotOf (label), 0, key, 10);
        int alternations = 0;
        for (int i = 1; i < 10; ++i)
        {
            const double x = st (a[static_cast<size_t> (i)], 0, key), y = st (a[static_cast<size_t> (i - 1)], 0, key);
            alternations += (std::abs (std::abs (x - y) - 12.0) < 0.05) ? 1 : 0;
            CHECK ((std::abs (x) < 0.05 || std::abs (x - oct) < 0.05));
        }
        INFO (label);
        CHECK (alternations == 9);
    }
    // D3: noise tick, then a pulse sliding up into the key from -12
    {
        const auto a = ticksOf (slotOf ("D3"), 0, 60, 10);
        CHECK (wave (a[0], 0) == kNoise);
        CHECK (std::abs (st (a[1], 0, 60) + 12.0) < 0.05);
        for (int i = 2; i < 9; ++i)
            CHECK (st (a[static_cast<size_t> (i)], 0, 60) > st (a[static_cast<size_t> (i - 1)], 0, 60));
        CHECK (std::abs (st (a[8], 0, 60)) < 0.05);
    }
    // D4: a triangle tick, a noise tick, then a pulse
    {
        const auto a = ticksOf (slotOf ("D4"), 0, 36, 4);
        CHECK (wave (a[0], 0) == kTri);
        CHECK (wave (a[1], 0) == kNoise);
        CHECK (wave (a[2], 0) == kPulse);
        CHECK (wave (a[3], 0) == kPulse);
    }
    // E1: oscillator 2 sawtooth synced to a silent oscillator 1 at the key, stepping down from +19 to +7
    {
        const auto a = ticksOf (slotOf ("E1"), 0, 36, 14);
        for (int i = 0; i < 13; ++i)
        {
            const auto& s = a[static_cast<size_t> (i)];
            CHECK ((control (s, 1) & (kSaw | kSync)) == (kSaw | kSync));
            CHECK (std::abs (st (s, 1, 36) - (19.0 - i)) < 0.05);
            CHECK (std::abs (st (s, 0, 36)) < 0.05);
            CHECK (wave (s, 0) == 0);
        }
    }
    // the table arpeggios: steps one per tick, relative to the key, the period of the row
    struct Arp
    {
        const char* label;
        std::vector<double> steps;
        int waveBits;
    };
    const Arp arps[] { { "E4", { 0, 5, 9 }, kSaw }, { "E5", { 0, 3, 7, 10 }, kPulse }, { "E6", { 0, 4, 7 }, kPulse }, { "E7", { 0, 7 }, kPulse },
                       { "F1", { 0, 5, 7 }, kPulse }, { "F2", { 0, 4, 7, 11 }, kSaw } };
    for (const auto& arp : arps)
    {
        INFO (arp.label);
        for (const int key : { 60, 67 })
        {
            const auto a = ticksOf (slotOf (arp.label), 0, key, 16);
            REQUIRE (a[0].voiceFound);
            CHECK (std::abs (1000.0 * a[0].tickPeriod / 985248.0 - 19.95) < 0.05); // Frame, multiplier 1
            // after the first row(s), one step per tick, cycling
            const size_t first = std::string (arp.label) == "E7" ? 1 : 0;
            for (size_t i = first; i < first + 2 * arp.steps.size(); ++i)
                CHECK (std::abs (st (a[i], 0, key) - arp.steps[(i - first) % arp.steps.size()]) < 0.05);
        }
    }
    // F2 is a sawtooth (the row: no waveform given, the file says sawtooth)
    CHECK (wave (ticksOf (slotOf ("F2"), 0, 60, 2)[1], 0) == kSaw);
    // E8: minor steps, pulse then sawtooth
    {
        const auto a = ticksOf (slotOf ("E8"), 0, 60, 12);
        const double want[] { 0, 3, 7, 0, 3, 7, 0, 3, 7, 0, 3, 7 };
        const int wv[] { kPulse, kPulse, kPulse, kSaw, kSaw, kSaw, kPulse, kPulse, kPulse, kSaw, kSaw, kSaw };
        for (size_t i = 0; i < 12; ++i)
        {
            CHECK (std::abs (st (a[i], 0, 60) - want[i]) < 0.05);
            CHECK (wave (a[i], 0) == wv[i]);
        }
    }
    // drums: absolute pitches (every key the same) except F6, which follows the key
    for (const char* d : { "F3", "F4", "F5", "F7", "F8", "G1", "G2", "G3" })
    {
        INFO (d);
        const auto a = ticksOf (slotOf (d), 0, 48, 8), b = ticksOf (slotOf (d), 0, 55, 8);
        for (size_t i = 0; i < 8; ++i)
            CHECK (freqRegister (a[i], 0) == freqRegister (b[i], 0));
    }
    {
        const auto a = ticksOf (slotOf ("F6"), 0, 48, 8), b = ticksOf (slotOf ("F6"), 0, 60, 8);
        const double want[] { 24, 16, 10, 6, 3, 1, 0 };
        CHECK (wave (a[0], 0) == kNoise);
        for (size_t i = 1; i < 8; ++i)
        {
            CHECK (wave (a[i], 0) == kTri);
            CHECK (std::abs (st (a[i], 0, 48) - want[i - 1]) < 0.05);
            CHECK (std::abs (st (b[i], 0, 60) - want[i - 1]) < 0.05);
        }
    }
    // F3: a pulse falling in pitch; F4: noise falling; F8: noise and pulse alternating every tick; G2: noise stepping
    {
        const auto a = ticksOf (slotOf ("F3"), 0, 48, 6);
        for (size_t i = 2; i < 6; ++i)
        {
            CHECK (wave (a[i], 0) == kPulse);
            CHECK (freqHz (a[i], 0) < freqHz (a[i - 1], 0));
        }
        const auto f4 = ticksOf (slotOf ("F4"), 0, 48, 14);
        for (size_t i = 0; i < 14; ++i)
            CHECK (wave (f4[i], 0) == kNoise);
        CHECK (freqHz (f4[13], 0) < freqHz (f4[0], 0));
        const auto f8 = ticksOf (slotOf ("F8"), 0, 48, 6);
        for (size_t i = 0; i < 6; ++i)
            CHECK (wave (f8[i], 0) == (i % 2 == 0 ? kNoise : kPulse));
        const auto g2 = ticksOf (slotOf ("G2"), 0, 48, 6);
        for (size_t i = 0; i < 6; ++i)
            CHECK (wave (g2[i], 0) == kNoise);
        CHECK (freqRegister (g2[1], 0) != freqRegister (g2[0], 0));
    }
    // H1 loops: tick 24's pitch equals tick 0's after a rise to +12; H3: the same pattern on every key
    {
        const auto a = ticksOf (slotOf ("H1"), 0, 60, 50);
        CHECK (std::abs (st (a[12], 0, 60) - 12.0) < 0.05);
        CHECK (std::abs (st (a[24], 0, 60)) < 0.05);
        CHECK (std::abs (st (a[36], 0, 60) - 12.0) < 0.05); // and again: it repeats
        const auto h3a = ticksOf (slotOf ("H3"), 0, 48, 10), h3b = ticksOf (slotOf ("H3"), 0, 72, 10);
        for (size_t i = 0; i < 10; ++i)
            CHECK (freqRegister (h3a[i], 0) == freqRegister (h3b[i], 0));
    }
    // G8: a wide downward slide (at least four octaves, falling at every tick)
    {
        const auto a = ticksOf (slotOf ("G8"), 0, 60, 22);
        for (size_t i = 1; i < 21; ++i)
            CHECK (st (a[i], 0, 60) < st (a[i - 1], 0, 60));
        CHECK (st (a[0], 0, 60) - st (a[20], 0, 60) >= 48.0);
    }
    // the ring and sync sources at their fixed intervals (Fixed): D1 oscillator 3 an octave below the key, E2 an octave above, both ring on
    for (const auto& [label, key, interval] : { std::tuple { "D1", 60, -12.0 }, std::tuple { "E2", 36, 12.0 } })
    {
        INFO (label);
        const auto a = ticksOf (slotOf (label), 0, key, 4);
        CHECK ((control (a[2], 0) & (kTri | kPulse | kRing)) == (kTri | kPulse | kRing));
        CHECK (std::abs (st (a[2], 2, key) - interval) < 0.05);
    }
    // H6's Upper flickers by an octave; H5's Lower sounds an octave down
    {
        const auto a = ticksOf (slotOf ("H6"), 1, 60, 6);
        for (size_t i = 1; i < 6; ++i)
            CHECK (std::abs (std::abs (st (a[i], 0, 60) - st (a[i - 1], 0, 60)) - 12.0) < 0.05);
        const auto l = ticksOf (slotOf ("H5"), 0, 60, 3);
        CHECK (std::abs (st (l[2], 0, 60) + 12.0) < 0.05);
        CHECK (wave (l[2], 0) == kSaw);
    }
}

TEST_CASE ("Bank64 review: filter, width and velocity rows of C1 to H8", "[bank64-review][slow]")
{
    // C5: the filter lane lowers the cutoff at every note (also at a second, detached note), velocity moves it
    {
        Rig rig (slotOf ("C5"), false);
        std::vector<Midi> midi { noteOn (at (0.1), 60), noteOff (at (0.5), 60), noteOn (at (0.7), 67), noteOff (at (1.1), 67) };
        const auto p = probeMidi (rig, 0, midi, 1.3);
        int first0 = -1, first5 = -1, second0 = -1, second5 = -1;
        bool secondSeen = false;
        for (const auto& s : p.samples)
        {
            if (! s.voiceFound)
                continue;
            const bool second = s.seconds > 0.7;
            if (second && s.tick == 0)
                secondSeen = true;
            if (s.tick == 0)
                (second ? second0 : first0) = cutoffRegister (s);
            if (s.tick == 5)
                (second && secondSeen ? second5 : first5) = cutoffRegister (s);
        }
        CHECK (first0 - first5 >= 5 * 64 - 1);
        CHECK (second0 - second5 >= 5 * 64 - 1);
        const auto loud = ticksOf (slotOf ("C5"), 0, 60, 2, 127), soft = ticksOf (slotOf ("C5"), 0, 60, 2, 40);
        CHECK (cutoffRegister (loud[0]) > cutoffRegister (soft[0]));
        CHECK (filterMode (loud[0]) == 1);
        CHECK ((routing (loud[0]) & 1) == 1);
    }
    // D2: band-pass, key follow
    {
        const auto a = ticksOf (slotOf ("D2"), 0, 36, 2), b = ticksOf (slotOf ("D2"), 0, 84, 2);
        CHECK (filterMode (a[0]) == 2);
        CHECK (cutoffRegister (b[0]) - cutoffRegister (a[0]) == 8 * 48);
    }
    // D6: the cutoff rises, then falls below where it started, within the note
    {
        const auto a = ticksOf (slotOf ("D6"), 0, 36, 22);
        int top = 0, topAt = 0;
        for (size_t i = 0; i < 22; ++i)
            if (cutoffRegister (a[i]) > top)
            {
                top = cutoffRegister (a[i]);
                topAt = static_cast<int> (i);
            }
        CHECK (topAt >= 3);
        CHECK (top > cutoffRegister (a[0]));
        CHECK (cutoffRegister (a[21]) < cutoffRegister (a[0]));
        CHECK (resonance (a[0]) == 15);
        CHECK (filterMode (a[0]) == 1);
    }
    // D5: the width sweep restarts at every note
    {
        Rig rig (slotOf ("D5"), false);
        std::vector<Midi> midi { noteOn (at (0.1), 36), noteOff (at (0.5), 36), noteOn (at (0.7), 36), noteOff (at (1.1), 36) };
        const auto p = probeMidi (rig, 0, midi, 1.3);
        std::vector<int> widthAtTick3;
        for (const auto& s : p.samples)
            if (s.voiceFound && s.tick == 3 && (widthAtTick3.empty() || s.seconds > 0.7))
                if (widthAtTick3.size() < 2 && (widthAtTick3.empty() || s.seconds > 0.7))
                    widthAtTick3.push_back (pulseWidth (s, 0));
        REQUIRE (widthAtTick3.size() == 2);
        CHECK (widthAtTick3[0] == widthAtTick3[1]);
    }
    // G4: a slow width sweep (rises tick by tick); G5: the cutoff opens slowly (over a second or more)
    {
        const auto a = ticksOf (slotOf ("G4"), 0, 60, 30);
        CHECK (pulseWidth (a[20], 0) > pulseWidth (a[1], 0));
        CHECK (pulseWidth (a[20], 0) - pulseWidth (a[19], 0) <= 32);
        const auto g5 = ticksOf (slotOf ("G5"), 0, 60, 60, kVelocity, 2.0);
        CHECK (cutoffRegister (g5[59]) > cutoffRegister (g5[0]) + 400);
        CHECK (filterMode (g5[0]) == 1);
    }
    // H2: the filter sweep loops (up, down, and up again while the key is held)
    {
        const auto a = ticksOf (slotOf ("H2"), 0, 60, 130, kVelocity, 3.0);
        CHECK (cutoffRegister (a[40]) > cutoffRegister (a[0]) + 500);
        CHECK (cutoffRegister (a[80]) < cutoffRegister (a[40]) - 500);
        CHECK (cutoffRegister (a[120]) > cutoffRegister (a[80]) + 500);
        CHECK (filterMode (a[0]) == 2);
        CHECK (wave (a[1], 0) == kNoise);
    }
    // F7 and G2 through the high-pass; G1 through the low-pass with a falling cutoff
    {
        CHECK (filterMode (ticksOf (slotOf ("F7"), 0, 48, 1)[0]) == 4);
        CHECK (filterMode (ticksOf (slotOf ("G2"), 0, 48, 1)[0]) == 4);
        const auto g1 = ticksOf (slotOf ("G1"), 0, 48, 10);
        CHECK (filterMode (g1[0]) == 1);
        CHECK (cutoffRegister (g1[9]) < cutoffRegister (g1[0]) - 800);
    }
}

TEST_CASE ("Bank64 review: models, key modes, Solo and split points of C1 to H8 as the rows and readings say", "[bank64-review]")
{
    const auto& bank = factoryBank();
    struct Row
    {
        const char* label;
        char lower, upper; // 'A', 'B', or 0: the row leaves it to the drafting
    };
    const Row rows[] { { "C1", 'A', 0 }, { "C2", 'A', 0 }, { "C3", 'B', 0 }, { "C4", 'A', 0 }, { "C5", 'A', 0 }, { "C6", 'B', 0 }, { "C7", 'A', 0 }, { "C8", 'A', 0 },
                       { "D1", 'B', 0 }, { "D2", 'B', 0 }, { "D3", 'A', 0 }, { "D4", 'A', 0 }, { "D5", 'A', 0 }, { "D6", 'A', 0 }, { "D7", 'A', 0 }, { "D8", 'A', 0 },
                       { "E1", 'A', 0 }, { "E2", 'B', 0 }, { "E3", 'B', 0 }, { "E4", 'B', 0 }, { "E5", 'A', 0 }, { "E6", 'A', 0 }, { "E7", 'A', 0 }, { "E8", 'A', 0 },
                       { "F1", 'B', 0 }, { "F2", 'B', 0 }, { "F7", 'B', 0 }, { "G2", 'B', 0 }, { "G3", 'B', 0 }, { "G4", 'B', 0 }, { "G5", 'A', 0 }, { "G6", 'B', 0 },
                       { "G7", 'B', 0 }, { "G8", 'B', 0 }, { "H1", 'B', 0 }, { "H2", 'A', 0 }, { "H3", 'B', 0 }, { "H4", 'A', 0 }, { "H5", 'A', 'B' }, { "H6", 'B', 'B' },
                       { "H8", 'A', 'A' } };
    // F3 to F6, F8, G1 and H7 (Model A in the rows) are kept on Model B by "After the drafting": not checked here
    Rig rig (-1, false);
    for (const auto& r : rows)
    {
        const auto& p = bank.programs[static_cast<size_t> (slotOf (r.label))];
        INFO (r.label << " " << p.meta.name);
        const auto model = [&] (const char* part) { return p.values[static_cast<size_t> (rig.schema().indexOf (juce::String (part) + "chip.model"))] > 0.5f ? 'B' : 'A'; };
        CHECK (model ("lower.") == r.lower);
        if (r.upper != 0)
            CHECK (model ("upper.") == r.upper);
        // Frame tick, multiplier 1, Clean in every part that sounds
        for (const char* part : { "lower.", "upper." })
        {
            const auto v = [&] (const char* id) { return p.values[static_cast<size_t> (rig.schema().indexOf (juce::String (part) + id))]; };
            CHECK (v ("tick.rate") < 0.5f);
            CHECK (v ("tick.mult") < 1.5f);
            CHECK (v ("restart.policy") < 0.5f);
        }
    }
    for (const char* solo : { "C4", "C8", "D1" })
    {
        const auto& p = bank.programs[static_cast<size_t> (slotOf (solo))];
        CHECK (p.values[static_cast<size_t> (rig.schema().indexOf ("lower.assign.mode"))] > 1.5f);
    }
    // the shell's arpeggiator, step sequencer and effects off in all 48
    for (int slot = kFirstSixteen; slot < kBankSize; ++slot)
    {
        const auto& p = bank.programs[static_cast<size_t> (slot)];
        INFO (p.meta.name);
        const auto d = rig.schema().defaults();
        for (int i = 0; i < rig.schema().numParams(); ++i)
        {
            const auto id = rig.schema().spec (i).id;
            if (id.startsWith ("arp.") || id.startsWith ("seq.") || id.startsWith ("fx."))
            {
                INFO (id);
                const bool on = (id.endsWith (".mode") || id.endsWith (".level") || id.endsWith (".on") || id.endsWith (".enabled") || id.endsWith (".mix"))
                                && std::abs (p.values[static_cast<size_t> (i)] - d[static_cast<size_t> (i)]) > 1.0e-6f;
                CHECK (! on);
            }
        }
    }
}

// ---- hidden: Solo leads on legato notes; G2's highest noise pitch -------------------------------------------------------

TEST_CASE ("Bank64 review: what a legato note does to the per-note features of the Solo leads; G2's frequency registers", "[.bank64-legato]")
{
    // the Melody phrase is legato (each note-off 10 ms after the next note-on): does the table restart on the second note?
    for (const char* label : { "C1", "C2", "C5", "D3", "D4" })
    {
        Rig rig (slotOf (label), false);
        std::vector<Midi> midi { noteOn (at (0.1), 60), noteOn (at (0.45), 67), noteOff (at (0.46), 60), noteOff (at (0.9), 67) };
        const auto p = probeMidi (rig, 0, midi, 1.0);
        std::uint64_t ticksAtSecond = 0;
        int ctrlAfter = 0, cutoffAfter = 0;
        bool seen = false;
        for (const auto& s : p.samples)
            if (s.voiceFound && s.seconds > 0.452 && ! seen)
            {
                seen = true;
                ticksAtSecond = s.tick;
                ctrlAfter = control (s, 0);
                cutoffAfter = cutoffRegister (s);
            }
        std::printf ("%s legato second note: tick index %llu (0 = the table restarted), control %02X, cutoff %d\n", label,
                     static_cast<unsigned long long> (ticksAtSecond), ctrlAfter, cutoffAfter);
    }
    const auto g2 = ticksOf (slotOf ("G2"), 0, 48, 3);
    std::printf ("G2 frequency registers at tick 0: %d %d %d (0xFFFF = %d is the register's top)\n", freqRegister (g2[0], 0), freqRegister (g2[0], 1),
                 freqRegister (g2[0], 2), 0xffff);
}
