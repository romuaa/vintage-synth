// The Table page (docs/architecture.md 9.9.3.3), the timeline (9.9.4.4) and the step speed (9.9.8): step E5's tests.
//
// Every "picture equals the sound" test compares with a path the picture does not use:
// - the timeline against the engine's golden write traces (tests/bside/golden/*.bstrace, hand- or model-derived files, not the
//   engine's output), replayed through TableTimelineModel::run with each scenario's host, note-off step, policy and idle event;
// - the timeline against the processor's own voice (its chip's registers while the note plays) for four factory programs;
// - the step speed figures against 8.6.1's formula written out here, and against the cycles between the per-step writes on the
//   voice's chip (how the writes are observed: see "Step speed: the cycles between ...").

#include <catch2/catch_test_macros.hpp>

#include "../../support/ui/NullGraphicsContext.h"
#include "../unit/RegisterRecorder.h"
#include "../unit/TableTestUtil.h"
#include "BSideEditorRig.h"
#include "bside/engine/HostMapping.h"
#include "bside/engine/TickClock.h"
#include "bside/program/TableReader.h"
#include "bside/ui/TablePage.h"
#include "bside/ui/TableTimelineView.h"
#include "bside/ui/models/StepSpeedText.h"
#include "bside/ui/models/TableTimelineModel.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <cmath>
#include <fstream>
#include <sstream>

using namespace bs::itest;
namespace model = bs::ui::model;
namespace eng = vs::bside::engine;
namespace prg = vs::bside::program;

namespace
{
// ---- helpers ----------------------------------------------------------------------------------------------------------------

/** The bank slot of the factory program with this name. */
int slotOf (bs::BSideProcessor& proc, const juce::String& name)
{
    // one return after the search: a `return` straight after FAIL is unreachable code for MSVC (C4702, an error here)
    auto& pm = proc.getPresets();
    int slot = -1;
    for (int i = 0; i < pm.bankSize() && slot < 0; ++i)
        if (pm.programName (i) == name)
            slot = i;
    if (slot < 0)
        FAIL ("no factory program named " << name);
    return slot;
}

void loadProgram (EditorRig& rig, const juce::String& name)
{
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, name)));
    rig.tick();
}

bs::ui::TablePage& tablePage (EditorRig& rig, int part)
{
    showPage (rig, 2, part);
    auto& page = rig.editor->getTablePage (part);
    page.refreshNow();
    return page;
}

prg::Program compile (const std::string& text)
{
    const auto r = std::make_unique<prg::ReadResult> (prg::readTable (text));
    INFO (r->message());
    REQUIRE (r->ok);
    return r->program;
}

std::vector<std::string> linesOf (const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
        out.push_back (line);
    return out;
}

// ---- golden scenarios (tests/bside/unit/ProgramEngineGoldenTests.cpp, repeated here as that file repeats gen.py's) -----------

constexpr std::uint32_t kClock50 = 985248;
constexpr std::uint32_t kFrame = 19656;

const char* kKick = R"(bside-table 1
[restart]
mode phase
lead 2
[wave1]
    adsr 0 8 0 8, wave tri+gate =C3
    pitch =F2
    pitch =C2
    pitch =G1 ticks 3
    wave tri =G1
    end
[filter]
    mode lp, cutoff 600, route 1
    sweep -100 x4
    end
)";
const char* kHihat = R"(bside-table 1
[restart]
mode classic
lead 1
[wave1]
    adsr 0 3 0 3, wave noise+gate =F#7
    wave noise+gate =C8 ticks 2
    gate off
    end
[filter]
    mode hp, res 4, cutoff 1500, route 1
    end
)";
const char* kPing = R"(bside-table 1
[pulse1]
    set 100
    pingpong 100 130 10
)";
const char* kRepeat = R"(bside-table 1
[wave1]
top:
    pitch =C4
    repeat top 2
    pitch =A3
    jump top
)";

std::string matrixTable (const char* mode, const char* extra)
{
    return std::string ("bside-table 1\n[restart]\nmode ") + mode + "\nlead 2\n" + extra + "[wave1]\n    wave pulse+gate =C4\n    pitch =G4\n    end\n";
}

eng::HostInputs defaultHost()
{
    eng::HostInputs h;
    h.osc[0].enabled = true;
    h.osc[0].waveBits = 0x40;
    h.osc[0].semitones = 60.0;
    return h;
}

eng::HostInputs hostWithSaw()
{
    auto h = defaultHost();
    h.osc[1].enabled = true;
    h.osc[1].waveBits = 0x20;
    h.osc[1].semitones = 59.88;
    return h;
}

struct GoldenEvent
{
    enum class Kind { noteOn, noteOff, idle } kind;
    std::uint64_t cycle;
    eng::RestartPolicy policy = eng::RestartPolicy::clean;
};

struct Golden
{
    std::string name;
    std::string table;
    eng::HostInputs host;
    std::uint64_t mult;
    std::vector<GoldenEvent> events;
    std::uint64_t endCycle;
};

std::vector<Golden> goldens()
{
    using P = eng::RestartPolicy;
    using K = GoldenEvent::Kind;
    std::vector<Golden> g;
    for (const std::uint64_t m : { std::uint64_t { 1 }, std::uint64_t { 2 }, std::uint64_t { 4 } })
    {
        const std::uint64_t T = kFrame / m;
        g.push_back ({ "snare", bst::kSnare, defaultHost(), m, { { K::noteOn, 0, P::clean }, { K::noteOff, 44312 / m } }, 9 * T - 1 });
        g.push_back ({ "arpeggio", bst::kArpeggio, defaultHost(), m, { { K::noteOn, 0, P::clean }, { K::noteOff, 44312 / m } }, 5 * T - 1 });
        g.push_back ({ "pulselead", bst::kPulseLead, hostWithSaw(), m, { { K::noteOn, 0, P::precondition }, { K::noteOff, 157348 / m } }, 15 * T - 1 });
        g.push_back ({ "filterbass", bst::kFilterBass, defaultHost(), m, { { K::noteOn, 0, P::authentic } }, 18 * T - 1 });
        g.push_back ({ "kick", kKick, defaultHost(), m, { { K::noteOn, 0, P::clean }, { K::noteOff, 2 * T + T / 2 } }, 10 * T - 1 });
        g.push_back ({ "hihat", kHihat, defaultHost(), m, { { K::noteOn, 0, P::precondition }, { K::noteOff, T + T / 4 } }, 6 * T - 1 });
        g.push_back ({ "pingpong", kPing, defaultHost(), m, { { K::noteOn, 0, P::authentic } }, 12 * T - 1 });
        auto depth = defaultHost();
        depth.macro.sweepDepth = 0.5f;
        g.push_back ({ "pingpong_depth", kPing, depth, m, { { K::noteOn, 0, P::authentic } }, 12 * T - 1 });
        g.push_back ({ "repeat", kRepeat, defaultHost(), m, { { K::noteOn, 0, P::authentic } }, 9 * T - 1 });
        const struct { const char* name; P p; } policies[] = { { "clean", P::clean }, { "precondition", P::precondition }, { "authentic", P::authentic } };
        const auto matrix = [&] (P p) {
            // the golden's whole event list; the timeline replays its first note (idle, note-on, note-off) up to the next event
            return std::vector<GoldenEvent> { { K::idle, 0, p },         { K::noteOn, 3 * T, p },  { K::noteOff, 4 * T + 1000 / m, p },
                                              { K::idle, 6 * T, p },     { K::noteOn, 7 * T, p },  { K::noteOn, 9 * T, p },
                                              { K::noteOn, 11 * T, p } };
        };
        for (const char* mode : { "off", "classic", "phase" })
            for (const auto& pol : policies)
                g.push_back ({ std::string ("restart_") + mode + "_" + pol.name, matrixTable (mode, ""), defaultHost(), m, matrix (pol.p), 13 * T - 1 });
        for (const char* mode : { "classic", "phase" })
            for (const auto& pol : policies)
                g.push_back ({ std::string ("firstwave_") + mode + "_" + pol.name, matrixTable (mode, "firstwave tri\n"), defaultHost(), m, matrix (pol.p),
                               13 * T - 1 });
    }
    return g;
}

