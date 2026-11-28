// Diagnostic (hidden, tag [.modela-first-hit]; it asserts the mechanism, not a release gate): why the first hit of a
// percussion phrase on Model A peaks 1 to 2.6 dB above the later hits, while Model B's spread is about 0.1 dB.
//
// The mechanism, shown at three levels (chip chain alone, the part through the real preset path, and program variants):
// Model A's voice output carries a DC proportional to its envelope (OutputStage kEnvDc = 0.403 render units per full
// envelope; Model B: 0). Every note's envelope therefore pushes a DC pulse into the board's 1.196 Hz high-pass
// (docs/architecture.md 8.15.7; time constant 133 ms). A voice that starts from idle starts with the board settled on
// the static level (8.21.1: OutputStage::primeBoard), so its envelope's DC step adds in full to the hit's peak. A
// repeated note retriggers the same voice (Poly rule (1): the busy voice already playing that note), and that voice's
// board high-pass has not recovered from the previous hit: after the previous envelope fell, its output sits below the
// static level (the undershoot of the high-pass), and the next step starts from there. The later hits are the ones
// that differ; the first hit is the one with the settled board.
//
// Run: BSideTests "[.modela-first-hit]" -s   (prints figures per hit; the REQUIREs pin only the direction of the effect)

#include <catch2/catch_test_macros.hpp>

#include "BankSound.h"
#include "bside/chip/ChipVoice.h"
#include "bside/chip/Filter.h"
#include "bside/chip/OutputStage.h"

#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace bsbank;
namespace chip = vs::bside::chip;

