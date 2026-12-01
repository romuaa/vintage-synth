// The table summary behind the "Set by table" marks (docs/architecture.md 9.9.7): program::tableMarks over every command of the
// table language (8.6.3), with loops, release sections, unreached rows and empty lanes; the mapping to controls row by row; the
// caption source (the first value the display run writes); and every factory program as a no-crash, bounded-work check. The last
// cases wire the summary to the controls of the pages.
//
// The expected marks are written from 9.9.7's mapping table, not from the code.

#include <catch2/catch_test_macros.hpp>

#include "bside/PluginProcessor.h"
#include "bside/program/TableMarks.h"
#include "bside/program/TableReader.h"
#include "bside/ui/models/TableTimelineModel.h"

#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace prg = vs::bside::program;
namespace model = bs::ui::model;
namespace eng = vs::bside::engine;

namespace
{
prg::Program compile (const std::string& body)
{
    const auto r = std::make_unique<prg::ReadResult> (prg::readTable ("bside-table 1\n" + body));
    INFO (body << "\n" << r->message());
    REQUIRE (r->ok);
    return r->program;
}

/** The marked controls as "suffix:caption" strings (caption w = written value, a = adsr, n = note pitch, x = no effect). */
std::set<std::string> marked (const prg::Program& p)
{
    prg::MarkedControl out[prg::kMaxMarkedControls + 4];
    const int n = prg::markedControls (prg::tableMarks (p), out, prg::kMaxMarkedControls + 4);
    REQUIRE (n <= prg::kMaxMarkedControls);
    std::set<std::string> s;
    for (int i = 0; i < n; ++i)
    {
        const char c = out[i].caption == prg::MarkCaption::writtenValue ? 'w'
                       : out[i].caption == prg::MarkCaption::adsr       ? 'a'
                       : out[i].caption == prg::MarkCaption::notePitch  ? 'n'
                                                                        : 'x';
        s.insert (std::string (out[i].suffix) + ":" + c);
    }
    return s;
}

using Set = std::set<std::string>;
} // namespace

TEST_CASE ("Table marks: each row of the mapping table marks exactly its controls with its caption", "[bside-ui][table][marks]")
{
    struct Row
    {
        const char* body;
        Set expected;
    };
    const Row rows[] = {
        // wave lane N: `wave` -> waveform, sync, ring (a relative pitch adds to coarse and fine: no mark)
        { "[wave2]\n    wave saw+gate +7\n", { "osc2.wave:w", "osc2.sync:w", "osc2.ring:w" } },
        { "[wave1]\n    wave pulse+gate\n", { "osc1.wave:w", "osc1.sync:w", "osc1.ring:w" } },
        // `wave` with an absolute pitch -> also coarse and fine, with the note name
        { "[wave3]\n    wave tri+gate =C5\n", { "osc3.wave:w", "osc3.sync:w", "osc3.ring:w", "osc3.coarse:n", "osc3.fine:n" } },
        // `pitch` absolute -> coarse and fine only; relative -> nothing; unchanged (~) -> nothing
        { "[wave1]\n    pitch =61\n", { "osc1.coarse:n", "osc1.fine:n" } },
        { "[wave1]\n    pitch +12\n", {} },
        { "[wave1]\n    pitch -0.15\n", {} },
        // `adsr` -> the four envelope controls
        { "[wave2]\n    adsr 0 9 a 9\n", { "osc2.attack:a", "osc2.decay:a", "osc2.sustain:a", "osc2.release:a" } },
        // `gate on` / `gate off` and flow commands mark nothing
        { "[wave1]\n    gate on\n    gate off\nl:\n    gate on\n    repeat l 2\n    jump l\n", {} },
        { "[wave1]\n    end\n", {} },
        // pulse lane N: set, sweep, pingpong -> pulse width
        { "[pulse1]\n    set 2048\n", { "osc1.pw:w" } },
        { "[pulse2]\n    set 50%\n", { "osc2.pw:w" } },
        { "[pulse3]\n    sweep +10 x8\n", { "osc3.pw:w" } },
        { "[pulse2]\n    pingpong 100 900 20\n", { "osc2.pw:w" } },
        // filter lane: cutoff or sweep -> cutoff; a `cutoff` command -> key follow and velocity to cutoff may have no effect (F25; the
        // display run decides, cutoffStart); a sweep alone starts from the control: they act
        { "[filter]\n    cutoff 600\n", { "filter.cutoff:w", "filter.key_follow:x", "vel.cutoff:x" } },
        { "[filter]\n    sweep -96 x16\n", { "filter.cutoff:w" } },
        // res, mode, route, volume
        { "[filter]\n    res 12\n", { "filter.resonance:w" } },
        { "[filter]\n    mode bp+hp\n", { "filter.mode:w" } },
        { "[filter]\n    mode off\n", { "filter.mode:w" } },
        { "[filter]\n    route 13\n", { "osc1.filter:w", "osc2.filter:w", "osc3.filter:w" } },
        { "[filter]\n    route none\n", { "osc1.filter:w", "osc2.filter:w", "osc3.filter:w" } },
        { "[filter]\n    volume 9\n", { "chip.volume:w" } },
    };
    for (const auto& r : rows)
    {
        INFO (r.body);
        CHECK (marked (compile (r.body)) == r.expected);
    }
}

TEST_CASE ("Table marks: the summary per lane, every command kind", "[bside-ui][table][marks]")
{
    const auto p = compile ("[wave1]\n    wave tri+gate =C4, adsr 0 0 f 0\n"
                            "[wave2]\n    pitch =D3\n"
                            "[pulse1]\n    set 100\n    sweep +4 x3\n    pingpong 100 200 4\n"
                            "[filter]\n    cutoff 10, res 1, mode lp, route 1, volume 15\n    sweep +1 x2\n");
    const auto t = prg::tableMarks (p);
    const auto& w1 = t.lanes[prg::Wave1];
    CHECK ((w1.wave && w1.adsr && w1.absolutePitch));
    const auto& w2 = t.lanes[prg::Wave2];
    CHECK ((! w2.wave && ! w2.adsr && w2.absolutePitch));
    const auto& w3 = t.lanes[prg::Wave3];
    CHECK ((! w3.wave && ! w3.adsr && ! w3.absolutePitch));
    const auto& p1 = t.lanes[prg::Pulse1];
    CHECK ((p1.pulseSet && p1.pulseSweep && p1.pulsePingPong));
    CHECK_FALSE ((t.lanes[prg::Pulse2].pulseSet || t.lanes[prg::Pulse3].pulseSet));
    const auto& f = t.lanes[prg::Filter];
    CHECK ((f.cutoff && f.cutoffSweep && f.res && f.mode && f.route && f.volume));
    CHECK (prg::hasSweep (t));
    CHECK (prg::hasRoute (t));
    // nothing leaks into another lane's fields
    CHECK_FALSE ((w1.pulseSet || w1.cutoff || w1.res || f.wave || f.adsr || f.pulseSet || p1.cutoff || p1.wave));
}

TEST_CASE ("Table marks: firstwave, the restart section, an empty table and empty lanes mark nothing", "[bside-ui][table][marks]")
{
    CHECK (marked (prg::emptyProgram()).empty());
    const auto t0 = prg::tableMarks (prg::emptyProgram());
    CHECK_FALSE (prg::hasSweep (t0));
    CHECK_FALSE (prg::hasRoute (t0));
    CHECK (t0.rowsScanned == 0);
    // the restart section, with firstwave and its envelope values: no mark (firstwave writes control only until tick 1, 8.6.2)
    CHECK (marked (compile ("[restart]\nmode classic\nlead 2\nad 09\nsr 0a\nfirstwave tri+saw\n")).empty());
    CHECK (marked (compile ("[restart]\nmode phase\nfirstwave noise\n[wave1]\n    gate on\n")).empty());
    // empty lanes beside a used one: only the used lane marks
    CHECK (marked (compile ("[pulse3]\n    set 1\n")) == Set { "osc3.pw:w" });
}

TEST_CASE ("Table marks: rows after an end, rows only a release reaches, loops and repeats all count (a static scan)", "[bside-ui][table][marks]")
{
    // unreached: after `end` (no label leads there)
    CHECK (marked (compile ("[wave1]\n    end\n    adsr 1 2 3 4\n")) == Set { "osc1.attack:a", "osc1.decay:a", "osc1.sustain:a", "osc1.release:a" });
    // only the release section writes the cutoff (the static list; the display run then drops the "no effect" marks: set later)
    CHECK (marked (compile ("[filter]\nloop:\n    res 3\n    jump loop\nrelease:\n    cutoff 100\n    end\n"))
           == Set { "filter.resonance:w", "filter.cutoff:w", "filter.key_follow:x", "vel.cutoff:x" });
    // inside a loop and a repeat
    CHECK (marked (compile ("[wave3]\ntop:\n    wave noise+gate =C8\n    repeat top 3\n    pitch +1\n    jump top\n"))
           == Set { "osc3.wave:w", "osc3.sync:w", "osc3.ring:w", "osc3.coarse:n", "osc3.fine:n" });
    // a row far down a long lane (64 rows)
    std::string body = "[pulse2]\n";
    for (int i = 0; i < 63; ++i)
        body += "    end\n";
    body += "    set 7\n";
    const auto p = compile (body);
    CHECK (marked (p) == Set { "osc2.pw:w" });
    CHECK (prg::tableMarks (p).rowsScanned == 64);
}

TEST_CASE ("Table marks: every factory program, no crash and work bounded in rows", "[bside-ui][table][marks]")
{
    // Every table of the 64 factory programs (both tones): the pass looks at each row once, so the work is the number of rows of
    // the lanes (at most kMaxRows), counted, not timed.
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    auto& pm = proc.getPresets();
    REQUIRE (pm.bankSize() == 64);
    int tables = 0;
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        REQUIRE (pm.selectProgram (slot, false));
        for (int part = 0; part < 2; ++part)
        {
            const auto lines = pm.currentTable (part);
            if (lines.empty())
                continue;
            std::string text;
            for (const auto& l : lines)
                text += l + "\n";
            const auto r = std::make_unique<prg::ReadResult> (prg::readTable (text));
            REQUIRE (r->ok);
            const auto t = prg::tableMarks (r->program);
            int rows = 0;
            for (const auto& lane : r->program.lanes)
                rows += lane.numRows;
            CHECK (t.rowsScanned == rows);
            CHECK (t.rowsScanned <= prg::kMaxRows);
            prg::MarkedControl out[prg::kMaxMarkedControls];
            CHECK (prg::markedControls (t, out, prg::kMaxMarkedControls) <= prg::kMaxMarkedControls);
            ++tables;
        }
    }
    CHECK (tables >= 60);
    // a corrupt program (lanes pointing past the storage, a huge command count) gives a result, never a fault
    auto bad = prg::emptyProgram();
    bad.lanes[prg::Filter].firstRow = static_cast<std::uint16_t> (prg::kMaxRows - 2);
    bad.lanes[prg::Filter].numRows = 255;
    bad.rows[prg::kMaxRows - 1].firstCmd = static_cast<std::uint16_t> (prg::kMaxCommands - 1);
    bad.rows[prg::kMaxRows - 1].numCmds = 200;
    const auto t = prg::tableMarks (bad);
    CHECK (t.rowsScanned <= prg::kMaxRows);
    // a capacity smaller than the list is respected
    prg::MarkedControl few[2];
    CHECK (prg::markedControls (prg::tableMarks (compile ("[filter]\n    route 123\n")), few, 2) == 2);
}