/** One entry of a write trace: a register write, or a direct operation ("C" Clean's clear, "R" a chip reset). */
struct TraceEntry
{
    std::uint64_t cycle;
    std::string what; // "04=41", "C", "R"
};

std::vector<TraceEntry> readGoldenFile (const std::string& path)
{
    std::ifstream f (path);
    REQUIRE (f.good());
    std::vector<TraceEntry> out;
    std::string line;
    while (std::getline (f, line))
    {
        if (line.empty() || line.rfind ("bside-trace", 0) == 0 || line.rfind ("clock", 0) == 0 || line.rfind ("model", 0) == 0 || line.rfind ("end", 0) == 0)
            continue;
        std::istringstream in (line);
        if (line[0] == '#')
        {
            std::string hash, direct;
            std::uint64_t cycle = 0;
            in >> hash >> cycle >> direct;
            if (direct == "direct:")
                out.push_back ({ cycle, line.find ("reset") != std::string::npos ? "R" : "C" });
            continue;
        }
        std::uint64_t cycle = 0;
        std::string reg, value;
        in >> cycle >> reg >> value;
        out.push_back ({ cycle, reg + "=" + value });
    }
    return out;
}

/** The model's recorded sink calls as trace entries (through the trace tool's own byte encoding). */
std::vector<TraceEntry> entriesOf (const model::TableTimelineModel& m)
{
    eng::RegisterRecorder rec;
    for (int i = 0; i < m.numWrites(); ++i)
    {
        const auto& w = m.writes()[i];
        using K = model::TimelineWrite::Kind;
        switch (w.kind)
        {
            case K::frequency: rec.frequency (w.cycle, w.osc, w.value); break;
            case K::pulseWidth: rec.pulseWidth (w.cycle, w.osc, w.value); break;
            case K::control: rec.control (w.cycle, w.osc, w.a); break;
            case K::envelope: rec.envelope (w.cycle, w.osc, w.a, w.b); break;
            case K::cutoff: rec.cutoff (w.cycle, w.value); break;
            case K::resonanceRouting: rec.resonanceRouting (w.cycle, w.a); break;
            case K::modeVolume: rec.modeVolume (w.cycle, w.a); break;
            case K::clearEnvelopeTimers: rec.clearEnvelopeTimers (w.cycle); break;
            case K::resetChip: rec.resetChip (w.cycle); break;
        }
    }
    static const char* const hexd = "0123456789abcdef";
    std::vector<TraceEntry> out;
    for (const auto& e : rec.log())
    {
        if (e.kind == eng::RegisterRecorder::Kind::write)
            out.push_back ({ e.cycle, std::string { hexd[e.reg >> 4], hexd[e.reg & 15] } + "=" + std::string { hexd[e.value >> 4], hexd[e.value & 15] } });
        else
            out.push_back ({ e.cycle, e.kind == eng::RegisterRecorder::Kind::resetChip ? "R" : "C" });
    }
    return out;
}

/** Entries grouped by step: group 0 = before the note-on (the idle writes), group 1 + k = step k (by cycle, from the note-on). Each
    entry keeps its cycle within its step ("1000:04=41"), so a step that runs at another cycle (a wrong period) differs; the
    note-off's writes are marked "off:" instead (the golden scenarios release the key at their own cycle, the run half a step
    after the last held step). */
std::vector<std::vector<std::string>> bySteps (const std::vector<TraceEntry>& entries, std::uint64_t noteOn, std::uint64_t period, std::uint64_t windowEnd,
                                               int steps, std::uint64_t noteOffCycle)
{
    std::vector<std::vector<std::string>> out (static_cast<std::size_t> (steps + 1));
    for (const auto& e : entries)
    {
        if (e.cycle >= windowEnd)
            continue;
        const std::uint64_t step = e.cycle < noteOn ? 0 : (e.cycle - noteOn) / period;
        const std::size_t g = e.cycle < noteOn ? 0 : static_cast<std::size_t> (1 + step);
        const std::string at = e.cycle == noteOffCycle ? std::string ("off")
                                                       : std::to_string (e.cycle < noteOn ? e.cycle : e.cycle - noteOn - step * period);
        if (g < out.size())
            out[g].push_back (at + ":" + e.what);
    }
    return out;
}

// ---- step speed: 8.6.1 written out (not engine::tickPeriodCycles) ----------------------------------------------------------

std::uint32_t expectedPeriod (int rate, int clockChoice, int mult, double freeHz, double bpm, int syncChoice)
{
    const double clock = clockChoice == 1 ? 1022727.0 : 985248.0;
    const double frame = clockChoice == 1 ? 17095.0 : 19656.0;
    const int perBeat[4] = { 6, 12, 24, 48 };
    double c = 0.0;
    if (rate == 0)
        c = frame / mult;
    else if (rate == 1)
        c = clock / (freeHz * mult);
    else
        c = clock * 60.0 / (bpm * perBeat[syncChoice] * mult);
    return static_cast<std::uint32_t> (std::max (256.0, std::floor (c + 0.5)));
}

std::string oneDecimal (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%.1f", v);
    return buf;
}

bool contains (const std::string& s, const std::string& part) { return s.find (part) != std::string::npos; }

/** The register values the engine wrote, as the voice's chip holds them (Authentic: integers). */
void checkChipEqualsColumn (const vs::bside::chip::Chip& chip, const model::TimelineColumn& col, int step, const char* program)
{
    INFO (program << ", step " << step);
    for (int n = 0; n < 3; ++n)
    {
        const auto r = [&] (int reg) { return static_cast<unsigned> (chip.registerValue (static_cast<std::uint8_t> (7 * n + reg))); };
        INFO ("oscillator " << n + 1);
        CHECK ((r (0) | (r (1) << 8)) == static_cast<unsigned> (col.regs.freq[n]));
        CHECK ((r (2) | ((r (3) & 15u) << 8)) == static_cast<unsigned> (col.regs.pw[n]));
        CHECK (r (4) == col.regs.ctrl[n]);
        CHECK (r (5) == col.regs.ad[n]);
        CHECK (r (6) == col.regs.sr[n]);
    }
    CHECK (((chip.registerValue (0x15) & 7u) | (static_cast<unsigned> (chip.registerValue (0x16)) << 3)) == static_cast<unsigned> (col.regs.cutoff));
    CHECK (chip.registerValue (0x17) == col.regs.resRoute);
    CHECK (chip.registerValue (0x18) == col.regs.modeVol);
}

/** The voice of the lower part that plays the held note (the first active one). */
const bs::NoteVoice* heldVoice (const bs::BSideProcessor& proc)
{
    const auto& part = proc.getLowerPart();
    for (int i = 0; i < bs::Part::kVoices; ++i)
        if (part.getVoice (i).active && part.getVoice (i).engine.isRunning())
            return &part.getVoice (i);
    return nullptr;
}

void renderBlock (bs::BSideProcessor& proc, int samples, const juce::MidiBuffer& midi)
{
    juce::AudioBuffer<float> buffer (2, samples);
    buffer.clear();
    juce::MidiBuffer m (midi);
    proc.processBlock (buffer, m);
}

void renderSilence (bs::BSideProcessor& proc, double seconds)
{
    const int blocks = static_cast<int> (seconds * 48000.0 / 256.0) + 1;
    for (int i = 0; i < blocks; ++i)
        renderBlock (proc, 256, {});
}
} // namespace

// ---- the timeline: the engine's golden scenarios through the run seam --------------------------------------------------------