namespace
{
// ---- level 1: the chip chain alone (ChipVoice, Per Note, its own filter), driven by register writes ----------------

struct ChipHit
{
    double peak = 0.0;     // max |y - static level| from the note-on to the next note-on (reference units)
    double peakPos = 0.0;  // largest positive excursion
    double peakNeg = 0.0;  // largest negative excursion (as a positive number)
    double baseline = 0.0; // mean of y - static level over the 1 ms before the note-on
    int envAtOn = 0;       // envelope counter of oscillator 1 at the note-on
};

struct ChipRun
{
    std::vector<ChipHit> hits;
    double spreadDb = 0.0;
};

double spreadOf (const std::vector<double>& peaksLinear)
{
    double lo = 1e30, hi = 0.0;
    for (double p : peaksLinear)
    {
        lo = std::min (lo, p);
        hi = std::max (hi, p);
    }
    return 20.0 * std::log10 (hi / lo);
}

/** Eight gate-on/off pairs of a triangle at about 880 Hz on oscillator 1 (attack 0, decay 0, sustain 15, release `rel`),
    direct to the mixer, volume 15, at the given spacing and hold; the chain starts settled (suspend before the first
    render, as the part's start from idle). board: false renders the chain before the board filters (test aid). */
ChipRun chipHits (chip::Model model, int rel, double spacing, double hold, bool board, int waveControl = 0x10)
{
    constexpr double rate = 96000.0;
    auto v = std::make_unique<chip::ChipVoice>();
    auto f = std::make_unique<chip::Filter>();
    chip::Config cfg;
    cfg.model = model;
    cfg.internalRate = rate;
    cfg.volumeDc = false;
    v->prepare (cfg);
    f->prepare (model, rate, 0.5f);
    v->setFilter (f.get());
    v->boardFiltersEnabled (board);

    chip::OscInput osc;
    osc.frequency = 880.0 * 16777216.0 / 985248.0;
    osc.pulseWidth = 2048.0f;
    osc.attackDecay = 0x00;
    osc.sustainRelease = 0xf0; // release 0 first: the chip's power-on envelope counter (0xaa, releasing) runs out
    osc.control = static_cast<std::uint8_t> (waveControl); // waveform, gate off
    v->setOscillator (0, osc);
    v->write (0x17, 0x00); // nothing through the filter
    v->write (0x18, 0x0f); // no filter mode, volume 15
    v->suspend();          // the next render starts settled on the static level
    v->skipSamples (static_cast<int> (0.1 * rate)); // digital time only, as an idle voice of the part
    REQUIRE (v->chip().envelope (0) == 0);
    osc.sustainRelease = static_cast<std::uint8_t> (0xf0 | (rel & 0x0f));
    v->setOscillator (0, osc);

    const int lead = static_cast<int> (0.05 * rate);
    const int step = static_cast<int> (spacing * rate);
    const int on = static_cast<int> (hold * rate);
    const int total = lead + 8 * step;
    std::vector<double> y (static_cast<size_t> (total), 0.0);
    int pos = 0;
    auto renderTo = [&] (int end) {
        if (end > pos)
            v->render (y.data() + pos, end - pos);
        pos = end;
    };
    ChipRun run;
    renderTo (lead);
    const double staticLevel = y[static_cast<size_t> (lead - 1)];
    std::vector<double> peaks;
    for (int k = 0; k < 8; ++k)
    {
        const int a = lead + k * step;
        renderTo (a);
        ChipHit h;
        h.envAtOn = v->chip().envelope (0);
        osc.control = static_cast<std::uint8_t> (waveControl | 0x01);
        v->setOscillator (0, osc);
        renderTo (a + on);
        osc.control = static_cast<std::uint8_t> (waveControl);
        v->setOscillator (0, osc);
        renderTo (a + step);
        const int w = static_cast<int> (0.001 * rate);
        double acc = 0.0;
        for (int i = a - w; i < a; ++i)
            acc += y[static_cast<size_t> (i)] - staticLevel;
        h.baseline = acc / w;
        for (int i = a; i < a + step; ++i)
        {
            const double d = y[static_cast<size_t> (i)] - staticLevel;
            h.peakPos = std::max (h.peakPos, d);
            h.peakNeg = std::max (h.peakNeg, -d);
        }
        h.peak = std::max (h.peakPos, h.peakNeg);
        peaks.push_back (h.peak);
        run.hits.push_back (h);
    }
    run.spreadDb = spreadOf (peaks);
    return run;
}

void printChip (const char* label, const ChipRun& r)
{
    std::printf ("%-58s spread %.2f dB\n", label, r.spreadDb);
    std::printf ("    peak dB re hit 1:");
    for (const auto& h : r.hits)
        std::printf (" %+.2f", 20.0 * std::log10 (h.peak / r.hits[0].peak));
    std::printf ("\n    baseline before on (re hit-1 peak, %%):");
    for (const auto& h : r.hits)
        std::printf (" %+.1f", 100.0 * h.baseline / r.hits[0].peak);
    std::printf ("\n    +peak / -peak:");
    for (const auto& h : r.hits)
        std::printf (" %.4f/%.4f", h.peakPos, h.peakNeg);
    std::printf ("\n    env at on:");
    for (const auto& h : r.hits)
        std::printf (" %d", h.envAtOn);
    std::printf ("\n");
}

// ---- level 2 and 3: the part through the real preset path ------------------------------------------------------------

struct PartHit
{
    double peakDb = -200.0;
    double baseline = 0.0; // mean of both channels over the 5 ms before the note-on
    int voice = -1;        // the voice the note started on
    bool fromIdle = false; // that voice was not active before the note-on
    int envAtOn = -1;      // its oscillator-1 envelope counter just before the note-on
};

struct PartRun
{
    std::vector<PartHit> hits;
    double spreadDb = 0.0;
    int model = -1; // the chip model the voices ran (0 A, 1 B)
};

int voiceIndexOf (const bs::BSideProcessor& proc, const bs::NoteVoice* v)
{
    for (int i = 0; i < bs::Part::kVoices; ++i)
        if (&proc.getLowerPart().getVoice (i) == v)
            return i;
    return -1;
}

/** Plays `perf` (note-ons at multiples of 48 samples) on program `prog` in `slot` and reads, per hit, which voice it
    started and the state before it. */
PartRun partHits (const vs::presets::Program& prog, int slot, const Performance& perf, double tail = 1.0)
{
    Rig rig (slot, false, &prog);
    const auto ons = noteOnPositions (perf);
    PartRun run;
    run.hits.resize (ons.size());
    std::vector<std::array<bool, bs::Part::kVoices>> activeBefore (ons.size());
    const auto out = rig.render (perf.lastOff + at (tail), perf.midi, 48, {}, [&] (int) {
        for (size_t h = 0; h < ons.size(); ++h)
        {
            if (rig.now == ons[h])
            {
                for (int i = 0; i < bs::Part::kVoices; ++i)
                    activeBefore[h][static_cast<size_t> (i)] = rig.proc.getLowerPart().getVoice (i).active;
                // the voice the note will take: a busy voice on the same note, else unknown until after the block
                if (const auto* nv = newestVoice (rig.proc, 0))
                    run.hits[h].envAtOn = nv->chain.chip().envelope (0);
            }
            if (rig.now == ons[h] + 48)
            {
                const auto* nv = newestVoice (rig.proc, 0);
                run.hits[h].voice = voiceIndexOf (rig.proc, nv);
                if (run.hits[h].voice >= 0)
                    run.hits[h].fromIdle = ! activeBefore[h][static_cast<size_t> (run.hits[h].voice)];
                if (nv != nullptr)
                    run.model = nv->chain.config().model == chip::Model::A ? 0 : 1;
            }
        }
    });
    const auto ht = hitTimings (out, perf);
    double lo = 1e9, hi = -1e9;
    for (size_t h = 0; h < ons.size(); ++h)
    {
        run.hits[h].peakDb = ht[h].peakDb;
        lo = std::min (lo, ht[h].peakDb);
        hi = std::max (hi, ht[h].peakDb);
        double acc = 0.0;
        const int w = at (0.005);
        for (int i = ons[h] - w; i < ons[h]; ++i)
            acc += 0.5 * (static_cast<double> (out.l[static_cast<size_t> (i)]) + static_cast<double> (out.r[static_cast<size_t> (i)]));
        run.hits[h].baseline = acc / w;
    }
    run.spreadDb = hi - lo;
    return run;
}

void printPart (const std::string& label, const PartRun& r)
{
    std::printf ("%-62s model %c spread %.2f dB\n", label.c_str(), r.model == 0 ? 'A' : 'B', r.spreadDb);
    std::printf ("    peaks dBFS:");
    for (const auto& h : r.hits)
        std::printf (" %.2f", h.peakDb);
    std::printf ("\n    voice (i = from idle):");
    for (const auto& h : r.hits)
        std::printf (" %d%s", h.voice, h.fromIdle ? "i" : "");
    std::printf ("\n    env of the newest voice before on:");
    for (const auto& h : r.hits)
        std::printf (" %d", h.envAtOn);
    std::printf ("\n    output mean over 5 ms before on (x1e3):");
    for (const auto& h : r.hits)
        std::printf (" %+.2f", 1e3 * h.baseline);
    std::printf ("\n");
}

Performance hits (int note, double spacing, double hold, int n = 8)
{
    Performance p;
    for (int i = 0; i < n; ++i)
        addNote (p, 0.05 + spacing * i, 0.05 + spacing * i + hold, note, kVelocity);
    finish (p);
    return p;
}

int slotNamed (const vs::presets::Bank& bank, const char* name)
{
    for (size_t i = 0; i < bank.programs.size(); ++i)
        if (bank.programs[i].meta.name == name)
            return static_cast<int> (i);
    return -1;
}

/** A copy of a program with Lower's parameter `suffix` set to `value`. */
vs::presets::Program withParam (const vs::presets::Program& p, const char* suffix, float value)
{
    Rig r (-1);
    const int i = r.schema().indexOf (juce::String ("lower.") + suffix);
    REQUIRE (i >= 0);
    auto q = p;
    q.values[static_cast<size_t> (i)] = value;
    return q;
}

/** A copy with every table line containing `from` replaced by the same line with `from` -> `to`. */
vs::presets::Program withTableEdit (const vs::presets::Program& p, const std::string& from, const std::string& to)
{
    auto q = p;
    for (auto& tone : q.data)
        for (auto& line : tone)
        {
            const auto at = line.find (from);
            if (at != std::string::npos)
                line.replace (at, from.size(), to);
        }
    return q;
}
} // namespace