TEST_CASE ("Table marks: the caption source is the first value the display run writes, then moves, or set later", "[bside-ui][table][marks]")
{
    model::TableTimelineModel m;
    model::TimelineRun r;
    r.period = 19656;
    r.clockHz = 985248;
    r.authentic = true;
    r.ticks = 32;
    r.noteOffTick = 24;
    eng::HostInputs host;
    host.osc[0].enabled = true;
    host.osc[0].waveBits = 0x40;
    host.osc[0].semitones = 60.0;
    host.filter.cutoff = 1024.0f;
    host.macro.cutoffOffset = 10.0f;

    // a cutoff written at step 0 and then swept: first value 600 + the offset 10, then moves
    m.run (compile ("[filter]\n    cutoff 600\n    sweep -10 x4\n    end\n"), host, r);
    auto c = m.captionSource (model::CaptionField::cutoff);
    CHECK (c.state == model::CaptionSource::State::value);
    CHECK (std::lround (c.value) == 610);
    CHECK (c.moves);
    // the controls' own values are not the table's: the routing and resonance it does not write
    CHECK (m.captionSource (model::CaptionField::resonance).state == model::CaptionSource::State::setLater);

    // written only after a wait: step 0 writes the host's 1024 + 10 (not the table's); the table's 300 comes at step 5
    m.run (compile ("[filter]\n    res 0 ticks 5\n    cutoff 300\n    end\n"), host, r);
    c = m.captionSource (model::CaptionField::cutoff);
    CHECK (c.state == model::CaptionSource::State::value);
    CHECK (std::lround (c.value) == 310);
    CHECK_FALSE (c.moves);

    // reached only in the release section: set later by the table
    m.run (compile ("[filter]\nl:\n    res 1\n    jump l\nrelease:\n    cutoff 5\n    end\n"), host, r);
    CHECK (m.captionSource (model::CaptionField::cutoff).state == model::CaptionSource::State::setLater);
    CHECK (std::lround (m.captionSource (model::CaptionField::resonance).value) == 1);

    // a sweep from the host's value: its first step is the table's value (the host's 2048 + 40)
    m.run (compile ("[pulse1]\n    sweep +40 x3\n"), host, r);
    c = m.captionSource (model::CaptionField::pulse1);
    CHECK (c.state == model::CaptionSource::State::value);
    CHECK (std::lround (c.value) == 2088);
    CHECK (c.moves);

    // firstwave owns step 0's control: the wave lane's first `wave` (at step 1) is the caption
    m.run (compile ("[restart]\nmode classic\nfirstwave noise\n[wave1]\n    wave saw+gate\n"), host, r);
    c = m.captionSource (model::CaptionField::control1);
    CHECK (c.state == model::CaptionSource::State::value);
    CHECK (std::lround (c.value) == 32); // saw (the gate is not part of the caption)
    CHECK_FALSE (c.moves);

    // an absolute pitch: the frequency register of the note (C5 = 72) at the run's clock
    m.run (compile ("[wave1]\n    wave pulse+gate =C5\n"), host, r);
    c = m.captionSource (model::CaptionField::frequency1);
    REQUIRE (c.state == model::CaptionSource::State::value);
    CHECK (std::lround (m.noteNumberOf (c.value)) == 72);

    // adsr: attack/decay << 8 | sustain/release
    m.run (compile ("[wave1]\n    adsr 1 2 3 4\n"), host, r);
    CHECK (std::lround (m.captionSource (model::CaptionField::envelope1).value) == 0x1234);
}

TEST_CASE ("Table marks: the caption source counts table writes equal to the control's own value, and sweeps from it", "[bside-ui][table][marks]")
{
    model::TableTimelineModel m;
    model::TimelineRun r;
    r.period = 19656;
    r.clockHz = 985248;
    r.authentic = true;
    r.ticks = 32;
    r.noteOffTick = 24;
    eng::HostInputs h;
    h.osc[0].enabled = true;
    h.osc[0].waveBits = 0x40; // Pulse, the control's own value
    h.osc[0].semitones = 60.0;
    h.filter.resonance = 0;
    h.filter.mode = 1;
    h.filter.routing = 7;
    h.filter.volume = 15;
    // a table alternating between the controls' own values and others: first the own value, then moves
    m.run (compile ("[wave1]\nl:\n    wave pulse+gate +0\n    wave saw+gate +0\n    jump l\n[filter]\nf:\n    res 0, mode lp, route 123, volume 15\n"
                    "    res 8, mode hp, route 1, volume 3\n    jump f\n"),
           h, r);
    for (const auto field : { model::CaptionField::control1, model::CaptionField::resonance, model::CaptionField::mode, model::CaptionField::routing,
                              model::CaptionField::volume })
    {
        INFO ("field " << static_cast<int> (field));
        const auto c = m.captionSource (field);
        CHECK (c.state == model::CaptionSource::State::value);
        CHECK (c.moves);
    }
    CHECK (std::lround (m.captionSource (model::CaptionField::control1).value) == 0x40);
    CHECK (std::lround (m.captionSource (model::CaptionField::resonance).value) == 0);
    CHECK (std::lround (m.captionSource (model::CaptionField::volume).value) == 15);
    // the same values once, at step 0 only: the table's, not "set later"
    m.run (compile ("[filter]\n    res 0, volume 15\n    end\n"), h, r);
    CHECK (m.captionSource (model::CaptionField::resonance).state == model::CaptionSource::State::value);
    CHECK_FALSE (m.captionSource (model::CaptionField::resonance).moves);
    CHECK (m.captionSource (model::CaptionField::volume).state == model::CaptionSource::State::value);

    // a pulse width and a cutoff swept from the controls' own values: the values follow the host, but every write from step 1
    // on is the table's (the whole-register rule). `sweep +0` writes the control's own value: at step 0 that is not told apart
    // from the control (the documented remainder), from step 1 on it is the table's.
    h.osc[0].pulseWidth = 1000.0f;
    h.filter.cutoff = 1024.0f;
    m.run (compile ("[pulse1]\n    sweep +0 x2\n    sweep +25 x4\n    end\n[filter]\n    sweep +0 x2\n    sweep -16 x4\n    end\n"), h, r);
    const auto pw = m.captionSource (model::CaptionField::pulse1);
    CHECK (pw.state == model::CaptionSource::State::value);
    CHECK (std::lround (pw.value) == 1000); // step 1
    CHECK (pw.moves);
    const auto fc = m.captionSource (model::CaptionField::cutoff);
    CHECK (fc.state == model::CaptionSource::State::value);
    CHECK (std::lround (fc.value) == 1024);
    CHECK (fc.moves);
}

// ---- the marks on the pages (9.9.7), through the editor ---------------------------------------------------------------

#include "BSideEditorRig.h"
#include "bside/ui/FilterChipPage.h"
#include "bside/ui/OscillatorsPage.h"
#include "bside/ui/RoutingView.h"
#include "bside/ui/TableMarkSource.h"

#include <sstream>

namespace
{
std::vector<std::string> linesOfText (const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
        out.push_back (line);
    return out;
}

struct PageMark
{
    std::string suffix;
    juce::String caption;
};

/** The marks the editor shows for `part`: every bound control with a mark on the Oscillators and the Filter + Chip page. */
std::vector<PageMark> shownMarks (bs::itest::EditorRig& rig, int part)
{
    std::vector<vs::ui::BoundComponent*> all;
    bs::ui::TableMarkSource::collect (rig.editor->getOscillatorsPage (part), all);
    bs::ui::TableMarkSource::collect (rig.editor->getFilterChipPage (part), all);
    std::vector<PageMark> out;
    const auto prefix = bs::ui::prefixOf (part);
    const auto& st = rig.editor->getOscillatorsPage (part).getServices().marks->update (part);
    for (auto* c : all)
        if (c->hasOverrideMark())
        {
            // the caption the page shows under the control (the entry's), the mark itself on the control
            const auto* e = bs::ui::TableMarkSource::find (st, c->getParamIndex());
            REQUIRE (e != nullptr);
            CHECK (c->getOverrideCaption() == e->spoken);
            out.push_back ({ rig.editor->getMirror().parameter (c->getParamIndex()).paramID.substring (prefix.length()).toStdString(), e->caption });
        }
    return out;
}

void settle (bs::itest::EditorRig& rig)
{
    for (int i = 0; i < 3; ++i)
        rig.tick();
}
} // namespace

TEST_CASE ("Table marks on the pages: every row of the mapping table marks its controls, on both parts, with its caption", "[bside-ui][table][marks][pages]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    struct Row
    {
        const char* body;
        Set expected;
    };
    const Row rows[] = {
        { "[wave2]\n    wave saw+gate +7\n", { "osc2.wave:w", "osc2.sync:w", "osc2.ring:w" } },
        { "[wave3]\n    wave tri+gate =C5\n", { "osc3.wave:w", "osc3.sync:w", "osc3.ring:w", "osc3.coarse:n", "osc3.fine:n" } },
        { "[wave1]\n    pitch =61\n", { "osc1.coarse:n", "osc1.fine:n" } },
        { "[wave1]\n    pitch +12\n", {} },
        { "[wave2]\n    adsr 0 9 a 9\n", { "osc2.attack:a", "osc2.decay:a", "osc2.sustain:a", "osc2.release:a" } },
        { "[wave1]\n    gate on\n    gate off\n", {} },
        { "[pulse1]\n    set 2048\n", { "osc1.pw:w" } },
        { "[pulse3]\n    sweep +10 x8\n", { "osc3.pw:w" } },
        { "[pulse2]\n    pingpong 100 900 20\n", { "osc2.pw:w" } },
        { "[filter]\n    cutoff 600\n", { "filter.cutoff:w", "filter.key_follow:x", "vel.cutoff:x" } },
        { "[filter]\n    sweep -96 x16\n", { "filter.cutoff:m" } },
        { "[filter]\n    cutoff 600\n    sweep -96 x16\n", { "filter.cutoff:w", "filter.key_follow:x", "vel.cutoff:x" } },
        { "[filter]\n    sweep -9 x2\n    cutoff 600\n", { "filter.cutoff:m" } },
        { "[filter]\n    res 1 ticks 3\n    cutoff 600\n", { "filter.cutoff:w", "filter.resonance:w" } },
        { "[filter]\n    res 12\n", { "filter.resonance:w" } },
        { "[filter]\n    mode bp+hp\n", { "filter.mode:w" } },
        { "[filter]\n    route 13\n", { "osc1.filter:w", "osc2.filter:w", "osc3.filter:w" } },
        { "[filter]\n    volume 9\n", { "chip.volume:w" } },
        { "[restart]\nmode classic\nlead 2\nad 09\nsr 0a\nfirstwave tri+saw\n", {} },
    };
    bs::itest::EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        CHECK (shownMarks (rig, part).empty()); // no table: no marks
        for (const auto& r : rows)
        {
            INFO ("part " << part << "\n" << r.body);
            REQUIRE (rig.proc.getPresets().setTable (part, linesOfText (std::string ("bside-table 1\n") + r.body)).isEmpty());
            settle (rig);
            Set got;
            for (const auto& m : shownMarks (rig, part))
            {
                INFO (m.suffix << ": " << m.caption);
                CHECK (m.caption.isNotEmpty());
                char kind = 'w';
                if (m.caption.startsWith ("no effect"))
                    kind = 'x';
                else if (m.caption == "the table moves it from here")
                    kind = 'm';
                else if (m.caption.contains ("fixed pitch"))
                    kind = 'n';
                else if (m.caption.startsWith ("table: attack "))
                    kind = 'a';
                else
                    CHECK ((m.caption.startsWith ("table: ") || m.caption.startsWith ("table from step ") || m.caption == "set later by the table"));
                got.insert (m.suffix + ":" + kind);
            }
            CHECK (got == r.expected);
        }
        // a table replaced: the marks follow; the table gone: they go
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[filter]\n    res 12\n")).isEmpty());
        settle (rig);
        REQUIRE (shownMarks (rig, part).size() == 1);
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[pulse1]\n    set 2048\n")).isEmpty());
        settle (rig);
        const auto after = shownMarks (rig, part);
        REQUIRE (after.size() == 1);
        CHECK (after[0].suffix == "osc1.pw");
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        settle (rig);
        CHECK (shownMarks (rig, part).empty());
    }
}