TEST_CASE ("Table timeline: every golden engine scenario replayed through run equals its golden write trace step by step", "[bside-ui][table][timeline]")
{
    // Catches a wrong order of the run, a missing enterIdle (the restart and firstwave scenarios start idle), a wrong period, a
    // note-off in the wrong step or a sink that drops or reorders writes. The idle writes are compared as group 0.
    const auto all = goldens();
    REQUIRE (all.size() == (9 + 9 + 6) * 3);
    model::TableTimelineModel timeline;
    for (const auto& g : all)
    {
        INFO (g.name << " mult " << g.mult);
        const std::uint64_t period = kFrame / g.mult;
        std::size_t i = 0;
        const bool idle = g.events[0].kind == GoldenEvent::Kind::idle;
        if (idle)
            ++i;
        const auto& on = g.events[i];
        REQUIRE (on.kind == GoldenEvent::Kind::noteOn);
        // the first note: its note-off (if any) and the event after it end the window
        std::uint64_t windowEnd = g.endCycle + 1;
        std::uint32_t offTick = 0;
        bool hasOff = false;
        if (i + 1 < g.events.size() && g.events[i + 1].kind == GoldenEvent::Kind::noteOff)
        {
            hasOff = true;
            offTick = static_cast<std::uint32_t> ((g.events[i + 1].cycle - on.cycle) / period + 1); // ticks run before it
            if (i + 2 < g.events.size())
                windowEnd = g.events[i + 2].cycle;
        }
        const int steps = static_cast<int> ((windowEnd - on.cycle + period - 1) / period);

        model::TimelineRun run;
        run.period = static_cast<std::uint32_t> (period);
        run.noteOffTick = hasOff ? offTick : static_cast<std::uint32_t> (steps + 1);
        run.policy = on.policy;
        run.clockHz = kClock50;
        run.authentic = true; // the golden traces are Authentic
        run.idleFirst = idle;
        run.ticks = static_cast<std::uint32_t> (steps);
        timeline.run (compile (g.table), g.host, run);
        REQUIRE_FALSE (timeline.overflowed());

        const auto file = readGoldenFile (std::string (BS_UI_GOLDEN_DIR) + "/../../golden/" + g.name + "_m" + std::to_string (g.mult) + ".bstrace");
        REQUIRE_FALSE (file.empty());
        const std::uint64_t modelNoteOn = idle ? period : 0; // the run's note-on is one period after its idle event
        const std::uint64_t none = ~std::uint64_t { 0 };
        const std::uint64_t goldenOff = hasOff ? g.events[i + 1].cycle : none;
        const std::uint64_t modelOff = hasOff ? modelNoteOn + (offTick - 1) * period + (period - period / 2) : none;
        const auto expected = bySteps (file, on.cycle, period, windowEnd, steps, goldenOff);
        const auto got = bySteps (entriesOf (timeline), modelNoteOn, period, modelNoteOn + (windowEnd - on.cycle), steps, modelOff);
        for (std::size_t s = 0; s < expected.size(); ++s)
        {
            INFO ((s == 0 ? std::string ("idle writes") : "step " + std::to_string (s - 1)));
            CHECK (got[s] == expected[s]);
        }
    }
}

TEST_CASE ("Table timeline: the window rule", "[bside-ui][table][timeline]")
{
    // ticks = clamp (round (2 s / step), 32, 256), noteOffTick = floor (0.75 x ticks): worked out by hand from 9.9.4.4
    struct Case { std::uint32_t period, clock, ticks, off; };
    const Case cases[] = {
        { 19656, 985248, 100, 75 },  // 50 per second: 2 s / 19.950 ms = 100.25
        { 17095, 1022727, 120, 90 }, // 60 per second: 119.65
        { 41052, 985248, 48, 36 },   // 12 per beat at 120 bpm: 48.0
        { 98525, 985248, 32, 24 },   // 10 per second: 20, clamped up to 32
        { 256, 985248, 256, 192 },   // the fastest step: 7697, clamped down to 256
        { 7698, 985248, 256, 192 },  // 255.98
        { 15394, 985248, 128, 96 },  // 128.0
        { 26628, 985248, 74, 55 },   // free rate 37 per second: 74.0 steps, 0.75 x 74 = 55.5 -> 55 (floor, not ceil)
    };
    for (const auto& c : cases)
    {
        INFO ("period " << c.period << " clock " << c.clock);
        const auto w = model::timelineWindow (c.period, c.clock);
        CHECK (w.ticks == c.ticks);
        CHECK (w.noteOffTick == c.off);
    }
    // the model runs exactly the window it is given, the key released after noteOffTick steps
    model::TableTimelineModel m;
    model::TimelineRun r;
    r.period = 19656;
    r.clockHz = 985248;
    r.ticks = 100;
    r.noteOffTick = 75;
    m.run (compile (bst::kArpeggio), defaultHost(), r);
    CHECK (m.numTicksRun() == 100);
    CHECK ((m.column (74).regs.ctrl[0] & 1) == 1);
    CHECK ((m.column (75).regs.ctrl[0] & 1) == 0); // the first released step shows the gate off
}

TEST_CASE ("Table page: the run uses the window rule, the host inputs at rest, idle first and the part's tick period", "[bside-ui][table][timeline]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    loadProgram (rig, "Major Steps"); // Follow tempo, 12 per beat
    for (int rate : { 0, 1, 2 })
    {
        rig.set ("lower.tick.rate", static_cast<float> (rate));
        rig.set ("lower.tick.mult", 2.0f);
        rig.set ("lower.macro.cutoff_offset", 20.0f);
        rig.tick();
        auto& page = tablePage (rig, 0);
        INFO ("rate " << rate);
        REQUIRE (page.hasTable());
        const auto params = bs::ui::PartParamReader (rig.editor->getMirror(), 0).read();
        const auto host = eng::hostInputsAtRest (params, 60, 1.0);
        const auto& got = page.lastHost();
        for (int n = 0; n < 3; ++n)
        {
            CHECK (std::memcmp (&got.osc[n].semitones, &host.osc[n].semitones, sizeof (double)) == 0);
            CHECK (got.osc[n].enabled == host.osc[n].enabled);
            CHECK (got.osc[n].waveBits == host.osc[n].waveBits);
            CHECK (std::memcmp (&got.osc[n].pulseWidth, &host.osc[n].pulseWidth, sizeof (float)) == 0);
            CHECK (got.osc[n].attackDecay == host.osc[n].attackDecay);
            CHECK (got.osc[n].sustainRelease == host.osc[n].sustainRelease);
        }
        CHECK (std::memcmp (&got.filter.cutoff, &host.filter.cutoff, sizeof (float)) == 0);
        CHECK (std::memcmp (&got.macro.cutoffOffset, &host.macro.cutoffOffset, sizeof (float)) == 0);
        CHECK (page.lastRun().idleFirst);
        for (const auto& [choice, policy] : { std::pair { 0, eng::RestartPolicy::clean }, std::pair { 1, eng::RestartPolicy::precondition },
                                             std::pair { 2, eng::RestartPolicy::authentic } })
        {
            rig.set ("lower.restart.policy", static_cast<float> (choice));
            rig.tick();
            page.refreshNow();
            CHECK (page.lastRun().policy == policy); // as Part::policy
        }
        rig.set ("lower.restart.policy", 0.0f);
        rig.tick();
        page.refreshNow();
        const std::uint32_t P = expectedPeriod (rate, 0, 2, static_cast<double> (params.tickFreeHz),
                                                static_cast<double> (rig.proc.getUiFeed().hostBpm.load()), params.tickSync);
        CHECK (page.lastRun().period == P);
        const auto w = model::timelineWindow (P, 985248);
        CHECK (page.lastRun().ticks == w.ticks);
        CHECK (page.lastRun().noteOffTick == w.noteOffTick);
        CHECK (page.timelineModel().numTicksRun() == static_cast<int> (w.ticks));
    }
}

// ---- the timeline against the processor's own voice -------------------------------------------------------------------------