TEST_CASE ("Model A first hit: the chip chain alone (envelope DC through the board high-pass)", "[.modela-first-hit]")
{
    std::printf ("\nModel A envelope DC %.6f, Model B %.6f (render units per full envelope; OutputStage)\n",
                 chip::OutputStage::envelopeDc (chip::Model::A), chip::OutputStage::envelopeDc (chip::Model::B));

    // release 0: the envelope is back at 0 long before the next hit, so the envelope state at the note-on is equal
    // for every hit; only the board high-pass carries history
    const auto a0 = chipHits (chip::Model::A, 0, 0.25, 0.2, true);
    const auto b0 = chipHits (chip::Model::B, 0, 0.25, 0.2, true);
    const auto a0off = chipHits (chip::Model::A, 0, 0.25, 0.2, false);
    const auto a0far = chipHits (chip::Model::A, 0, 2.0, 0.2, true);
    // release 8 (900 ms nominal) as F5 and G1: the envelope is still high at the next note-on
    const auto a8 = chipHits (chip::Model::A, 8, 0.25, 0.2, true);
    const auto b8 = chipHits (chip::Model::B, 8, 0.25, 0.2, true);
    const auto a8off = chipHits (chip::Model::A, 8, 0.25, 0.2, false);

    printChip ("A, release 0, 0.25 s apart, board on", a0);
    printChip ("B, release 0, 0.25 s apart, board on", b0);
    printChip ("A, release 0, 0.25 s apart, BOARD OFF (test aid)", a0off);
    printChip ("A, release 0, 2.0 s apart, board on", a0far);
    printChip ("A, release 8, 0.25 s apart, board on", a8);
    printChip ("B, release 8, 0.25 s apart, board on", b8);
    printChip ("A, release 8, 0.25 s apart, BOARD OFF (test aid)", a8off);

    // the mechanism: with the board high-pass, Model A's first hit stands out and the later hits start below the static
    // level; without the board (or with hits far apart, or on Model B) it does not
    CHECK (a0.spreadDb > 1.0);
    CHECK (a0.hits[1].baseline < -0.05 * a0.hits[0].peak);
    CHECK (a0off.spreadDb < 0.3);
    CHECK (a0far.spreadDb < 0.3);
    CHECK (b0.spreadDb < 0.3);
}