TEST_CASE ("Table marks on the pages: the caption is the parameter's own text and says when the value moves or comes later", "[bside-ui][table][marks][pages]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[filter]\n    res 12\n    volume 9\n")).isEmpty());
    settle (rig);
    juce::String res, vol;
    for (const auto& m : shownMarks (rig, 0))
    {
        if (m.suffix == "filter.resonance")
            res = m.caption;
        if (m.suffix == "chip.volume")
            vol = m.caption;
    }
    auto& rp = rig.param ("lower.filter.resonance");
    auto& vp = rig.param ("lower.chip.volume");
    CHECK (res == "table: " + rp.getText (rp.convertTo0to1 (12.0f), 0));
    CHECK (vol == "table from step 2: " + vp.getText (vp.convertTo0to1 (9.0f), 0)); // the second row: the control's volume until then
    // the cutoff: the parameter's own text, with the key follow and velocity controls marked "no effect"
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[filter]\n    cutoff 600\n")).isEmpty());
    settle (rig);
    auto& cp = rig.param ("lower.filter.cutoff");
    for (const auto& m : shownMarks (rig, 0))
        if (m.suffix == "filter.cutoff")
            CHECK (m.caption == "table: " + cp.getText (cp.convertTo0to1 (600.0f), 0));
        else
            CHECK (m.caption == "no effect: the table sets the cutoff");
    // an absolute pitch is a note name
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[wave1]\n    pitch =C5\n")).isEmpty());
    settle (rig);
    for (const auto& m : shownMarks (rig, 0))
        CHECK (m.caption == "table: C5, fixed pitch");
    // an arpeggio of fixed pitches moves
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[wave1]\n    pitch =C5\n    pitch =E5\n    pitch =G5\n")).isEmpty());
    settle (rig);
    for (const auto& m : shownMarks (rig, 0))
        CHECK (m.caption.endsWith (", then moves"));
}

TEST_CASE ("Table marks on the pages: one source computes per part and table generation, not per tick or per page", "[bside-ui][table][marks][pages]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[filter]\n    res 12\n")).isEmpty());
    settle (rig);
    auto& source = *rig.editor->getOscillatorsPage (0).getServices().marks;
    const int runs = source.runs();
    for (int i = 0; i < 20; ++i)
        rig.tick();
    CHECK (source.runs() == runs);
    // a control the table does not start a sweep from does not recompute (the cutoff, while the filter lane has no sweep)
    rig.set ("lower.filter.cutoff", 100.0f);
    rig.set ("lower.osc1.coarse", 3.0f);
    settle (rig);
    CHECK (source.runs() == runs);
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[filter]\n    res 13\n")).isEmpty());
    settle (rig);
    CHECK (source.runs() == runs + 1);
    // with sweeps, the controls they start from are run inputs: each of them recomputes once, an unrelated control still does not
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[pulse2]\n    pingpong 100 900 20\n[filter]\n    sweep -10 x8\n")).isEmpty());
    settle (rig);
    float v = 10.0f;
    for (const char* id : { "lower.osc2.pw", "lower.filter.cutoff", "lower.filter.key_follow", "lower.vel.cutoff" })
    {
        INFO (id);
        const int before = source.runs();
        rig.set (id, v);
        v += 0.25f;
        settle (rig);
        CHECK (source.runs() == before + 1);
    }
    const int before = source.runs();
    rig.set ("lower.osc1.pw", 20.0f); // pulse lane 1 does not sweep
    rig.set ("lower.osc1.coarse", 5.0f);
    settle (rig);
    CHECK (source.runs() == before);
}

TEST_CASE ("Table-dependent rules: a route frees the filter's controls, lanes with rows are not grey", "[bside-ui][table][marks][pages]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    for (const char* id : { "lower.osc1.filter", "lower.osc2.filter", "lower.osc3.filter" })
        rig.set (id, 0.0f);
    settle (rig);
    auto& page = rig.editor->getFilterChipPage (0);
    const auto cutoffInactive = [&] {
        std::vector<vs::ui::BoundComponent*> all;
        bs::ui::TableMarkSource::collect (page, all);
        for (auto* c : all)
            if (rig.editor->getMirror().parameter (c->getParamIndex()).paramID == "lower.filter.cutoff")
                return c->isInactive();
        return false;
    };
    CHECK (cutoffInactive());
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[filter]\n    route 1\n")).isEmpty());
    settle (rig);
    CHECK_FALSE (cutoffInactive());
    CHECK (page.getRouting().tableRoutes());
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[filter]\n    res 3\n")).isEmpty());
    settle (rig);
    CHECK (cutoffInactive());
    CHECK_FALSE (page.getRouting().tableRoutes());
    // a wave that is Off but whose lane has rows is not grey
    rig.set ("lower.osc2.wave", 0.0f);
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n")).isEmpty());
    settle (rig);
    CHECK (page.getRouting().lineIsGrey (1));
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[wave2]\n    wave saw+gate\n")).isEmpty());
    settle (rig);
    CHECK_FALSE (page.getRouting().lineIsGrey (1));
}

TEST_CASE ("Table marks on the pages: automating a run input reruns the marks at most once per part per tick, though two pages ask", "[bside-ui][table][marks][pages]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    for (int part = 0; part < 2; ++part)
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[filter]\n    cutoff 600\n")).isEmpty());
    settle (rig);
    auto& source = *rig.editor->getOscillatorsPage (0).getServices().marks;
    for (int r = 0; r < 12; ++r)
    {
        rig.set ("lower.macro.cutoff_offset", (r & 1) != 0 ? -40.0f : 40.0f);
        rig.set ("upper.macro.cutoff_offset", (r & 1) != 0 ? 40.0f : -40.0f);
        const int before = source.runs();
        rig.tick();
        CHECK (source.runs() - before <= 2); // one per part
        CHECK (source.runs() - before >= 1);
    }
    // an input that is not a run input does not rerun
    const int before = source.runs();
    rig.set ("lower.osc1.coarse", 5.0f);
    rig.tick();
    CHECK (source.runs() == before);
}

namespace
{
/** Every visible component below `root` of type T. */
template <class T>
void collectVisible (juce::Component& root, std::vector<T*>& out)
{
    for (auto* child : root.getChildren())
    {
        if (! child->isVisible())
            continue;
        if (auto* t = dynamic_cast<T*> (child))
            out.push_back (t);
        collectVisible (*child, out);
    }
}

/** Bounds of every bound control of the two mark pages of `part`, in editor coordinates. */
std::vector<juce::Rectangle<int>> controlBounds (bs::itest::EditorRig& rig, int part)
{
    std::vector<vs::ui::BoundComponent*> all;
    bs::ui::TableMarkSource::collect (rig.editor->getOscillatorsPage (part), all);
    bs::ui::TableMarkSource::collect (rig.editor->getFilterChipPage (part), all);
    std::vector<juce::Rectangle<int>> out;
    for (auto* c : all)
        out.push_back (c->getBounds().translated (c->getParentComponent()->getX(), c->getParentComponent()->getY()));
    return out;
}

const char* const kEveryLane = "bside-table 1\n[wave1]\n    adsr 0 9 a 9, wave noise+pulse+gate =C#5\n[wave2]\n    wave saw+sync+gate +7\n    wave tri+gate\n"
                               "[wave3]\n    wave tri+saw+pulse+ring+gate =C#5\n    wave tri+gate =D5\n    adsr f f f f\n    adsr 1 1 1 1\n"
                               "[pulse1]\n    sweep +40 x8\n[pulse2]\n    pingpong 100 900 20\n[pulse3]\n    set 2048\n    set 100\n"
                               "[filter]\n    cutoff 2047, res 12, mode lp+bp+hp, route 13, volume 9\n    sweep -4 x60\n    res 1, mode bp, route 2, volume 1\n";
} // namespace

TEST_CASE ("Table marks on the pages: a badge never covers the value, every caption line fits whole, nothing overlaps, a mark moves nothing",
           "[bside-ui][table][marks][pages][layout]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("upper.chip.model", 0.0f);
    for (int part = 0; part < 2; ++part)
    {
        for (int page : { 0, 1 })
        {
            rig.editor->selectPage (page, part);
            settle (rig);
        }
        const auto before = controlBounds (rig, part);
        { const auto err = rig.proc.getPresets().setTable (part, linesOfText (kEveryLane)); INFO (err); REQUIRE (err.isEmpty()); }
        settle (rig);
        CHECK (controlBounds (rig, part) == before); // the lines are reserved: nothing moves

        for (int page : { 0, 1 })
        {
            rig.editor->selectPage (page, part);
            settle (rig);
            juce::Component& root = page == 0 ? static_cast<juce::Component&> (rig.editor->getOscillatorsPage (part))
                                              : static_cast<juce::Component&> (rig.editor->getFilterChipPage (part));
            std::vector<vs::ui::BoundComponent*> bound;
            collectVisible (root, bound);
            int badges = 0, marked = 0;
            for (auto* c : bound)
            {
                if (! c->hasOverrideMark())
                    continue;
                ++marked;
                INFO (c->getComponentID() << " badge '" << c->getDrawnOverrideBadge() << "'");
                if (c->getDrawnOverrideBadge().isEmpty())
                    continue;
                ++badges;
                const auto b = c->getOverrideBadgeArea();
                CHECK (c->getLocalBounds().toFloat().contains (b));
                CHECK (b.getBottom() <= static_cast<float> (vs::ui::metrics::kLabelRow)); // on the label row
                // after the label's text and left of the value text drawn now
                CHECK (b.getX() >= vs::ui::PreparedText::widthOf (c->getLabel(), rig.editor->getTheme().fonts().text));
                if (dynamic_cast<vs::ui::Slider*> (c) != nullptr)
                    CHECK (b.getRight() <= static_cast<float> (c->getWidth()) - vs::ui::PreparedText::widthOf (c->drawnText(), rig.editor->getTheme().fonts().textBold));
            }
            CHECK (marked > 0);
            CHECK (badges > 0);
            std::vector<bs::ui::MarkLine*> lines;
            collectVisible (root, lines);
            CHECK (lines.size() >= (page == 0 ? 12u : 7u));
            for (auto* l : lines)
            {
                INFO (l->getComponentID() << ": " << l->getText());
                CHECK (l->fits());
                // no sibling overlaps the line
                for (auto* sib : l->getParentComponent()->getChildren())
                    if (sib != l && sib->isVisible())
                    {
                        INFO ("sibling " << sib->getComponentID() << " / " << sib->getTitle());
                        CHECK_FALSE (sib->getBounds().intersects (l->getBounds()));
                    }
            }
        }
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        settle (rig);
    }
    // a line too narrow for the long wording shows the short one, whole
    bs::ui::MarkLine line (rig.editor->getContext(), 0, "probe");
    line.setBounds (0, 0, 190, 14);
    line.set ("table: attack 8 s, decay 24 s, sustain 15, release 24 s, then moves", "table: A 8 s, D 24 s, S 15, R 24 s, moves");
    CHECK (line.getText() == "table: A 8 s, D 24 s, S 15, R 24 s, moves");
    CHECK (line.fits());
    line.setBounds (0, 0, 560, 14);
    CHECK (line.getText() == "table: attack 8 s, decay 24 s, sustain 15, release 24 s, then moves");
}