TEST_CASE ("Table timeline: the columns equal the registers of the processor's voice for four factory programs", "[bside-ui][table][timeline]")
{
    // The processor's voice (Part, its own hostFor, tick period, policy and chip) plays note 60 at velocity 127, the key released
    // after noteOffTick steps; after every block its chip's registers must equal the column of the step that ran last (Authentic
    // resolution, so the registers hold the engine's values). Catches a wrong host mapping, velocity, period, policy or offset in
    // the page's run. A fresh voice has not been idle: its tick 0 writes the restart state the timeline's idle writes made, so the
    // registers agree from step 0 on.
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    // the fifth case: a table with a phase restart and firstwave, played under Authentic (no restart section: step 0's control and
    // envelope differ from Clean's); Clean and Precondition write the same registers (Clean's clear is not a register: the golden
    // replay checks its marker), so their mapping is checked on the page's run (the policy check above)
    const std::string restartTable = "bside-table 1\n[restart]\nmode phase\nlead 3\nfirstwave noise\nad 11\nsr 22\n[wave1]\n"
                                     "    adsr 1 2 c 4, wave pulse+gate =A4\n    wave tri+gate =40 ticks 6\n    wave saw+ring+gate -24\n    end\n";
    for (const char* name : { "Major Steps", "Short Kick", "Slow Pulse Pad", "Band Sweep", "restart under Authentic" })
    {
        EditorRig rig;
        if (juce::String (name) == "restart under Authentic")
        {
            REQUIRE (rig.proc.getPresets().setTable (0, linesOf (restartTable)).isEmpty());
            rig.set ("lower.osc1.wave", 3.0f);
            rig.set ("lower.restart.policy", 2.0f);
        }
        else
            loadProgram (rig, name);
        rig.set ("lower.chip.resolution", 1.0f);  // Authentic: integer registers
        rig.set ("lower.macro.pw_offset", 5.0f);  // non-zero offsets: a run that forgets them disagrees
        rig.set ("lower.macro.cutoff_offset", -10.0f);
        rig.set ("lower.vel.cutoff", 0.6f);       // the velocity reaches the cutoff: a run with another velocity disagrees
        rig.set ("lower.filter.key_follow", 50.0f);
        rig.set ("key.mode", 0.0f);
        renderSilence (rig.proc, 0.2);
        rig.tick();
        auto& page = tablePage (rig, 0);
        REQUIRE (page.hasTable());
        const auto& m = page.timelineModel();
        const int ticks = m.numTicksRun();
        const auto off = static_cast<std::uint64_t> (m.noteOffTick());

        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (127)), 0);
        renderBlock (rig.proc, 16, on);
        const auto* v = heldVoice (rig.proc);
        REQUIRE (v != nullptr);
        bool released = false;
        std::uint64_t releasedAt = 0;
        int compared = 0, releasedCompared = 0;
        for (int guard = 0; guard < 200000; ++guard)
        {
            if (! v->engine.isRunning())
                break; // the voice went idle after its release (the timeline's run goes on to the window's end)
            const std::uint64_t ran = v->engine.tickIndex(); // ticks run so far
            if (ran >= static_cast<std::uint64_t> (ticks))
                break;
            if (! released && ran == off)
            {
                juce::MidiBuffer offMsg;
                offMsg.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                renderBlock (rig.proc, 16, offMsg);
                released = true;
                releasedAt = ran;
                continue;
            }
            if (ran >= 1 && ! (released && ran == releasedAt)) // between the note-off and the next step the state is mixed
            {
                checkChipEqualsColumn (v->chain.chip(), m.column (static_cast<int> (ran - 1)), static_cast<int> (ran - 1), name);
                ++compared;
                releasedCompared += released ? 1 : 0;
            }
            renderBlock (rig.proc, 16, {});
        }
        CHECK (released);
        CHECK (compared > static_cast<int> (off)); // several blocks per held step, every held step
        CHECK (releasedCompared > 0);              // and the steps after the release while the voice runs
    }
}

// ---- the long comparison (taken over from the step's review): 224 runs against the processor's voice -----------------------

namespace
{
struct Config
{
    const char* name;
    int rate, clock, mult;
    float freeHz;
    int sync;
    int resolution; // 0 Smooth, 1 Authentic
    int policy;
    float pwOffset, cutoffOffset, sweepDepth, keyFollow, velCutoff;
};

/** Returns the number of mismatching register comparisons; prints the first few. */
int compareWithVoiceAllRegisters (EditorRig& rig, const std::string& label, std::string& firstMismatch, int& compared)
{
    // let every smoothed value settle
    for (int i = 0; i < 40; ++i)
        renderBlock (rig.proc, 256, {});
    rig.tick();
    auto& page = tablePage (rig, 0);
    if (! page.hasTable())
    {
        firstMismatch = "no table";
        return 1;
    }
    const auto& m = page.timelineModel();
    const int ticks = m.numTicksRun();
    const auto off = static_cast<std::uint64_t> (m.noteOffTick());
    const bool authentic = page.lastRun().authentic;
    const double stepSamples = static_cast<double> (m.period()) / static_cast<double> (m.clockHz()) * 48000.0;
    const int block = std::clamp (static_cast<int> (stepSamples / 3.0), 1, 64);

    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (127)), 0);
    renderBlock (rig.proc, block, on);
    const auto* v = heldVoice (rig.proc);
    if (v == nullptr)
    {
        firstMismatch = "no voice";
        return 1;
    }
    bool released = false;
    std::uint64_t releasedAt = 0;
    int bad = 0;
    compared = 0;
    for (int guard = 0; guard < 400000; ++guard)
    {
        if (! v->engine.isRunning())
            break;
        const std::uint64_t ran = v->engine.tickIndex();
        if (ran >= static_cast<std::uint64_t> (ticks))
            break;
        if (! released && ran == off)
        {
            juce::MidiBuffer offMsg;
            offMsg.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            renderBlock (rig.proc, block, offMsg);
            released = true;
            releasedAt = ran;
            continue;
        }
        if (! released && ran > off)
        {
            firstMismatch = "a block ran over the note-off step";
            return bad + 1;
        }
        if (ran >= 1 && ! (released && ran == releasedAt))
        {
            const int k = static_cast<int> (ran - 1);
            const auto& col = m.column (k);
            const auto& chip = v->chain.chip();
            char buf[256];
            const auto note = [&] (const char* what, double got, double want) {
                if (got < want || got > want)
                {
                    ++bad;
                    if (firstMismatch.empty())
                    {
                        std::snprintf (buf, sizeof buf, "%s: step %d (off %d) %s voice %.4f picture %.4f", label.c_str(), k, static_cast<int> (off),
                                       what, got, want);
                        firstMismatch = buf;
                    }
                }
            };
            for (int n = 0; n < 3; ++n)
            {
                const auto r = [&] (int reg) { return static_cast<unsigned> (chip.registerValue (static_cast<std::uint8_t> (7 * n + reg))); };
                if (authentic)
                {
                    note ("freq", static_cast<double> (r (0) | (r (1) << 8)), col.regs.freq[n]);
                    note ("pw", static_cast<double> (r (2) | ((r (3) & 15u) << 8)), col.regs.pw[n]);
                }
                else
                {
                    note ("increment", static_cast<double> (chip.increment (n)), static_cast<double> (std::llround (col.regs.freq[n] * 4294967296.0)));
                    note ("pwSmooth", static_cast<double> (chip.pulseWidthSmooth (n)), static_cast<double> (static_cast<float> (col.regs.pw[n])));
                }
                note ("ctrl", r (4), col.regs.ctrl[n]);
                note ("ad", r (5), col.regs.ad[n]);
                note ("sr", r (6), col.regs.sr[n]);
            }
            if (authentic)
            {
                note ("cutoff", static_cast<double> ((chip.registerValue (0x15) & 7u) | (static_cast<unsigned> (chip.registerValue (0x16)) << 3)), col.regs.cutoff);
                note ("resRoute", chip.registerValue (0x17), col.regs.resRoute);
                note ("modeVol", chip.registerValue (0x18), col.regs.modeVol);
            }
            ++compared;
        }
        renderBlock (rig.proc, block, {});
    }
    return bad;
}