TEST_CASE ("Model A first hit: the factory drums through the part, Model A against Model B", "[.modela-first-hit]")
{
    const auto& bank = factoryBank();
    const auto perf = phrase (Phrase::Percussion);
    for (const char* name : { "Body Snare", "Rattle Snare", "Key Tom", "Falling Noise Snare", "Square Kick", "Swept Snare" })
    {
        const int slot = slotNamed (bank, name);
        REQUIRE (slot >= 0);
        const auto& prog = bank.programs[static_cast<size_t> (slot)];
        printPart (std::string (name) + ", as shipped", partHits (prog, slot, perf));
        const auto a = partHits (withParam (prog, "chip.model", 0.0f), slot, perf);
        printPart (std::string (name) + ", chip.model A", a);
        const auto far = partHits (withParam (prog, "chip.model", 0.0f), slot, hits (48, 1.5, 0.2));
        printPart (std::string (name) + ", chip.model A, hits 1.5 s apart", far);
        const auto b = partHits (withParam (prog, "chip.model", 1.0f), slot, perf);
        printPart (std::string (name) + ", chip.model B", b);
        const auto aDc = partHits (withParam (withParam (prog, "chip.model", 0.0f), "chip.volume_dc", 1.0f), slot, perf);
        printPart (std::string (name) + ", chip.model A, volume DC on", aDc);
    }
}

TEST_CASE ("Model A first hit: tonal notes (Init and a Model A lead), first note against later ones", "[.modela-first-hit]")
{
    const auto& bank = factoryBank();
    for (const char* name : { "Init", "Warm Saw Lead" })
    {
        const int slot = slotNamed (bank, name);
        REQUIRE (slot >= 0);
        const auto& prog = bank.programs[static_cast<size_t> (slot)];
        for (int model : { 0, 1 })
        {
            const auto p = withParam (prog, "chip.model", static_cast<float> (model));
            printPart (std::string (name) + ", note 60, 0.5 s held 0.4 s", partHits (p, slot, hits (60, 0.5, 0.4, 6)));
            printPart (std::string (name) + ", note 60, 1.0 s held 0.8 s", partHits (p, slot, hits (60, 1.0, 0.8, 5)));
        }
    }
}

TEST_CASE ("Model A first hit: what a Model A percussion program can do (variants of Body Snare)", "[.modela-first-hit]")
{
    const auto& bank = factoryBank();
    const int slot = slotNamed (bank, "Body Snare");
    REQUIRE (slot >= 0);
    const auto perf = phrase (Phrase::Percussion);
    const auto a = withParam (bank.programs[static_cast<size_t> (slot)], "chip.model", 0.0f);
    printPart ("A as shipped (adsr 0 0 f 8)", partHits (a, slot, perf));
    printPart ("A, release 0 (adsr 0 0 f 0)", partHits (withTableEdit (a, "adsr 0 0 f 8", "adsr 0 0 f 0"), slot, perf));
    printPart ("A, release 4 (adsr 0 0 f 4)", partHits (withTableEdit (a, "adsr 0 0 f 8", "adsr 0 0 f 4"), slot, perf));
    printPart ("A, decay 5 sustain 0 release 5 (adsr 0 5 0 5)", partHits (withTableEdit (a, "adsr 0 0 f 8", "adsr 0 5 0 5"), slot, perf));
    printPart ("A, decay 3 sustain 0 release 3 (adsr 0 3 0 3)", partHits (withTableEdit (a, "adsr 0 0 f 8", "adsr 0 3 0 3"), slot, perf));
    // through the chip's own filter: high-pass (mode 3) or band-pass removes the envelope's DC before the mixer
    for (float cutoff : { 100.0f, 300.0f })
    {
        auto hp = withParam (withParam (withParam (withParam (a, "osc1.filter", 1.0f), "osc2.filter", 1.0f), "filter.mode", 3.0f), "filter.cutoff", cutoff);
        printPart ("A, both oscillators through the filter, high-pass, cutoff " + std::to_string (static_cast<int> (cutoff)), partHits (hp, slot, perf));
    }
    // Poly with the note on a fresh voice each hit is not available (rule (1) retriggers the busy voice); Mono assign
    // (Solo) also keeps one voice: shown for completeness
    printPart ("A, assign Solo", partHits (withParam (a, "assign.mode", 2.0f), slot, perf));
}