TEST_CASE ("Table marks on the pages: a combined wave with Noise is named from its bits, not shown as Off", "[bside-ui][table][marks][pages][wavename]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const struct { const char* wave; const char* name; } cases[] = {
        { "noise+pulse", "Pulse+Noise" }, // control 0xC1
        { "tri+noise", "Tri+Noise" },     // 0x91
        { "saw+pulse+noise", "Saw+Pulse+Noise" },
        { "tri+saw+pulse+noise", "Tri+Saw+Pulse+Noise" },
        { "noise", "Noise" },             // a choice: the switch's own word
        { "saw+pulse", "Saw+Pulse" },
    };
    for (int part = 0; part < 2; ++part)
        for (const auto& c : cases)
        {
            INFO ("part " << part << ": " << c.wave);
            REQUIRE (rig.proc.getPresets().setTable (part, linesOfText (std::string ("bside-table 1\n[wave2]\n    wave ") + c.wave + "+gate\n")).isEmpty());
            settle (rig);
            juce::String wave;
            for (const auto& m : shownMarks (rig, part))
                if (m.suffix == "osc2.wave")
                    wave = m.caption;
            CHECK (wave == juce::String ("table: ") + c.name);
            CHECK (rig.editor->getOscillatorsPage (part).getStrip (1).waveLine->getText() == juce::String ("table: ") + c.name);
        }
}

// ---- the captions against the processor-independent voice (9.9.7's caption column, review of E8) -------------------------------
// A separate bs::Part gets the editor's parameters for the part and the part's applied table compiled by the reader (not the timeline
// model the marks use); after the note-on it runs to the middle of the step the caption names, and its chip's registers are read.

#include "../integration/PartTestSupport.h"
#include "bside/chip/ChipTypes.h"
#include "bside/params/PartMappings.h"
#include "bside/ui/models/StepSpeedText.h"

#include <map>

namespace
{
namespace chip = vs::bside::chip;

struct VoiceRegs
{
    bool found = false;
    std::uint8_t r[chip::reg::kWritable] {};
    std::uint64_t inc[3] {};
    double pw[3] {};
    double cutoff = 0.0;
};

/** The voice of `part` for `note` at `velocity`, read in the middle of held step `step` (0: right after the note-on); without the
    part's table when `withTable` is false (what the controls alone play). */
VoiceRegs voiceAt (bs::itest::EditorRig& rig, int part, int step, int note = 60, float velocity = 1.0f, bool withTable = true)
{
    bs::ui::PartParamReader reader (rig.editor->getMirror(), part);
    const bs::PartParams params = reader.read();
    const int clock = juce::roundToInt (rig.param ("chip.clock").getValue());
    const auto lines = rig.proc.getPresets().currentTable (part);
    std::string text;
    for (std::size_t i = 0; i < lines.size(); ++i)
        text += (i > 0 ? "\n" : "") + lines[i];
    const auto program = lines.empty() || ! withTable ? vs::bside::program::emptyProgram() : bs_part_test::compile (text);
    bs::ui::model::StepSpeed speed;
    speed.rate = params.tickRate;
    speed.freeHz = static_cast<double> (params.tickFreeHz);
    speed.mult = params.tickMult;
    speed.sync = params.tickSync;
    speed.clockChoice = clock;
    speed.bpm = 120.0;
    const auto figures = bs::ui::model::stepSpeedFigures (speed);
    const double clockHz = static_cast<double> (bs::Part::kClockHz[static_cast<std::size_t> (clock)]);
    const double rate = 48000.0;
    bs_part_test::Rig pr (bs_part_test::HostConfig { rate, 2 }, params, 512, clock);
    pr.part->setProgram (&program);
    pr.part->setTempo (120.0);
    pr.run (4800);
    pr.run (1, { bs_part_test::on (0, note, velocity) }, 1);
    const int wait = static_cast<int> (std::floor ((static_cast<double> (step) + 0.5) * static_cast<double> (figures.periodCycles) / clockHz * rate));
    if (wait > 0)
        pr.run (wait);
    VoiceRegs out;
    for (int i = 0; i < bs::Part::kVoices; ++i)
        if (pr.part->getVoice (i).active)
        {
            const auto& c = pr.part->getVoice (i).chain.chip();
            out.found = true;
            for (int a = 0; a < chip::reg::kWritable; ++a)
                out.r[a] = c.registerValue (static_cast<std::uint8_t> (a));
            const bool authentic = params.chipResolution == 1;
            for (int n = 0; n < 3; ++n)
            {
                out.inc[n] = c.increment (n);
                out.pw[n] = authentic ? static_cast<double> (c.pulseWidth (n)) : static_cast<double> (c.pulseWidthSmooth (n));
            }
            out.cutoff = authentic ? static_cast<double> ((out.r[chip::reg::cutoffLo] & 7) | (out.r[chip::reg::cutoffHi] << 3))
                                   : static_cast<double> (c.cutoffSmooth());
        }
    return out;
}

juce::String plainText (bs::itest::EditorRig& rig, const juce::String& id, double plain)
{
    auto& p = rig.param (id);
    return p.getText (p.convertTo0to1 (static_cast<float> (plain)), 0);
}

/** The value text a caption must show for control `suffix` of `part`, from the voice's registers (written from 9.9.7 and the chip's
    register map, not from the marks' code); "" when there is no expectation. */
juce::String voiceValue (bs::itest::EditorRig& rig, int part, const std::string& suffix, const VoiceRegs& v)
{
    const auto pre = bs::ui::prefixOf (part);
    const juce::String id = pre + juce::String (suffix);
    const bool isOsc = suffix.rfind ("osc", 0) == 0;
    const int n = isOsc ? suffix[3] - '1' : 0;
    const std::string what = isOsc ? suffix.substr (5) : suffix;
    const auto base = static_cast<std::size_t> (n * chip::reg::oscStride);
    const auto ctrl = v.r[base + chip::reg::control];
    if (what == "wave")
    {
        // the wave switch's names; bits no choice has are named from the bits; the test bit (0x08) after them
        const bool test = (ctrl & 0x08) != 0;
        if ((ctrl & 0xf0) == 0 && test)
            return "Test";
        const struct { int bits; const char* name; } choices[] = { { 0x00, "Off" }, { 0x10, "Triangle" }, { 0x20, "Saw" }, { 0x40, "Pulse" },
                                                                  { 0x80, "Noise" }, { 0x30, "Tri+Saw" }, { 0x50, "Tri+Pulse" }, { 0x60, "Saw+Pulse" },
                                                                  { 0x70, "Tri+Saw+Pulse" } };
        juce::String out;
        for (const auto& c : choices)
            if (c.bits == (ctrl & 0xf0))
                out = c.name;
        if (out.isEmpty())
        {
            const char* names[] = { "Tri", "Saw", "Pulse", "Noise" };
            for (int b = 0; b < 4; ++b)
                if ((ctrl & (0x10 << b)) != 0)
                    out << (out.isEmpty() ? "" : "+") << names[b];
        }
        return test ? out + "+Test" : out;
    }
    if (what == "sync")
        return plainText (rig, id, (ctrl & chip::ctrl::sync) != 0 ? 1.0 : 0.0);
    if (what == "ring")
        return plainText (rig, id, (ctrl & chip::ctrl::ring) != 0 ? 1.0 : 0.0);
    if (what == "pw")
        return plainText (rig, id, v.pw[n] * 100.0 / 4095.0);
    if (what == "coarse" || what == "fine")
    {
        const int clockChoice = juce::roundToInt (rig.param ("chip.clock").getValue());
        const double hz = static_cast<double> (v.inc[n]) / 4294967296.0 * static_cast<double> (bs::Part::kClockHz[static_cast<std::size_t> (clockChoice)]) / 16777216.0;
        return bs::ui::TableMarkSource::noteName (static_cast<int> (std::lround (69.0 + 12.0 * std::log2 (hz / 440.0)))) + ", fixed pitch";
    }
    if (what == "attack" || what == "decay" || what == "sustain" || what == "release")
    {
        const int ad = v.r[base + chip::reg::attackDecay], sr = v.r[base + chip::reg::sustainRelease];
        const auto o = pre + "osc" + juce::String (n + 1) + ".";
        return "attack " + plainText (rig, o + "attack", ad >> 4) + ", decay " + plainText (rig, o + "decay", ad & 15) + ", sustain "
               + plainText (rig, o + "sustain", sr >> 4) + ", release " + plainText (rig, o + "release", sr & 15);
    }
    if (what == "filter")
        return ((v.r[chip::reg::resonanceRouting] >> n) & 1) != 0 ? "Filter" : "Direct";
    if (what == "filter.cutoff")
        return rig.param (id).getText (static_cast<float> (v.cutoff / 2047.0), 0);
    if (what == "filter.resonance")
        return plainText (rig, id, v.r[chip::reg::resonanceRouting] >> 4);
    if (what == "filter.mode")
    {
        // the chip's mode bits (low 1, band 2, high 4) as the parameter's choices name them
        const int bits = (v.r[chip::reg::modeVolume] >> 4) & 7;
        static const char* const modes[8] = { "Off", "Low", "Band", "Low+Band", "High", "Low+High", "Band+High", "All" };
        return modes[bits];
    }
    if (what == "chip.volume")
        return plainText (rig, id, v.r[chip::reg::modeVolume] & 15);
    return {};
}

/** Every mark of `part` compared with the voice at the step its caption names; returns the differences (empty: all equal). Each
    marked control with a value is compared on its own, so a wrong value of one row shows as that row's line. */
juce::String compareWithVoice (bs::itest::EditorRig& rig, int part, int note = 60, float velocity = 1.0f, int* compared = nullptr)
{
    juce::String out;
    const auto& st = rig.editor->getOscillatorsPage (part).getServices().marks->update (part);
    const auto prefix = bs::ui::prefixOf (part);
    std::map<int, VoiceRegs> voices;
    for (const auto& e : st.entries)
    {
        if (! e.hasValue)
            continue;
        const auto suffix = rig.editor->getMirror().parameter (e.paramIndex).paramID.substring (prefix.length()).toStdString();
        if (voices.count (e.step) == 0)
            voices[e.step] = voiceAt (rig, part, e.step, note, velocity);
        const auto& v = voices[e.step];
        if (! v.found)
        {
            out << suffix << ": no voice\n";
            continue;
        }
        const auto expected = voiceValue (rig, part, suffix, v);
        if (expected.isEmpty())
            continue;
        if (compared != nullptr)
            ++*compared;
        // 9.9.7: "table: <value>" from the note-on step, "table from step N: <value>" (N from 1) when the table first sets it later;
        // then ", then moves" or, for a fixed pitch, ", then follows the key"
        const juce::String bare = (e.step > 0 ? "table from step " + juce::String (e.step + 1) + ": " : juce::String ("table: ")) + e.valueText;
        if (e.valueText != expected)
            out << suffix << " (step " << e.step << "): caption '" << e.caption << "' voice '" << expected << "'\n";
        else if (! (e.caption == bare || e.caption == bare + ", then moves" || e.caption == bare + ", then follows the key"))
            out << suffix << ": caption '" << e.caption << "' does not show its value '" << e.valueText << "'\n";
        else if (e.moves && ! e.caption.endsWith (", then moves"))
            out << suffix << ": caption '" << e.caption << "' does not say that its value moves\n";
    }
    return out;
}
} // namespace

TEST_CASE ("Table marks against the voice: a sweep's caption follows the control it starts from", "[bside-ui][table][marks][voice][sweep]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        const auto pre = bs::ui::prefixOf (part);
        rig.set (pre + "chip.resolution", 1.0f);
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[pulse1]\n    sweep +40 x8\n[pulse3]\n    pingpong 100 3900 300\n")).isEmpty());
        rig.set (pre + "osc1.pw", 30.0f);
        rig.set (pre + "osc3.pw", 40.0f);
        settle (rig);
        const auto& st = rig.editor->getOscillatorsPage (part).getServices().marks->update (part);
        const auto* pw1 = bs::ui::TableMarkSource::find (st, rig.editor->getMirror().indexOf (pre + "osc1.pw"));
        REQUIRE (pw1 != nullptr);
        const auto before = pw1->caption;
        CHECK (compareWithVoice (rig, part) == juce::String());
        rig.set (pre + "osc1.pw", 70.0f);
        rig.set (pre + "osc3.pw", 10.0f);
        settle (rig);
        const auto* after = bs::ui::TableMarkSource::find (rig.editor->getOscillatorsPage (part).getServices().marks->update (part),
                                                          rig.editor->getMirror().indexOf (pre + "osc1.pw"));
        REQUIRE (after != nullptr);
        CHECK (after->caption != before);
        CHECK (compareWithVoice (rig, part) == juce::String());
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
}