void applyConfig (EditorRig& rig, const Config& c)
{
    rig.set ("key.mode", 0.0f);
    rig.set ("lower.tick.rate", static_cast<float> (c.rate));
    rig.set ("chip.clock", static_cast<float> (c.clock));
    rig.set ("lower.tick.mult", static_cast<float> (c.mult));
    rig.set ("lower.tick.free_hz", c.freeHz);
    rig.set ("lower.tick.sync", static_cast<float> (c.sync));
    rig.set ("lower.chip.resolution", static_cast<float> (c.resolution));
    rig.set ("lower.restart.policy", static_cast<float> (c.policy));
    rig.set ("lower.macro.pw_offset", c.pwOffset);
    rig.set ("lower.macro.cutoff_offset", c.cutoffOffset);
    rig.set ("lower.macro.sweep_depth", c.sweepDepth);
    rig.set ("lower.filter.key_follow", c.keyFollow);
    rig.set ("lower.vel.cutoff", c.velCutoff);
    rig.set ("arp.tempo", 133.0f);
}

const Config kConfigs[] = {
    { "fixed50 auth clean", 0, 0, 1, 50.0f, 2, 1, 0, 7.0f, -15.0f, 150.0f, 40.0f, 0.7f },
    { "fixed60 x3 auth precond", 0, 1, 3, 50.0f, 2, 1, 1, -12.0f, 22.0f, 60.0f, 0.0f, 0.0f },
    { "free10 auth authentic", 1, 0, 1, 10.0f, 2, 1, 2, 0.0f, 0.0f, 100.0f, 80.0f, 0.3f },
    { "free400 x8 auth clean", 1, 1, 8, 400.0f, 2, 1, 0, 3.0f, 5.0f, 200.0f, 10.0f, 0.5f },
    { "tempo48 x2 auth", 2, 0, 2, 50.0f, 3, 1, 0, -3.0f, -40.0f, 100.0f, 0.0f, 1.0f },
    { "tempo6 smooth", 2, 1, 1, 50.0f, 0, 0, 1, 9.0f, 30.0f, 120.0f, 50.0f, 0.2f },
    { "fixed50 smooth authentic", 0, 0, 1, 50.0f, 2, 0, 2, -20.0f, -5.0f, 0.0f, 0.0f, 0.0f },
    { "free37 x5 smooth", 1, 0, 5, 37.0f, 2, 0, 0, 1.5f, 12.5f, 175.0f, 25.0f, 0.9f },
};

const char* kHandTables[][2] = {
    { "nested repeats", R"(bside-table 1
[wave1]
    wave pulse+gate +0
outer:
    pitch +3
inner:
    pitch +7
    repeat inner 2
    pitch +12
    repeat outer 3
    pitch -5 ticks 3
    jump outer
release:
    gate off ticks 2
    pitch -12
    end
[pulse1]
    set 1000
    sweep +40 x20
    pingpong 300 3000 77
)" },
    { "jump into release, burst", R"(bside-table 1
[wave1]
    wave saw+gate +0 ticks 0
    pitch +1 ticks 0
    pitch +2 ticks 0
    pitch +3 ticks 0
    pitch +4
    jump release
    pitch +9
release:
    pitch -7 ticks 4
    wave tri =C5 ticks 2
    gate on
    gate off ticks 3
    end
[filter]
    cutoff 300, res 3, mode bp, route 12, volume 11
    sweep +37 x30
    res 15, mode hp ticks 5
release:
    cutoff 2000
    sweep -100 x10
    end
)" },
    { "restart firstwave absolute", R"(bside-table 1
[restart]
mode phase
lead 3
gateoff 2
firstwave noise
ad 11
sr 22
[wave1]
    adsr 1 2 c 4, wave pulse+gate =A4
    wave tri+gate =40 ticks 6
    wave tri+sync+gate +12
    pitch ~ ticks 3
    wave saw+ring+gate -24
    end
[wave2]
    wave pulse+gate +7.25
    end
[wave3]
[pulse2]
    set 50%
)" },
    { "table that ends", R"(bside-table 1
[wave1]
    wave pulse+gate +0 ticks 3
    wave pulse +0
    end
[pulse1]
    set 4095
    sweep -500 x20
    end
)" },
    { "pulse only, osc2 off by host", R"(bside-table 1
[pulse2]
    set 100
    pingpong 100 4000 300
[pulse1]
    set 200
)" },
    { "relative near the top", R"(bside-table 1
[wave1]
    wave noise+gate +50 ticks 2
    wave pulse+gate +47 ticks 2
    wave pulse+gate +60
    end
)" },
};
} // namespace

TEST_CASE ("Table timeline: the columns equal the voice's registers for 22 factory and 6 hand-written tables in 8 step speed, resolution and policy settings", "[bside-ui][table][timeline][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const char* programs[] = { "Moving Pulse", "Synced Climb", "Glass Ring", "Closing Door", "Major Steps", "Short Kick", "Dry Snare", "Tick Hat",
                               "Band Sweep", "Narrow Band Lead", "Scoop Pulse", "Filtered Chord", "Fifth Stab", "Swept Snare", "Shimmer Cymbal",
                               "Slow Pulse Pad", "Mixed Wave Pad", "Wind Gust", "Data Chatter", "Low Blast", "Ring Sync Lead", "Rubber Bass" };
    int totalBad = 0, runs = 0;
    std::vector<std::string> mismatches;
    const auto one = [&] (const std::string& label, const std::function<void (EditorRig&)>& load) {
        for (const auto& c : kConfigs)
        {
            EditorRig rig;
            load (rig);
            applyConfig (rig, c);
            rig.set ("lower.osc1.wave", static_cast<float> (bs::kOscWavePulse)); // keep Pulse so the host-driven osc sounds
            std::string first;
            int compared = 0;
            const int bad = compareWithVoiceAllRegisters (rig, label + " / " + c.name, first, compared);
            ++runs;
            if (bad > 0)
            {
                totalBad += bad;
                mismatches.push_back (first + " (" + std::to_string (bad) + " of " + std::to_string (compared) + ")");
            }
        }
    };
    for (const char* p : programs)
        one (p, [p] (EditorRig& rig) {
            const int slot = slotOf (rig.proc, p);
            REQUIRE (slot >= 0);
            REQUIRE (rig.proc.getPresets().selectProgram (slot));
            rig.tick();
        });
    for (const auto& t : kHandTables)
    {
        compile (t[1]);
        const std::string text = t[1];
        one (t[0], [text] (EditorRig& rig) { REQUIRE (rig.proc.getPresets().setTable (0, linesOf (text)).isEmpty()); });
    }
    for (const auto& s : mismatches)
        UNSCOPED_INFO (s);
    WARN ("runs " << runs << ", mismatching comparisons " << totalBad << ", runs with a mismatch " << mismatches.size());
    CHECK (totalBad == 0);
}

// ---- step speed ------------------------------------------------------------------------------------------------------------

TEST_CASE ("Step speed: the figures equal 8.6.1 for every mode, clock, multiplier, sync and three tempos", "[bside-ui][table][stepspeed]")
{
    for (int rate = 0; rate < 3; ++rate)
        for (int clock = 0; clock < 2; ++clock)
            for (int mult = 1; mult <= 8; ++mult)
                for (int sync = 0; sync < 4; ++sync)
                    for (double bpm : { 60.0, 128.0, 174.5 })
                        for (double freeHz : { 10.0, 30.0, 400.0 })
                        {
                            model::StepSpeed s;
                            s.rate = rate;
                            s.clockChoice = clock;
                            s.mult = mult;
                            s.sync = sync;
                            s.bpm = bpm;
                            s.freeHz = freeHz;
                            const auto f = model::stepSpeedFigures (s);
                            const auto P = expectedPeriod (rate, clock, mult, freeHz, bpm, sync);
                            INFO ("rate " << rate << " clock " << clock << " mult " << mult << " sync " << sync << " bpm " << bpm << " free " << freeHz);
                            REQUIRE (f.periodCycles == P);
                            const double clockHz = clock == 1 ? 1022727.0 : 985248.0;
                            const std::string perSecond = oneDecimal (clockHz / P), ms = oneDecimal (1000.0 * P / clockHz);
                            const auto sentence = model::stepSpeedSentence (s);
                            const auto play = model::stepSpeedPlayLine (s);
                            const auto browser = model::stepSpeedBrowserLine (s);
                            if (rate == 2)
                            {
                                CHECK (contains (sentence, perSecond + " steps a second."));
                                CHECK (contains (play, "(" + perSecond + " per second at "));
                                CHECK_FALSE (contains (browser, "per second")); // a stored program has no tempo
                            }
                            else
                            {
                                CHECK (contains (sentence, perSecond + (rate == 0 ? " times a second (" : " a second (") + ms + " ms each"));
                                CHECK (contains (play, perSecond + " per second (" + ms + " ms)"));
                                CHECK (contains (browser, perSecond + " per second"));
                                CHECK_FALSE (contains (browser, "ms"));
                            }
                            CHECK (contains (sentence, "x" + std::to_string (mult)) == (mult > 1));
                        }
}

TEST_CASE ("Step speed: the sentences, the Play line and the Browser line in words", "[bside-ui][table][stepspeed]")
{
    // written from 9.9.8 and 9.9.3.5 (the figures worked out by hand: 985248 / 19656 = 50.12, 985248 / 32842 = 30.00,
    // 985248 x 60 / (128 x 12) = 38486.25 -> 38486 cycles, 25.60 per second)
    model::StepSpeed fixed;
    CHECK (model::stepSpeedSentence (fixed)
           == "Fixed rate: the table steps 50.1 times a second (20.0 ms each), as on the original machines. It does not follow your song's tempo.");
    CHECK (model::stepSpeedPlayLine (fixed) == "Fixed rate, 50.1 per second (20.0 ms)");
    CHECK (model::stepSpeedBrowserLine (fixed) == "Fixed rate, 50.1 per second");

    model::StepSpeed free;
    free.rate = 1;
    free.freeHz = 30.0;
    CHECK (model::stepSpeedSentence (free) == "Free rate: you choose the steps per second. Now 30.0 a second (33.3 ms each). It does not follow your song's tempo.");
    CHECK (model::stepSpeedPlayLine (free) == "Free rate, 30.0 per second (33.3 ms)");
    CHECK (model::stepSpeedBrowserLine (free) == "Free rate, 30.0 per second");

    model::StepSpeed tempo;
    tempo.rate = 2;
    tempo.sync = 1;
    tempo.bpm = 128.0;
    tempo.hostPlaying = true;
    CHECK (model::stepSpeedSentence (tempo) == "Follow tempo: the steps follow your song's tempo. 12 per beat at 128 bpm (from the host) = 25.6 steps a second. Each note starts "
              "its own steps: play on the beat to line them up.");
    CHECK (model::stepSpeedPlayLine (tempo) == "Follow tempo, 12 per beat (25.6 per second at 128 bpm)");
    CHECK (model::stepSpeedBrowserLine (tempo) == "Follow tempo, 12 per beat");
    tempo.hostPlaying = false;
    tempo.bpm = 120.0;
    CHECK (model::stepSpeedSentence (tempo) == "Follow tempo: the steps follow your song's tempo. 12 per beat at 120 bpm (Tempo when stopped) = 24.0 steps a second. Each note "
              "starts its own steps: play on the beat to line them up.");
    tempo.bpm = 97.5;
    CHECK (contains (model::stepSpeedSentence (tempo), "at 97.5 bpm"));

    // the 60 per second clock with the multiplier: 17095 / 2 = 8547.5 -> 8548 cycles: 119.6 per second, 8.4 ms
    model::StepSpeed sixty;
    sixty.clockChoice = 1;
    sixty.mult = 2;
    CHECK (model::stepSpeedSentence (sixty)
           == "Fixed rate: the table steps 119.6 times a second (8.4 ms each, with the x2 multiplier), as on the original machines. It does not follow your song's tempo.");
    CHECK (model::stepSpeedPlayLine (sixty) == "Fixed rate x2, 119.6 per second (8.4 ms)");
    CHECK (model::stepSpeedBrowserLine (sixty) == "Fixed rate x2, 119.6 per second");
    tempo.mult = 3;
    tempo.bpm = 128.0;
    CHECK (model::stepSpeedBrowserLine (tempo) == "Follow tempo x3, 12 per beat");

    for (auto s : { fixed, free, tempo })
    {
        s.hasTable = false;
        CHECK (model::stepSpeedSentence (s) == "This sound has no table.");
        CHECK (model::stepSpeedPlayLine (s) == "No table");
        CHECK (model::stepSpeedBrowserLine (s) == "No table");
    }
    // no "tick" in anything a musician reads
    for (const auto& s : { model::stepSpeedSentence (fixed), model::stepSpeedSentence (free), model::stepSpeedSentence (tempo) })
        CHECK_FALSE (contains (s, "tick"));
    CHECK (model::kStepSpeedClockHz[0] == bs::Part::kClockHz[0]);
    CHECK (model::kStepSpeedClockHz[1] == bs::Part::kClockHz[1]);
}

TEST_CASE ("Step speed: the cycles between the per-step writes on the voice's chip equal the period of the sentence's figures", "[bside-ui][table][stepspeed]")
{
    // How the writes are observed (9.9.10, "to confirm in E5"): a table whose pulse lane writes a new width at every step (a long
    // sweep), Authentic resolution, the processor rendered in blocks of 4 samples. In the one block in which the voice's chip shows
    // a new pulse width, the step that wrote it ran at the voice engine's cycle nextTickCycle - tickPeriod; that cycle must lie
    // inside the block (the chip's cycle after the block minus at most one block of cycles), and the cycles between two such
    // writes must equal P of the figures the page shows. Known tempo: arp.tempo 128 with the host stopped.
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const std::string table = "bside-table 1\n[pulse1]\n    set 100\n    sweep +10 x255\n";
    struct Mode { int rate; float freeHz; int sync; int mult; };
    for (const Mode mode : { Mode { 0, 50.0f, 1, 1 }, Mode { 1, 30.0f, 1, 1 }, Mode { 2, 50.0f, 1, 1 }, Mode { 2, 50.0f, 3, 2 }, Mode { 0, 50.0f, 1, 3 } })
    {
        EditorRig rig;
        rig.set ("arp.tempo", 128.0f);
        rig.set ("lower.osc1.wave", 3.0f);
        rig.set ("lower.chip.resolution", 1.0f);
        rig.set ("lower.tick.rate", static_cast<float> (mode.rate));
        rig.set ("lower.tick.free_hz", mode.freeHz);
        rig.set ("lower.tick.sync", static_cast<float> (mode.sync));
        rig.set ("lower.tick.mult", static_cast<float> (mode.mult));
        REQUIRE (rig.proc.getPresets().setTable (0, linesOf (table)).isEmpty());
        renderSilence (rig.proc, 0.1);
        rig.tick();
        auto& page = tablePage (rig, 0);
        const auto figures = model::stepSpeedFigures (page.stepSpeed());
        INFO ("rate " << mode.rate << " sync " << mode.sync << " mult " << mode.mult << ": P " << figures.periodCycles);
        CHECK (contains (page.getSpeedSentence().getText().toStdString(), oneDecimal (figures.stepsPerSecond)));

        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (127)), 0);
        renderBlock (rig.proc, 4, on);
        unsigned lastPw = 0xffffu;
        std::vector<std::uint64_t> writeCycles;
        std::uint64_t before = 0;
        for (int guard = 0; guard < 400000 && writeCycles.size() < 12; ++guard)
        {
            const auto* v = heldVoice (rig.proc);
            REQUIRE (v != nullptr);
            const auto& chip = v->chain.chip();
            const unsigned pw = chip.registerValue (2) | ((chip.registerValue (3) & 15u) << 8);
            if (pw != lastPw)
            {
                const std::uint64_t written = v->engine.nextTickCycle() - v->engine.tickPeriod();
                CHECK (written <= chip.cycle());
                CHECK (written >= before); // inside the block just rendered
                writeCycles.push_back (written);
                lastPw = pw;
            }
            before = chip.cycle();
            renderBlock (rig.proc, 4, {});
        }
        REQUIRE (writeCycles.size() == 12);
        for (std::size_t i = 2; i < writeCycles.size(); ++i)
            CHECK (writeCycles[i] - writeCycles[i - 1] == figures.periodCycles);
    }
}