TEST_CASE ("Table marks against the voice: key follow and velocity are marked no effect only while a cutoff command owns the cutoff from the note-on",
           "[bside-ui][table][marks][voice][f25][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    rig.set ("key.mode", 1.0f);
    const auto cutoffOf = [] (const VoiceRegs& v) { return (v.r[chip::reg::cutoffLo] & 7) | (v.r[chip::reg::cutoffHi] << 3); };
    struct Row
    {
        const char* body;
        bool noEffect;    // key follow and velocity marked "no effect"
        const char* cutoffCaption;
        int step;         // a held step to compare the voice at
    };
    const Row rows[] = {
        { "[filter]\n    sweep -10 x8\n", false, "the table moves it from here", 3 },             // a sweep alone starts from the control
        { "[filter]\n    cutoff 1000\n    sweep -10 x8\n", true, nullptr, 3 },                    // the command first: the table's value
        { "[filter]\n    cutoff 1000, res 2\n", true, nullptr, 0 },
        { "[filter]\n    sweep -10 x2\n    cutoff 1000\n", false, "the table moves it from here", 1 }, // the sweep first
        { "[filter]\n    res 1 ticks 3\n    cutoff 1000\n", false, nullptr, 1 },                   // the host cutoff sounds until step 3
        { "[filter]\n    res 3 ticks 2\n    sweep -10 x4\n", false, "the table moves it from here", 3 }, // a sweep from step 2 on
    };
    for (int part = 0; part < 2; ++part)
    {
        const auto pre = bs::ui::prefixOf (part);
        rig.set (pre + "chip.resolution", 1.0f);
        rig.set (pre + "filter.cutoff", 1000.0f);
        rig.set (pre + "filter.key_follow", 100.0f);
        rig.set (pre + "vel.cutoff", 1.0f);
        for (const auto& r : rows)
        {
            INFO ("part " << part << "\n" << r.body);
            REQUIRE (rig.proc.getPresets().setTable (part, linesOfText (std::string ("bside-table 1\n") + r.body)).isEmpty());
            settle (rig);
            std::map<std::string, juce::String> marks;
            for (const auto& m : shownMarks (rig, part))
                marks[m.suffix] = m.caption;
            CHECK ((marks.count ("filter.key_follow") == 1) == r.noEffect);
            CHECK ((marks.count ("vel.cutoff") == 1) == r.noEffect);
            REQUIRE (marks.count ("filter.cutoff") == 1);
            if (r.cutoffCaption != nullptr)
                CHECK (marks["filter.cutoff"] == r.cutoffCaption);
            else
                CHECK ((marks["filter.cutoff"].startsWith ("table: ") || marks["filter.cutoff"].startsWith ("table from step ")));
            // the voice: the cutoff at two notes and two velocities, at a held step
            const int c60 = cutoffOf (voiceAt (rig, part, r.step, 60, 1.0f)), c72 = cutoffOf (voiceAt (rig, part, r.step, 72, 1.0f));
            const int soft = cutoffOf (voiceAt (rig, part, r.step, 60, 0.4f));
            INFO ("voice cutoff: note 60 " << c60 << ", note 72 " << c72 << ", soft " << soft);
            if (r.noEffect)
            {
                CHECK (c60 == c72);
                CHECK (c60 == soft);
            }
            else
            {
                CHECK (c60 != c72);
                CHECK (c60 != soft);
            }
        }
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
    // the factory example: a filter lane that sweeps and has no `cutoff` command
    auto& pm = rig.proc.getPresets();
    int slot = -1;
    for (int i = 0; i < pm.bankSize(); ++i)
        if (pm.programName (i) == "Narrow Band Lead")
            slot = i;
    REQUIRE (slot >= 0);
    REQUIRE (pm.selectProgram (slot));
    settle (rig);
    std::map<std::string, juce::String> marks;
    for (const auto& m : shownMarks (rig, 0))
        marks[m.suffix] = m.caption;
    CHECK (marks["filter.cutoff"] == "the table moves it from here");
    CHECK (marks.count ("filter.key_follow") == 0);
    CHECK (marks.count ("vel.cutoff") == 0);
}

TEST_CASE ("Table marks: hovering a badge or a caption line shows the help ui.table_owned; the control's description has it", "[bside-ui][table][marks][help]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    REQUIRE (rig.proc.getPresets().setTable (0, linesOfText ("bside-table 1\n[pulse1]\n    set 100\n[filter]\n    route 1\n")).isEmpty());
    settle (rig);
    rig.editor->selectPage (0, 0);
    settle (rig);
    const auto* text = rig.editor->getHelpTexts().find ("ui.table_owned");
    REQUIRE (text != nullptr);
    const auto helpText = juce::String::fromUTF8 (text->c_str());
    auto& strip = rig.editor->getOscillatorsPage (0).getStrip (0);
    auto& pw = *strip.pulseWidth;
    REQUIRE (pw.hasOverrideMark());
    CHECK (pw.getDescription().contains (helpText));
    CHECK (pw.getDescription().contains ("(set by the table: "));
    // one plain phrase a screen reader hears: "set by the table: <value>" (the width 100 of 4095 in the parameter's text)
    auto& pwParam = rig.param ("lower.osc1.pw");
    CHECK (pw.getOverrideCaption() == "set by the table: " + pwParam.getText (pwParam.convertTo0to1 (100.0f * 100.0f / 4095.0f), 0));
    CHECK_FALSE (pw.getDescription().contains ("set elsewhere"));
    // the hover area over the badge
    juce::Component* hover = nullptr;
    for (auto* child : pw.getChildren())
        if (child->isVisible() && child->getProperties()[vs::ui::helpIdProperty()].toString() == "ui.table_owned")
            hover = child;
    REQUIRE (hover != nullptr);
    CHECK (hover->getBounds().toFloat() == pw.getOverrideBadgeArea().getSmallestIntegerContainer().toFloat());
    auto& frame = rig.editor->getFrame();
    frame.hoverHelp (hover);
    CHECK (frame.getHelpLine().getText().contains (helpText));
    frame.hoverHelp (nullptr);
    // the caption line under it
    REQUIRE (strip.pwLine->isVisible());
    frame.hoverHelp (strip.pwLine.get());
    CHECK (frame.getHelpLine().getText().contains (helpText));
    // a group's line (the routing) on the other page
    rig.editor->selectPage (1, 0);
    settle (rig);
    auto& routeLine = rig.editor->getFilterChipPage (0).getRouting().getMarkLine();
    REQUIRE (routeLine.isVisible());
    frame.hoverHelp (&routeLine);
    CHECK (frame.getHelpLine().getText().contains (helpText));
}

TEST_CASE ("Table marks: a table alternating a fixed and a relative pitch shows the fixed note and that it then follows the key, in both orders",
           "[bside-ui][table][marks][pitch]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const struct { const char* body; const char* caption; } cases[] = {
        { "[wave1]\nloop:\n    pitch =C5\n    pitch +7\n    jump loop\n", "table: C5, fixed pitch, then follows the key" },
        { "[wave1]\nloop:\n    pitch +7\n    pitch =C5\n    jump loop\n", "table from step 2: C5, fixed pitch, then follows the key" },
        { "[wave1]\n    pitch +7 ticks 4\n    pitch =D5\n", "table from step 5: D5, fixed pitch" }, // fixed from step 4 on: nothing after it
        { "[wave1]\nloop:\n    pitch =C5\n    pitch +7\n    pitch =E5\n    jump loop\n", "table: C5, fixed pitch, then moves" }, // both: moves
    };
    for (int part = 0; part < 2; ++part)
        for (const auto& c : cases)
        {
            INFO ("part " << part << "\n" << c.body);
            REQUIRE (rig.proc.getPresets().setTable (part, linesOfText (std::string ("bside-table 1\n") + c.body)).isEmpty());
            settle (rig);
            const auto marks = shownMarks (rig, part);
            REQUIRE (marks.size() == 2); // coarse and fine
            for (const auto& m : marks)
                CHECK (m.caption == c.caption);
            CHECK (compareWithVoice (rig, part) == juce::String()); // the note at the step the caption names
        }
}

namespace
{
/** One row of 9.9.7's mapping table against the voice, on both parts: each table is applied, every caption with a value is compared
    with the voice at the step it names, and `suffixes` must all be marked with a value. Smooth and Authentic resolution. */
void checkRowAgainstVoice (const std::vector<std::string>& bodies, const std::vector<std::string>& suffixes)
{
    bs::itest::EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        const auto pre = bs::ui::prefixOf (part);
        // values away from the defaults, so a caption that showed the control's own value would differ
        rig.set (pre + "osc1.pw", 30.0f);
        rig.set (pre + "osc2.pw", 65.0f);
        rig.set (pre + "filter.cutoff", 1500.0f);
        rig.set (pre + "macro.pw_offset", 7.0f);
        rig.set (pre + "macro.cutoff_offset", 5.0f);
        for (const float resolution : { 1.0f, 0.0f })
        {
            rig.set (pre + "chip.resolution", resolution);
            for (const auto& body : bodies)
            {
                INFO ("part " << part << ", resolution " << resolution << "\n" << body);
                REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n" + body)).isEmpty());
                settle (rig);
                const auto& st = rig.editor->getOscillatorsPage (part).getServices().marks->update (part);
                for (const auto& s : suffixes)
                {
                    INFO (s);
                    const auto* e = bs::ui::TableMarkSource::find (st, rig.editor->getMirror().indexOf (pre + juce::String (s)));
                    REQUIRE (e != nullptr);
                    CHECK (e->hasValue);
                }
                int compared = 0;
                CHECK (compareWithVoice (rig, part, 60, 1.0f, &compared) == juce::String());
                CHECK (compared >= static_cast<int> (suffixes.size()));
            }
            REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        }
    }
}
} // namespace

TEST_CASE ("Table marks against the voice, row wave: waveform, sync and ring", "[bside-ui][table][marks][voice][row-wave][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[wave1]\n    wave saw+sync+gate\n", "[wave2]\n    wave tri+ring+gate\n", "[wave3]\n    wave noise+pulse+sync+gate\n",
                            "[wave1]\n    wave tri+saw+gate\n    wave pulse+ring+gate\n", "[wave2]\n    wave tri+pulse+gate\n" },
                          { });
    checkRowAgainstVoice ({ "[wave1]\n    wave saw+sync+gate\n" }, { "osc1.wave", "osc1.sync", "osc1.ring" });
    checkRowAgainstVoice ({ "[wave2]\n    wave tri+ring+gate\n" }, { "osc2.wave", "osc2.sync", "osc2.ring" });
}

TEST_CASE ("Table marks against the voice, row adsr: the four envelope values", "[bside-ui][table][marks][voice][row-adsr]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[wave1]\n    adsr 1 9 a 3\n", "[wave3]\n    adsr c 2 5 e\n" }, {});
    checkRowAgainstVoice ({ "[wave2]\n    adsr 1 9 a 3, wave saw+gate\n" }, { "osc2.attack", "osc2.decay", "osc2.sustain", "osc2.release" });
}

TEST_CASE ("Table marks against the voice, row absolute pitch: coarse and fine", "[bside-ui][table][marks][voice][row-pitch]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[wave1]\n    wave pulse+gate =C#5\n", "[wave2]\n    pitch =40\n    pitch =E6\n" }, {});
    checkRowAgainstVoice ({ "[wave3]\n    wave tri+gate =G2\n" }, { "osc3.coarse", "osc3.fine" });
}

TEST_CASE ("Table marks against the voice, row pulse: set, sweep and ping-pong", "[bside-ui][table][marks][voice][row-pulse][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[pulse1]\n    set 1000\n", "[pulse1]\n    sweep +40 x8\n", "[pulse2]\n    pingpong 100 900 20\n", "[pulse3]\n    set 25%\n    set 3000\n" },
                          {});
    checkRowAgainstVoice ({ "[pulse2]\n    set 3100\n" }, { "osc2.pw" });
}

TEST_CASE ("Table marks against the voice, row cutoff", "[bside-ui][table][marks][voice][row-cutoff]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[filter]\n    cutoff 600\n    sweep -10 x8\n", "[filter]\n    res 0 ticks 5\n    cutoff 1900\n" }, {});
    checkRowAgainstVoice ({ "[filter]\n    cutoff 333\n" }, { "filter.cutoff" });
}

TEST_CASE ("Table marks against the voice, row resonance", "[bside-ui][table][marks][voice][row-res]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[filter]\n    res 12\n", "[filter]\n    res 3\n    res 9\n" }, { "filter.resonance" });
}

TEST_CASE ("Table marks against the voice, row mode", "[bside-ui][table][marks][voice][row-mode][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[filter]\n    mode lp\n", "[filter]\n    mode bp\n", "[filter]\n    mode hp\n", "[filter]\n    mode lp+bp\n", "[filter]\n    mode lp+hp\n",
                            "[filter]\n    mode bp+hp\n", "[filter]\n    mode lp+bp+hp\n", "[filter]\n    mode off\n" },
                          { "filter.mode" });
}

TEST_CASE ("Table marks against the voice, row route: the three routings", "[bside-ui][table][marks][voice][row-route]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[filter]\n    route 1\n", "[filter]\n    route 3\n", "[filter]\n    route 12\n", "[filter]\n    route none\n" },
                          { "osc1.filter", "osc2.filter", "osc3.filter" });
}

TEST_CASE ("Table marks against the voice, row volume", "[bside-ui][table][marks][voice][row-volume]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    checkRowAgainstVoice ({ "[filter]\n    volume 9\n", "[filter]\n    volume 2\n" }, { "chip.volume" });
}

TEST_CASE ("Table marks against the voice: every factory program, both parts, every marked control at the step its caption names",
           "[bside-ui][table][marks][voice][factory][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.bankSize() == 64);
    int parts = 0, compared = 0;
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        REQUIRE (pm.selectProgram (slot));
        settle (rig);
        for (int part = 0; part < 2; ++part)
        {
            INFO (pm.programName (slot) << ", part " << part);
            if (pm.currentTable (part).empty())
            {
                CHECK (shownMarks (rig, part).empty());
                continue;
            }
            ++parts;
            CHECK (compareWithVoice (rig, part, 60, 1.0f, &compared) == juce::String());
        }
    }
    CHECK (parts >= 60);
    CHECK (compared > 300);
    WARN ("factory parts with a table: " << parts << ", captions compared with the voice: " << compared);
}

TEST_CASE ("Oscillators: Pulse width and Ring stay active while the table plays a wave with Pulse or Triangle", "[bside-ui][table][marks][inactive]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        const auto pre = bs::ui::prefixOf (part);
        rig.set (pre + "osc1.wave", 2.0f); // Saw: no Pulse, no Triangle
        rig.set (pre + "chip.resolution", 1.0f);
        settle (rig);
        auto& strip = rig.editor->getOscillatorsPage (part).getStrip (0);
        CHECK (strip.pulseWidth->isInactive());
        CHECK (strip.ring->isInactive());
        // the table plays a pulse wave and its pulse lane is empty: the control's width is heard
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[wave1]\n    wave pulse+gate\n")).isEmpty());
        settle (rig);
        CHECK_FALSE (strip.pulseWidth->isInactive());
        CHECK (strip.ring->isInactive());
        rig.set (pre + "osc1.pw", 20.0f);
        settle (rig);
        const auto a = voiceAt (rig, part, 0);
        rig.set (pre + "osc1.pw", 80.0f);
        settle (rig);
        const auto b = voiceAt (rig, part, 0);
        CHECK (a.pw[0] < b.pw[0]); // the voice uses the control's width
        // a combined wave with Pulse counts too
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[wave1]\n    adsr 0 9 a 9, wave noise+pulse+gate =C5\n[pulse1]\n    sweep +40 x8\n")).isEmpty());
        settle (rig);
        CHECK_FALSE (strip.pulseWidth->isInactive());
        // a triangle from the table makes Ring act
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[wave1]\n    wave tri+gate\n")).isEmpty());
        settle (rig);
        CHECK (strip.pulseWidth->isInactive());
        CHECK_FALSE (strip.ring->isInactive());
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        settle (rig);
        CHECK (strip.pulseWidth->isInactive());
    }
}

TEST_CASE ("Table marks: the envelope dots and the filter dot say they are the table's and still move their controls", "[bside-ui][table][marks][handles]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const juce::String said ("set by the table");
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        const auto pre = bs::ui::prefixOf (part);
        auto& env = *rig.editor->getOscillatorsPage (part).getStrip (1).envelope;
        auto& dot = rig.editor->getFilterChipPage (part).getHandle();
        for (int h = 0; h < env.numHandles(); ++h)
            CHECK_FALSE (env.getHandle (h).getDescription().contains (said));
        CHECK_FALSE (dot.getDescription().contains (said));
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[wave2]\n    adsr 1 2 3 4\n[filter]\n    cutoff 600\n")).isEmpty());
        settle (rig);
        for (int h = 0; h < env.numHandles(); ++h)
            CHECK (env.getHandle (h).getDescription().contains (said));
        CHECK (dot.getDescription().contains (said));
        // still a working control: a key on the dot moves the cutoff parameter
        const float before = rig.param (pre + "filter.cutoff").getValue();
        dot.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
        CHECK (rig.param (pre + "filter.cutoff").getValue() > before);
        // a sweep alone: the dot is where it starts, not the table's
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n[filter]\n    sweep -9 x9\n")).isEmpty());
        settle (rig);
        CHECK_FALSE (dot.getDescription().contains (said));
        for (int h = 0; h < env.numHandles(); ++h)
            CHECK_FALSE (env.getHandle (h).getDescription().contains (said));
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        settle (rig);
    }
}

TEST_CASE ("Table marks: a picture whose controls the table sets says so on one line under it", "[bside-ui][table][marks][picture-note]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const juce::String note ("The table changes this while a note plays.");
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        auto& osc = rig.editor->getOscillatorsPage (part);
        auto& filter = rig.editor->getFilterChipPage (part);
        const auto scopeNote = [&] (int n) { return osc.getStrip (n).scopeLine->isVisible() ? osc.getStrip (n).scopeLine->getText() : juce::String(); };
        const auto curveNote = [&] {
            for (auto* c : filter.getChildren())
                for (auto* d : c->getChildren())
                    if (d->getComponentID() == bs::ui::prefixOf (part) + "filter.curve.mark")
                        return d->isVisible() ? static_cast<bs::ui::MarkLine*> (d)->getText() : juce::String();
            return juce::String ("<none>");
        };
        CHECK (scopeNote (0).isEmpty());
        CHECK (curveNote().isEmpty());
        const struct { const char* body; bool s1, s2, curve; } rows[] = {
            { "[wave1]\n    wave saw+gate\n", true, false, false },
            { "[pulse2]\n    set 100\n", false, true, false },
            { "[wave1]\n    adsr 1 2 3 4\n", false, false, false }, // the envelope's caption is its own
            { "[filter]\n    res 3\n", false, false, true },
            { "[filter]\n    mode hp\n", false, false, true },
            { "[filter]\n    sweep -3 x9\n", false, false, true },
            { "[filter]\n    volume 3\n", false, false, false },
        };
        for (const auto& r : rows)
        {
            INFO (r.body);
            REQUIRE (rig.proc.getPresets().setTable (part, linesOfText (std::string ("bside-table 1\n") + r.body)).isEmpty());
            settle (rig);
            CHECK (scopeNote (0) == (r.s1 ? note : juce::String()));
            CHECK (scopeNote (1) == (r.s2 ? note : juce::String()));
            CHECK (curveNote() == (r.curve ? note : juce::String()));
        }
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        settle (rig);
    }
}

// ---- second review of E8: the pitch that then follows the key, "then moves" per field, help per kind of mark, "from step N" ----

namespace
{
/** The mark line with component ID `id` below `root` (null when none). */
bs::ui::MarkLine* findLine (juce::Component& root, const juce::String& id)
{
    for (auto* child : root.getChildren())
    {
        if (child->getComponentID() == id)
            if (auto* found = dynamic_cast<bs::ui::MarkLine*> (child))
                return found;
        if (auto* below = findLine (*child, id))
            return below;
    }
    return nullptr;
}

/** The bound control of `paramId` below `root` (null when none). */
vs::ui::BoundComponent* findControl (bs::itest::EditorRig& rig, juce::Component& root, const juce::String& paramId)
{
    std::vector<vs::ui::BoundComponent*> all;
    bs::ui::TableMarkSource::collect (root, all);
    for (auto* c : all)
        if (rig.editor->getMirror().parameter (c->getParamIndex()).paramID == paramId)
            return c;
    return nullptr;
}

/** The mark entry of control `suffix` ("osc1.wave") of `part`, or null. */
const bs::ui::TableMarkSource::Entry* entryOf (bs::itest::EditorRig& rig, int part, const std::string& suffix)
{
    const auto& st = rig.editor->getOscillatorsPage (part).getServices().marks->update (part);
    return bs::ui::TableMarkSource::find (st, rig.editor->getMirror().indexOf (bs::ui::prefixOf (part) + juce::String (suffix)));
}

void applyTable (bs::itest::EditorRig& rig, int part, const std::string& body)
{
    const auto err = rig.proc.getPresets().setTable (part, linesOfText ("bside-table 1\n" + body));
    INFO (body << "\n" << err);
    REQUIRE (err.isEmpty());
    settle (rig);
}
} // namespace