// ---- the page: tempo, beats, dimming, follow -------------------------------------------------------------------------------

TEST_CASE ("Table page: beat lines at the tempo the part uses, solid for Follow tempo, the sentence's tempo source", "[bside-ui][table][timeline]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    loadProgram (rig, "Major Steps"); // Follow tempo, 12 per beat
    auto& feed = rig.proc.getUiFeed();
    feed.hostPlaying.store (true);
    feed.hostBpm.store (120.0f); // 985248 x 60 / (120 x 12) = 41052 cycles exactly: beat j on step 12 j
    auto& page = tablePage (rig, 0);
    const auto& view = page.getTimeline();
    CHECK (view.beatsSolid());
    CHECK (contains (page.getSpeedSentence().getText().toStdString(), "at 120 bpm (from the host)"));
    REQUIRE (view.numColumns() == 48);
    REQUIRE (view.numBeatLines() == 5); // steps 0, 12, 24, 36, 48
    for (int j = 0; j < view.numBeatLines(); ++j)
        CHECK (std::fabs (view.beatLineX (j) - view.columnX (12 * j)) < 0.01f);

    // the host's tempo changes: a new run, the beats move with it
    const int runs = page.runsMade();
    feed.hostBpm.store (90.0f);
    rig.tick();
    CHECK (page.runsMade() == runs + 1);
    CHECK (contains (page.getSpeedSentence().getText().toStdString(), "at 90 bpm (from the host)"));
    // at 90 bpm and 12 per beat a beat is 12 steps still (P follows the tempo), over a longer window: 2 s / (0.667 s / 12) = 36 steps
    CHECK (view.numColumns() == 36);
    CHECK (std::fabs (view.beatLineX (1) - view.columnX (12)) < 0.05f);

    // Fixed rate: dashed lines at the tempo's beats, which no longer fall on whole steps (90 bpm: 0.6667 s = 33.42 steps of 19.95 ms)
    feed.hostPlaying.store (false);
    rig.set ("lower.tick.rate", 0.0f);
    rig.set ("arp.tempo", 90.0f);
    rig.render();
    rig.tick();
    page.refreshNow();
    CHECK_FALSE (view.beatsSolid());
    const double stepS = 19656.0 / 985248.0;
    CHECK (std::fabs (view.beatLineX (1) - (view.columnX (0) + static_cast<float> ((60.0 / 90.0) / stepS) * view.columnWidth())) < 0.05f);

    // no runs while nothing changes
    const int settled = page.runsMade();
    for (int i = 0; i < 5; ++i)
        rig.tick();
    CHECK (page.runsMade() == settled);
}

TEST_CASE ("Table page: dimming by mode and by table", "[bside-ui][table][dimming]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    loadProgram (rig, "Slow Saw Pad"); // no table
    {
        auto& page = tablePage (rig, 0);
        REQUIRE_FALSE (page.hasTable());
        // 9.9.3.3, 9.9.8: every tick.* is inactive while the part has no table, whatever the mode
        for (int rate : { 0, 1, 2 })
        {
            rig.set ("lower.tick.rate", static_cast<float> (rate));
            rig.tick();
            INFO ("no table, rate " << rate);
            CHECK (page.getRate().isInactive());
            CHECK (page.getSync().isInactive());
            CHECK (page.getFreeHz().isInactive());
            CHECK (page.getMult().isInactive());
        }
        CHECK_FALSE (page.getClock().isInactive());
        CHECK_FALSE (page.getPwOffset().isInactive());
        CHECK_FALSE (page.getCutoffOffset().isInactive());
        CHECK_FALSE (page.getRestart().isInactive());
        CHECK (page.getSweepDepth().isInactive());
        CHECK (page.getSpeedSentence().getText() == "This sound has no table.");
        CHECK (page.getTimeline().getSummary() == "This sound has no table.");
    }
    loadProgram (rig, "Major Steps");
    auto& page = tablePage (rig, 0);
    REQUIRE (page.hasTable());
    const struct { int rate; bool syncInactive, freeInactive; } modes[] = { { 0, true, true }, { 1, true, false }, { 2, false, true } };
    for (const auto& m : modes)
    {
        rig.set ("lower.tick.rate", static_cast<float> (m.rate));
        rig.tick();
        INFO ("rate " << m.rate);
        CHECK_FALSE (page.getRate().isInactive());
        CHECK (page.getSync().isInactive() == m.syncInactive);
        CHECK (page.getFreeHz().isInactive() == m.freeInactive);
        CHECK_FALSE (page.getMult().isInactive());
        CHECK_FALSE (page.getClock().isInactive());
        CHECK (page.getSweepDepth().isInactive()); // no sweep or ping-pong in this table
    }
    // a table with a sweep (filter) or a ping-pong (pulse): the sweep depth is active
    loadProgram (rig, "Band Sweep");
    tablePage (rig, 0);
    CHECK_FALSE (page.getSweepDepth().isInactive());
    REQUIRE (rig.proc.getPresets().setTable (0, linesOf ("bside-table 1\n[pulse2]\n    pingpong 100 900 20\n")).isEmpty());
    rig.tick();
    CHECK_FALSE (page.getSweepDepth().isInactive());
    REQUIRE (rig.proc.getPresets().setTable (0, linesOf ("bside-table 1\n[pulse2]\n    set 100\n")).isEmpty());
    rig.tick();
    CHECK (page.getSweepDepth().isInactive());
}

TEST_CASE ("Table page: follows setTable, program and tone loads and a session restore; the note-start sentence", "[bside-ui][table][follow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = tablePage (rig, 0);
    CHECK_FALSE (page.hasTable());
    // setTable
    REQUIRE (rig.proc.getPresets().setTable (0, linesOf (bst::kArpeggio)).isEmpty());
    rig.tick();
    CHECK (page.hasTable());
    CHECK (page.getTimeline().getSummary().startsWith ("Osc 1: +0 +4 +7 repeating"));
    CHECK (page.getTimeline().getSummary().contains ("released at step 75"));
    // a program
    loadProgram (rig, "Open Major Steps");
    CHECK (page.getTimeline().getSummary().startsWith ("Osc 1: +0 +5 +9 repeating"));
    // a tone into Upper does not touch Lower; the Upper page sees it
    REQUIRE (rig.proc.getPresets().applyToneFromSlot (slotOf (rig.proc, "Band Sweep"), 0, 1).isEmpty());
    rig.tick();
    auto& upper = tablePage (rig, 1);
    CHECK (upper.hasTable());
    CHECK (upper.getTimeline().getSummary().contains ("Filter: cutoff set by the table"));
    showPage (rig, 2, 0);
    page.refreshNow();
    CHECK (page.getTimeline().getSummary().startsWith ("Osc 1: +0 +5 +9 repeating"));
    // a session restore
    juce::MemoryBlock state;
    rig.proc.getStateInformation (state);
    loadProgram (rig, "Slow Saw Pad");
    CHECK_FALSE (page.hasTable());
    rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    rig.tick();
    page.refreshNow();
    CHECK (page.hasTable());
    CHECK (page.getTimeline().getSummary().startsWith ("Osc 1: +0 +5 +9 repeating"));
    // the note start's sentence follows restart.policy
    rig.set ("lower.restart.policy", 1.0f);
    rig.tick();
    CHECK (page.getRestartSentence().getText().startsWith ("Precondition:"));
    rig.set ("lower.restart.policy", 2.0f);
    rig.tick();
    CHECK (page.getRestartSentence().getText().startsWith ("Authentic:"));
    // a hidden page does not run; it catches up when shown
    showPage (rig, 0, 0);
    const int runs = page.runsMade();
    rig.set ("lower.tick.mult", 4.0f);
    rig.tick();
    CHECK (page.runsMade() == runs);
    showPage (rig, 2, 0);
    CHECK (page.runsMade() == runs + 1);
    CHECK (page.stepSpeed().mult == 4);
}