TEST_CASE ("Table marks: a fixed pitch that a later relative step makes follow the key says so, and the voice follows the key from that step",
           "[bside-ui][table][marks][pitch][follows-key]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    // each relative step lands on the fixed step's frequency at note 60 (the display run's note): only the key tells them apart
    const struct { const char* body; const char* value; int fixedStep, followStep; } cases[] = {
        { "[wave1]\n    wave noise+gate =60\n    wave pulse+gate +0\n", "C4, fixed pitch", 0, 1 },
        { "[wave1]\n    pitch =72\n    pitch +12\n", "C5, fixed pitch", 0, 1 },
        { "[wave1]\n    wave saw+gate =60 ticks 3\n    wave saw+gate +0\n", "C4, fixed pitch", 0, 3 },
    };
    for (int part = 0; part < 2; ++part)
    {
        rig.editor->selectPage (0, part);
        for (const auto& c : cases)
        {
            INFO ("part " << part << "\n" << c.body);
            applyTable (rig, part, c.body);
            const juce::String value (c.value);
            for (const char* suffix : { "osc1.coarse", "osc1.fine" })
            {
                INFO (suffix);
                const auto* e = entryOf (rig, part, suffix);
                REQUIRE (e != nullptr);
                CHECK (e->caption == "table: " + value + ", then follows the key");
                CHECK (e->spoken == "set by the table: " + value + ", then follows the key");
                CHECK_FALSE (e->moves);
                CHECK (e->followsKey);
            }
            CHECK (rig.editor->getOscillatorsPage (part).getStrip (0).tuneLine->getText() == "table: " + value + ", then follows the key");
            // the voice: the same frequency at two notes while the pitch is fixed, the key's from the relative step on
            const auto fixed60 = voiceAt (rig, part, c.fixedStep, 60), fixed72 = voiceAt (rig, part, c.fixedStep, 72);
            const auto follow60 = voiceAt (rig, part, c.followStep, 60), follow72 = voiceAt (rig, part, c.followStep, 72);
            REQUIRE ((fixed60.found && fixed72.found && follow60.found && follow72.found));
            CHECK (fixed60.inc[0] == fixed72.inc[0]);
            CHECK (follow60.inc[0] != follow72.inc[0]);
            CHECK (follow60.inc[0] == fixed60.inc[0]); // at note 60 the relative step sounds the same: the old rule saw no change
            CHECK (compareWithVoice (rig, part) == juce::String());
        }
        // a later step with another fixed pitch as well: "then moves" wins
        applyTable (rig, part, "[wave1]\n    pitch =72\n    pitch +12\n    pitch =74\n");
        const auto* e = entryOf (rig, part, "osc1.coarse");
        REQUIRE (e != nullptr);
        CHECK (e->caption == "table: C5, fixed pitch, then moves");
        CHECK (e->spoken == "set by the table: C5, fixed pitch, then the table moves it");
        // fixed pitches only, all the same: neither
        applyTable (rig, part, "[wave1]\n    pitch =72\n    pitch =72\n");
        e = entryOf (rig, part, "osc1.coarse");
        REQUIRE (e != nullptr);
        CHECK (e->caption == "table: C5, fixed pitch");
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
}

TEST_CASE ("Table marks: the caption source decides then moves over the bits of one field", "[bside-ui][table][marks][per-field]")
{
    model::TableTimelineModel m;
    model::TimelineRun r;
    r.period = 19656;
    r.clockHz = 985248;
    r.authentic = true;
    r.ticks = 32;
    r.noteOffTick = 24;
    eng::HostInputs host;
    host.osc[0].enabled = true;
    host.osc[0].waveBits = 0x40;
    host.osc[0].semitones = 60.0;
    using F = model::CaptionField;
    // only the sync bit toggles
    m.run (compile ("[wave1]\nl:\n    wave saw+gate\n    wave saw+sync+gate\n    jump l\n"), host, r);
    CHECK (m.captionSource (F::control1).moves); // the whole register
    CHECK_FALSE (m.captionSource (F::control1, 0xf8).moves);
    CHECK (m.captionSource (F::control1, 0x02).moves);
    CHECK_FALSE (m.captionSource (F::control1, 0x04).moves);
    CHECK (m.captionSource (F::control1, 0x02).state == model::CaptionSource::State::value);
    // only the waveform
    m.run (compile ("[wave1]\n    wave noise+pulse+gate =60\n    wave pulse+gate +0\n"), host, r);
    CHECK (m.captionSource (F::control1, 0xf8).moves);
    CHECK_FALSE (m.captionSource (F::control1, 0x02).moves);
    CHECK_FALSE (m.captionSource (F::control1, 0x04).moves);
    // only the test bit: it belongs to the waveform's field
    m.run (compile ("[wave1]\n    wave saw+test+gate\n    wave saw+gate\n"), host, r);
    CHECK (m.captionSource (F::control1, 0xf8).moves);
    CHECK_FALSE (m.captionSource (F::control1, 0x02).moves);
    // one envelope stage
    m.run (compile ("[wave1]\nl:\n    adsr 1 2 3 4\n    adsr 1 2 3 5\n    jump l\n"), host, r);
    CHECK (m.captionSource (F::envelope1).moves);
    CHECK_FALSE (m.captionSource (F::envelope1, 0xf000).moves);
    CHECK_FALSE (m.captionSource (F::envelope1, 0x0f00).moves);
    CHECK_FALSE (m.captionSource (F::envelope1, 0x00f0).moves);
    CHECK (m.captionSource (F::envelope1, 0x000f).moves);
}

TEST_CASE ("Table marks on the pages: then moves is said per field, for the waveform, sync, ring and each envelope stage", "[bside-ui][table][marks][per-field]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const auto says = [] (const bs::ui::TableMarkSource::Entry* e, bool moves) {
        REQUIRE (e != nullptr);
        CHECK (e->moves == moves);
        CHECK (e->spoken.endsWith (", then the table moves it") == moves);
        CHECK (e->caption.endsWith (", then moves") == moves);
    };
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        rig.editor->selectPage (0, part);
        settle (rig);
        auto& strip = rig.editor->getOscillatorsPage (part).getStrip (0);
        // only the waveform changes: sync and ring say nothing of moving
        applyTable (rig, part, "[wave1]\n    adsr 0 9 a 9, wave noise+pulse+gate =60\n    wave pulse+gate +0\n");
        CHECK (strip.syncRingLine->getText() == "table: sync off, ring off");
        CHECK (strip.waveLine->getText() == "table: Pulse+Noise, then moves");
        says (entryOf (rig, part, "osc1.wave"), true);
        says (entryOf (rig, part, "osc1.sync"), false);
        says (entryOf (rig, part, "osc1.ring"), false);
        CHECK_FALSE (strip.envelopeLine->getText().contains ("moves"));
        // only sync toggles: the waveform does not move
        applyTable (rig, part, "[wave1]\nl:\n    wave saw+gate\n    wave saw+sync+gate\n    jump l\n");
        CHECK (strip.waveLine->getText() == "table: Saw");
        CHECK (strip.syncRingLine->getText() == "table: sync off, then moves; ring off");
        says (entryOf (rig, part, "osc1.wave"), false);
        says (entryOf (rig, part, "osc1.sync"), true);
        says (entryOf (rig, part, "osc1.ring"), false);
        // only ring toggles
        applyTable (rig, part, "[wave1]\nl:\n    wave tri+gate\n    wave tri+ring+gate\n    jump l\n");
        CHECK (strip.waveLine->getText() == "table: Triangle");
        CHECK (strip.syncRingLine->getText() == "table: sync off; ring off, then moves");
        says (entryOf (rig, part, "osc1.sync"), false);
        says (entryOf (rig, part, "osc1.ring"), true);
        // both
        applyTable (rig, part, "[wave1]\nl:\n    wave tri+gate\n    wave tri+sync+ring+gate\n    jump l\n");
        // the long wording does not fit beside the ring note: the short one, still per member
        CHECK ((strip.syncRingLine->getText() == "table: sync off, then moves; ring off, then moves"
                || strip.syncRingLine->getText() == "sync off, ring off, both move")); // the short form: "table" is the badge's
        CHECK (strip.syncRingLine->fits());
        // one envelope stage: the one caption says it moves, only that stage's control says so to a screen reader
        applyTable (rig, part, "[wave1]\nl:\n    adsr 1 2 3 4\n    adsr 1 2 3 5\n    jump l\n");
        CHECK (strip.envelopeLine->getText().endsWith (", then moves"));
        for (const char* stage : { "attack", "decay", "sustain" })
        {
            INFO (stage);
            const auto* e = entryOf (rig, part, std::string ("osc1.") + stage);
            REQUIRE (e != nullptr);
            CHECK_FALSE (e->moves);
            CHECK_FALSE (e->spoken.contains ("moves"));
        }
        const auto* rel = entryOf (rig, part, "osc1.release");
        REQUIRE (rel != nullptr);
        CHECK (rel->moves);
        CHECK (rel->spoken.endsWith (", then the table moves it"));
        // the attack only
        applyTable (rig, part, "[wave1]\nl:\n    adsr 1 2 3 4\n    adsr 7 2 3 4\n    jump l\n");
        CHECK (entryOf (rig, part, "osc1.attack")->moves);
        CHECK_FALSE (entryOf (rig, part, "osc1.release")->moves);
        CHECK (compareWithVoice (rig, part) == juce::String());
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
}

TEST_CASE ("Table marks: a wave with the test bit is named with it", "[bside-ui][table][marks][wavename]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const struct { const char* wave; const char* name; } cases[] = {
        { "saw+test", "Saw+Test" }, { "noise+pulse+test", "Pulse+Noise+Test" }, { "test", "Test" }, { "tri+saw+pulse", "Tri+Saw+Pulse" } };
    for (int part = 0; part < 2; ++part)
        for (const auto& c : cases)
        {
            INFO ("part " << part << ": " << c.wave);
            applyTable (rig, part, std::string ("[wave2]\n    wave ") + c.wave + "+gate\n");
            const auto* e = entryOf (rig, part, "osc2.wave");
            REQUIRE (e != nullptr);
            CHECK (e->caption == juce::String ("table: ") + c.name);
            CHECK (rig.editor->getOscillatorsPage (part).getStrip (1).waveLine->getText() == juce::String ("table: ") + c.name);
            CHECK (compareWithVoice (rig, part) == juce::String()); // the voice's control register names it the same way
        }
}

TEST_CASE ("Table marks: the NO EFFECT and MOVED BY TABLE marks carry their own help on the badge, the line and in the description",
           "[bside-ui][table][marks][help]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const auto textOf = [&] (const char* id) {
        const auto* t = rig.editor->getHelpTexts().find (id);
        REQUIRE (t != nullptr);
        return juce::String::fromUTF8 (t->c_str());
    };
    const auto owned = textOf ("ui.table_owned"), moved = textOf ("ui.table_moved"), noEffect = textOf ("ui.table_no_effect");
    CHECK (owned != moved);
    CHECK (owned != noEffect);
    CHECK (moved != noEffect);
    auto& frame = rig.editor->getFrame();
    const auto hoverOf = [] (juce::Component& c) -> juce::Component* {
        for (auto* child : c.getChildren())
            if (child->isVisible() && child->getProperties().contains (vs::ui::helpIdProperty()))
                return child;
        return nullptr;
    };
    // checks the control of `paramId`, its badge's hover area and its caption line `lineId` for help `id` with text `text`
    const auto checkMark = [&] (int part, const juce::String& paramId, const juce::String& lineId, const char* id, const juce::String& text) {
        INFO (paramId << " expects " << id);
        auto& page = rig.editor->getFilterChipPage (part);
        auto* c = findControl (rig, page, paramId);
        REQUIRE (c != nullptr);
        REQUIRE (c->hasOverrideMark());
        CHECK (c->getDescription().contains (text));
        for (const auto& other : { owned, moved, noEffect })
            if (other != text)
                CHECK_FALSE (c->getDescription().contains (other));
        auto* hover = hoverOf (*c);
        REQUIRE (hover != nullptr); // these sliders draw their badge
        CHECK (hover->getProperties()[vs::ui::helpIdProperty()].toString() == id);
        frame.hoverHelp (hover);
        CHECK (frame.getHelpLine().getText().contains (text));
        frame.hoverHelp (nullptr);
        auto* line = findLine (page, lineId);
        REQUIRE (line != nullptr);
        REQUIRE (line->isVisible());
        CHECK (line->getProperties()[vs::ui::helpIdProperty()].toString() == id);
        frame.hoverHelp (line);
        CHECK (frame.getHelpLine().getText().contains (text));
        frame.hoverHelp (nullptr);
    };
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        const auto pre = bs::ui::prefixOf (part);
        rig.editor->selectPage (1, part);
        settle (rig);
        applyTable (rig, part, "[filter]\n    cutoff 600\n");
        checkMark (part, pre + "filter.key_follow", pre + "filter.key_follow.mark", "ui.table_no_effect", noEffect);
        checkMark (part, pre + "vel.cutoff", pre + "vel.cutoff.mark", "ui.table_no_effect", noEffect);
        checkMark (part, pre + "filter.cutoff", pre + "filter.cutoff.mark", "ui.table_owned", owned);
        applyTable (rig, part, "[filter]\n    sweep -9 x9\n");
        checkMark (part, pre + "filter.cutoff", pre + "filter.cutoff.mark", "ui.table_moved", moved);
        // the curve's note: only moved from the control
        auto* curve = findLine (rig.editor->getFilterChipPage (part), pre + "filter.curve.mark");
        REQUIRE (curve != nullptr);
        CHECK (curve->getProperties()[vs::ui::helpIdProperty()].toString() == "ui.table_moved");
        // and back: the same control with a value the table sets has the owned help again
        applyTable (rig, part, "[filter]\n    cutoff 600\n    sweep -9 x9\n");
        checkMark (part, pre + "filter.cutoff", pre + "filter.cutoff.mark", "ui.table_owned", owned);
        CHECK (curve->getProperties()[vs::ui::helpIdProperty()].toString() == "ui.table_owned");
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
}