TEST_CASE ("Table timeline: absolute pitches, the accessibility summary and its role", "[bside-ui][table][timeline]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    loadProgram (rig, "Short Kick");
    auto& page = tablePage (rig, 0);
    const auto& m = page.timelineModel();
    // the kick's pitches are absolute (=C7, =55, ...): the first steps show note names, and moving the key would not move them
    CHECK (m.column (0).absolutePitch[0]);
    CHECK (std::lround (m.column (0).semitones[0]) == 96); // C7
    CHECK (std::lround (m.column (1).semitones[0]) == 55);
    CHECK (page.getTimeline().getSummary().startsWith ("Osc 1: C7 G3 G2 C2"));
    loadProgram (rig, "Major Steps");
    page.refreshNow();
    CHECK_FALSE (page.timelineModel().column (3).absolutePitch[0]);
    const auto handler = const_cast<bs::ui::TableTimelineView&> (page.getTimeline()).createAccessibilityHandler();
    REQUIRE (handler != nullptr);
    CHECK (handler->getRole() == juce::AccessibilityRole::image);
    CHECK (handler->getTitle().isNotEmpty());
    CHECK (page.getTimeline().getDescription() == page.getTimeline().getSummary());
    bool onThis = true, onChildren = true;
    page.getTimeline().getInterceptsMouseClicks (onThis, onChildren);
    CHECK_FALSE (onThis);
    CHECK_FALSE (page.getTimeline().getWantsKeyboardFocus());
}

TEST_CASE ("Table page: the timeline and the sentences allocate nothing while painting, with a table", "[bside-ui][table][paint]")
{
    // The editor-wide walk (PaintAllocationTests) sees the default sound, which has no table; this paints the timeline with
    // blocks, labels, beats (solid and dashed), the pulse width strip and the cutoff line.
#if VS_SEQ_COUNT_ALLOCATIONS
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    vs::itest::NullGraphicsContext context;
    juce::Graphics g (context);
    for (const char* name : { "Major Steps", "Short Kick", "Band Sweep", "Slow Pulse Pad" })
        for (int rate : { 0, 2 })
        {
            loadProgram (rig, name);
            rig.set ("lower.tick.rate", static_cast<float> (rate));
            rig.tick();
            auto& page = tablePage (rig, 0);
            REQUIRE (page.hasTable());
            auto& view = const_cast<bs::ui::TableTimelineView&> (page.getTimeline());
            auto& sentence = const_cast<bs::ui::SentenceView&> (page.getSpeedSentence());
            view.paint (g);
            sentence.paint (g); // warm-up
            int counts[3];
            for (int& n : counts) // as PaintAllocationTests: three counted paints after the warm-up
            {
                vs::seq::test::AllocationCounter counter;
                view.paint (g);
                sentence.paint (g);
                n = counter.count();
            }
            INFO (name << ", rate " << rate << ": " << counts[0] << " " << counts[1] << " " << counts[2]);
            CHECK (counts[1] == 0);
            CHECK (counts[2] == 0);
        }
#else
    SKIP ("allocation counting is not available in this build");
#endif
}

TEST_CASE ("Table page: the tempo follows arp.tempo in the mirror while the host does not play", "[bside-ui][table][stepspeed]")
{
    // no audio runs here (no processBlock after the change): the feed still holds the old tempo, the page must not wait for it
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    loadProgram (rig, "Major Steps");
    auto& page = tablePage (rig, 0);
    rig.set ("arp.tempo", 90.0f);
    rig.tick();
    CHECK (contains (page.getSpeedSentence().getText().toStdString(), "at 90 bpm (Tempo when stopped)"));
    CHECK (std::lround (page.stepSpeed().bpm) == 90);
    // while the host plays with a tempo and a position, the host's tempo (the feed), as the part
    auto& feed = rig.proc.getUiFeed();
    feed.hostPlaying.store (true);
    feed.hostBpm.store (140.0f);
    rig.tick();
    CHECK (contains (page.getSpeedSentence().getText().toStdString(), "at 140 bpm (from the host)"));
}

TEST_CASE ("Table timeline: a relative pitch clamped at the top is not an absolute pitch; the release line at the note-off's time", "[bside-ui][table][timeline]")
{
    model::TableTimelineModel m;
    model::TimelineRun r;
    r.period = 19656;
    r.clockHz = 985248;
    r.ticks = 32;
    r.noteOffTick = 24;
    for (bool authentic : { true, false })
    {
        r.authentic = authentic;
        m.run (compile ("bside-table 1\n[wave1]\n    wave noise+gate +50 ticks 2\n    wave pulse+gate +70 ticks 2\n    wave pulse+gate =C3\n"
                        "    pitch +12\n    end\n"),
               defaultHost(), r);
        INFO ("authentic " << authentic);
        CHECK_FALSE (m.column (0).absolutePitch[0]); // +50 on note 60: clamped at the top in Authentic, still relative
        CHECK_FALSE (m.column (2).absolutePitch[0]); // +70
        CHECK (m.column (4).absolutePitch[0]);       // =C3
        CHECK_FALSE (m.column (5).absolutePitch[0]); // +12
    }
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    loadProgram (rig, "Major Steps");
    auto& page = tablePage (rig, 0);
    const auto& view = page.getTimeline();
    const int off = static_cast<int> (page.timelineModel().noteOffTick());
    CHECK (std::fabs (view.releaseX() - (view.columnX (off) - 0.5f * view.columnWidth())) < 0.01f);
}

TEST_CASE ("Table timeline: a display run at 256 steps, timed", "[.bench]")
{
    // The budget of 9.9.9 (5 ms per timeline run): the three engine runs of one display run at the longest window (256 steps),
    // for the busiest factory table. Reported, not asserted (timing is no gate).
    model::TableTimelineModel m;
    model::TimelineRun r;
    r.period = 256;
    r.clockHz = 985248;
    r.ticks = 256;
    r.noteOffTick = 192;
    const auto program = compile (bst::kPulseLead);
    std::vector<double> ms;
    for (int i = 0; i < 50; ++i)
    {
        const auto t0 = std::chrono::steady_clock::now();
        m.run (program, defaultHost(), r);
        ms.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
    }
    std::sort (ms.begin(), ms.end());
    WARN ("timeline run, 256 steps: median " << ms[ms.size() / 2] << " ms, max " << ms.back() << " ms");
}

TEST_CASE ("Table page shots: a factory arpeggio in the three step speeds, a drum, a sound without a table", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    EditorRig rig;
    const auto shoot = [&] (const juce::String& name, int part, int scale) {
        rig.editor->setSizePercent (scale);
        tablePage (rig, part);
        rig.tick();
        const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
        const auto file = out.getChildFile ("e5_" + name + "_" + juce::String (scale) + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        REQUIRE (stream.openedOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
    };
    loadProgram (rig, "Major Steps");
    shoot ("arp_tempo", 0, 100);
    rig.set ("lower.tick.rate", 0.0f);
    shoot ("arp_fixed", 0, 100);
    shoot ("arp_fixed", 0, 75);
    shoot ("arp_fixed", 0, 200);
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.free_hz", 30.0f);
    shoot ("arp_free", 0, 100);
    shoot ("arp_free_upper", 1, 100);
    loadProgram (rig, "Short Kick");
    shoot ("drum", 0, 100);
    loadProgram (rig, "Kick And Snare");
    shoot ("drums_upper", 1, 100);
    loadProgram (rig, "Band Sweep");
    shoot ("sweep", 0, 100);
    loadProgram (rig, "Slow Pulse Pad");
    shoot ("pad", 0, 100);
    loadProgram (rig, "Slow Saw Pad");
    shoot ("no_table", 0, 100);
}