namespace
{
/** A value the table first writes at held step `step` (0-based): the caption is "table from step <step + 1>: <value>", the spoken
    phrase "set by the table from step <step + 1>: <value>"; the voice has the caption's value from that step and, the step before,
    the value it has without the table (the control's own), which differs from the caption's. */
void checkFromStep (bs::itest::EditorRig& rig, int part, const std::string& body, const std::string& suffix, int step)
{
    INFO ("part " << part << ", " << suffix << "\n" << body);
    applyTable (rig, part, body);
    const auto* e = entryOf (rig, part, suffix);
    REQUIRE (e != nullptr);
    REQUIRE (e->hasValue);
    CHECK (e->step == step);
    const juce::String n (step + 1);
    CHECK (e->caption.startsWith ("table from step " + n + ": " + e->valueText));
    CHECK (e->spoken.startsWith ("set by the table from step " + n + ": "));
    const auto at = voiceAt (rig, part, step), before = voiceAt (rig, part, step - 1), own = voiceAt (rig, part, step - 1, 60, 1.0f, false);
    REQUIRE ((at.found && before.found && own.found));
    CHECK (voiceValue (rig, part, suffix, at) == e->valueText);
    CHECK (voiceValue (rig, part, suffix, before) == voiceValue (rig, part, suffix, own));
    CHECK (voiceValue (rig, part, suffix, before) != e->valueText);
    CHECK (compareWithVoice (rig, part) == juce::String());
}
} // namespace

TEST_CASE ("Table marks against the voice: a value the table first writes after step 0 says from which step; the control's value sounds until then",
           "[bside-ui][table][marks][voice][from-step][slow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        const auto pre = bs::ui::prefixOf (part);
        // the controls away from what the tables write
        rig.set (pre + "osc1.wave", 3.0f); // Pulse
        rig.set (pre + "osc1.sync", 1.0f);
        rig.set (pre + "osc1.attack", 9.0f);
        rig.set (pre + "osc1.pw", 30.0f);
        rig.set (pre + "osc1.filter", 0.0f);
        rig.set (pre + "filter.cutoff", 1500.0f);
        rig.set (pre + "filter.resonance", 0.0f);
        rig.set (pre + "filter.mode", 1.0f);
        rig.set (pre + "chip.volume", 15.0f);
        for (const float resolution : { 1.0f, 0.0f })
        {
            rig.set (pre + "chip.resolution", resolution);
            checkFromStep (rig, part, "[wave1]\n    gate on ticks 40\n    wave saw+gate\n", "osc1.wave", 40);
            checkFromStep (rig, part, "[wave1]\n    gate on ticks 40\n    wave saw+gate\n", "osc1.sync", 40);
            checkFromStep (rig, part, "[wave1]\n    gate on ticks 40\n    adsr 1 2 3 4\n", "osc1.attack", 40);
            checkFromStep (rig, part, "[wave1]\n    gate on ticks 40\n    pitch =72\n", "osc1.coarse", 40);
            checkFromStep (rig, part, "[pulse1]\n    jump p ticks 40\np:\n    set 100\n", "osc1.pw", 40);
            checkFromStep (rig, part, "[filter]\n    res 3 ticks 40\n    cutoff 2000\n", "filter.cutoff", 40);
            checkFromStep (rig, part, "[filter]\n    mode lp ticks 40\n    res 9\n", "filter.resonance", 40);
            checkFromStep (rig, part, "[filter]\n    res 3 ticks 40\n    mode hp\n", "filter.mode", 40);
            checkFromStep (rig, part, "[filter]\n    res 3 ticks 40\n    route 1\n", "osc1.filter", 40);
            checkFromStep (rig, part, "[filter]\n    res 3 ticks 40\n    volume 2\n", "chip.volume", 40);
            // F25 unchanged: a cutoff set later leaves key follow and velocity unmarked
            CHECK (entryOf (rig, part, "filter.key_follow") == nullptr);
        }
        // the page's lines say it too, whole
        rig.editor->selectPage (1, part);
        applyTable (rig, part, "[filter]\n    res 3 ticks 40\n    cutoff 2000\n    sweep -4 x9\n");
        auto* line = findLine (rig.editor->getFilterChipPage (part), pre + "filter.cutoff.mark");
        REQUIRE (line != nullptr);
        CHECK (line->getText().startsWith ("table from step 41: "));
        CHECK (line->getText().endsWith (", then moves"));
        CHECK (line->fits());
        rig.editor->selectPage (0, part);
        applyTable (rig, part, "[wave1]\n    gate on ticks 40\n    wave saw+gate =72\n    wave saw+gate +0\n");
        auto& strip = rig.editor->getOscillatorsPage (part).getStrip (0);
        CHECK (strip.tuneLine->getText() == "table from step 41: C5, fixed pitch, then follows the key");
        CHECK (strip.syncRingLine->getText() == "table from step 41: sync off, ring off");
        CHECK (strip.tuneLine->fits());
        CHECK (strip.syncRingLine->fits());
        CHECK (entryOf (rig, part, "osc1.coarse")->spoken == "set by the table from step 41: C5, fixed pitch, then follows the key");
        // from step 41 with a sync bit that moves: too long beside the ring note, so the short wording after the short badge, whole
        applyTable (rig, part, "[wave1]\n    gate on ticks 40\nl:\n    wave saw+gate\n    wave saw+sync+gate\n    jump l\n");
        INFO (strip.syncRingLine->getDrawnBadge() << " " << strip.syncRingLine->getText());
        CHECK ((strip.syncRingLine->getText() == "table from step 41: sync off, then moves; ring off"
                || strip.syncRingLine->getText() == "from step 41: sync off, moves; ring off"));
        CHECK (strip.syncRingLine->fits());
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
}

TEST_CASE ("Table marks: a caption line's text is never drawn over its own badge", "[bside-ui][table][marks][layout]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    bs::ui::MarkLine line (rig.editor->getContext(), 0, "probe");
    for (const int width : { 120, 200, 376, 582 })
    {
        INFO ("width " << width);
        line.setBounds (0, 0, width, 16);
        line.set ("table: sync on, then moves; ring off", "table: sync on, moves; ring off", "SET BY TABLE");
        REQUIRE (! line.getBadgeArea().isEmpty());
        CHECK (line.getTextArea().getX() >= line.getBadgeArea().getRight());
        CHECK_FALSE (line.getTextArea().intersects (line.getBadgeArea()));
        CHECK (line.getTextArea().getRight() <= static_cast<float> (width));
    }
    // and on the pages: every visible line with a badge, with a table that writes every lane
    for (int part = 0; part < 2; ++part)
    {
        REQUIRE (rig.proc.getPresets().setTable (part, linesOfText (kEveryLane)).isEmpty());
        for (int page : { 0, 1 })
        {
            rig.editor->selectPage (page, part);
            settle (rig);
            std::vector<bs::ui::MarkLine*> lines;
            collectVisible (page == 0 ? static_cast<juce::Component&> (rig.editor->getOscillatorsPage (part))
                                      : static_cast<juce::Component&> (rig.editor->getFilterChipPage (part)),
                            lines);
            int withBadge = 0;
            for (auto* l : lines)
                if (l->getBadge().isNotEmpty())
                {
                    ++withBadge;
                    INFO (l->getComponentID());
                    CHECK_FALSE (l->getTextArea().intersects (l->getBadgeArea()));
                }
            CHECK (withBadge > 0);
        }
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    }
}

TEST_CASE ("Table marks: a press and a drag through a control's badge reach the control", "[bside-ui][table][marks][mouse]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const auto at = [] (juce::Component& c, juce::Point<float> pos) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pos, now, 1, false);
    };
    for (int part = 0; part < 2; ++part)
    {
        INFO ("part " << part);
        const auto pre = bs::ui::prefixOf (part);
        rig.editor->selectPage (0, part);
        applyTable (rig, part, "[pulse1]\n    set 100\n");
        auto& pw = *rig.editor->getOscillatorsPage (part).getStrip (0).pulseWidth;
        REQUIRE (pw.getDrawnOverrideBadge().isNotEmpty());
        // the component under the badge's centre is the badge's hover area, not the slider itself
        const auto centre = pw.getOverrideBadgeArea().getCentre();
        auto* hover = pw.getComponentAt (centre.roundToInt());
        REQUIRE (hover != nullptr);
        REQUIRE (hover != &pw);
        const auto local = centre - hover->getPosition().toFloat();
        hover->mouseDown (at (*hover, local));
        CHECK (pw.getModel().isDragging()); // the press began the slider's drag
        const float afterDown = rig.param (pre + "osc1.pw").getValue();
        hover->mouseDrag (at (*hover, local + juce::Point<float> (60.0f, 0.0f)));
        CHECK (rig.param (pre + "osc1.pw").getValue() > afterDown);
        hover->mouseUp (at (*hover, local + juce::Point<float> (60.0f, 0.0f)));
        CHECK_FALSE (pw.getModel().isDragging());
        REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
        settle (rig);
    }
}

TEST_CASE ("Table marks: a slider's badge stays left of the widest value text the slider can show", "[bside-ui][table][marks][layout]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    bs::itest::EditorRig rig;
    const auto& valueFont = rig.editor->getTheme().fonts().textBold;
    // the marked sliders of both pages, with the table that writes every lane; each at widths from tight to wide
    for (const char* id : { "lower.filter.cutoff", "lower.filter.resonance", "lower.osc1.pw", "lower.chip.volume", "lower.osc2.attack", "lower.osc3.coarse",
                            "lower.filter.key_follow", "lower.vel.cutoff" })
    {
        INFO (id);
        auto& param = rig.param (id);
        float widest = 0.0f;
        juce::String widestText;
        for (int k = 0; k <= 2000; ++k)
        {
            const auto t = param.getText (static_cast<float> (k) / 2000.0f, 0);
            const float w = vs::ui::PreparedText::widthOf (t, valueFont);
            if (w > widest)
            {
                widest = w;
                widestText = t;
            }
        }
        INFO ("widest value text '" << widestText << "', " << widest << " px");
        // a context of its own (mirror and registry): the probe is not one of the editor's controls
        vs::ui::ParamMirror mirror (rig.proc);
        vs::ui::ControlRegistry registry;
        vs::ui::UiContext own { mirror, rig.editor->getTheme(), registry, rig.editor->getHelpTexts() };
        vs::ui::Slider slider (own, id, "Label", 0);
        slider.setOverrideMark ("set by the table: x", "SET BY TABLE", "TABLE", "ui.table_owned");
        int drawn = 0;
        for (int width = 60; width <= 400; width += 2)
        {
            slider.setBounds (0, 0, width, 40);
            if (slider.getDrawnOverrideBadge().isEmpty())
                continue;
            ++drawn;
            INFO ("width " << width << ", badge '" << slider.getDrawnOverrideBadge() << "'");
            CHECK (slider.getOverrideBadgeArea().getRight() <= static_cast<float> (width) - widest);
        }
        CHECK (drawn > 0);
    }
}
