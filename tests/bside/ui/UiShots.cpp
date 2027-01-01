// Hidden "[.uishots]" test (docs/architecture.md 9.9.10): the one case that writes B-Side's pages as PNG for human review, at 75,
// 100 and 200 %, with programs that have something to show: an arpeggio, a drum, a pad (Model A and Model B), and a table with
// mistakes typed in. Never compared (image snapshots are no gate). Writes only to $VS_UISHOT_DIR (outside the repository); does
// nothing without it.
//
//   VS_UISHOT_DIR=$TMPDIR/shots BSideTests "[.uishots]"
//
// File names: <page>[_lower|_upper]_<scene>_<percent>.png; the scenes are arp, drum, pad, mistakes and, for the "set by table"
// marks on the Oscillators and the Filter + Chip page (9.9.7): cutoff (a filter lane with `cutoff` and sweeps, a pulse sweep and ring
// on Lower; another filter table on Upper), sweep (a filter lane that only sweeps), lanes (a hand-written table that writes every
// lane, with combined waves, on Lower; the drum's table on Upper), later (values the table first sets at step 41, a fixed pitch
// that then follows the key and a wave with the test bit on Lower; sync and ring bits that move alone, a moving waveform beside a
// still sync and ring, a sweep from step 3 on Upper) and both (sync and ring both moving on Upper: the short wording).

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "../../support/ui/SaveWindowStates.h"
#include "common/ui/SaveWindow.h"
#include "bside/ui/PageList.h"
#include "bside/ui/OscillatorsPage.h"
#include "bside/ui/TablePage.h"
#include "bside/ui/TableMarkSource.h"
#include "common/presets/PresetModel.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <vector>

using namespace bs::itest;

namespace
{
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
    for (int i = 0; i < 4; ++i)
        rig.tick();
}

void write (const juce::Image& image, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream stream (file);
    REQUIRE (stream.openedOk());
    REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
}

const char* const kMistakes = R"(bside-table 1
[wave1]
    wave pulse+gate +0 ticks 0
loop:
    pitch +0
    pitch +4
    pich +7
    jump loop
[pulse1]
    set 25%
    sweep +x
[filter]
    cutoff 600 ticks 8
)";
} // namespace

TEST_CASE ("B-Side UI shots: every page and part at 75, 100 and 200 % with an arpeggio, a drum, a pad and a table with mistakes", "[.uishots]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());

    EditorRig rig;
    const auto shoot = [&] (const char* scene, int scale) {
        rig.editor->setSizePercent (scale);
        for (int page = 0; page < static_cast<int> (bs::ui::kBSidePageNames.size()); ++page)
            for (int part = 0; part < 2; ++part)
            {
                if (page >= 3 && part == 1)
                    continue; // global pages look the same for both parts
                rig.editor->selectPage (page, part);
                rig.tick();
                rig.tick();
                // the code component retokenises its visible lines on an async update (a real window's message loop runs it at once);
                // the rig has no message loop, so the layout pass that does the same work runs here
                if (page == 2)
                    rig.editor->getTablePage (part).getTextEditor().getCodeEditor().resized();
                const auto name = juce::String (bs::ui::kBSidePageNames[static_cast<size_t> (page)]).replaceCharacter (' ', '-').replace ("+", "plus");
                write (rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f),
                       out.getChildFile (name + (page < 3 ? (part == 0 ? "_lower" : "_upper") : "") + "_" + scene + "_" + juce::String (scale) + ".png"));
            }
    };
    const auto everyScale = [&] (const char* scene) {
        for (int scale : { 75, 100, 200 })
            shoot (scene, scale);
    };

    // an arpeggio that follows the tempo (Model B on Lower), Model A and a filter shape on Upper, Split
    loadProgram (rig, "Major Steps");
    rig.set ("upper.chip.model", 0.0f);
    rig.set ("upper.filter.mode", 6.0f);
    rig.set ("upper.filter.resonance", 8.0f);
    rig.set ("key.mode", 2.0f);
    everyScale ("arp");
    // a drum, Free rate
    loadProgram (rig, "Short Kick");
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.free_hz", 30.0f);
    everyScale ("drum");
    // a pad on the shared filter, Model A, Fixed rate
    loadProgram (rig, "Shared Chord Pad");
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("lower.filter.resonance", 8.0f);
    everyScale ("pad");
    // a table with mistakes typed in (not applied: the status chip and the list), on top of an arpeggio
    loadProgram (rig, "Major Steps");
    rig.editor->selectPage (2, 0);
    rig.tick();
    auto& code = rig.editor->getTablePage (0).getTextEditor().getCodeEditor();
    code.selectAll();
    code.insertTextAtCaret (juce::String (kMistakes));
    for (int i = 0; i < 10; ++i)
        rig.tick();
    everyScale ("mistakes");
    code.undo(); // the draft goes: the next scenes show the applied tables
    for (int i = 0; i < 10; ++i)
        rig.tick();

    // marks: a filter lane with `cutoff` and a sweep, a pulse sweep, ring (Lower); a cutoff and a long sweep (Upper, another table)
    loadProgram (rig, "Ring Bass");
    REQUIRE (rig.proc.getPresets().applyToneFromSlot (slotOf (rig.proc, "Band Sweep"), 0, 1).isEmpty());
    rig.set ("key.mode", 1.0f);
    for (int i = 0; i < 4; ++i)
        rig.tick();
    everyScale ("cutoff");
    // marks: a filter lane that only sweeps (the Cutoff is where the sweep starts; key follow and velocity still act)
    loadProgram (rig, "Narrow Band Lead");
    everyScale ("sweep");
    // marks on every lane: combined waves with Noise, a fixed pitch, an envelope, a pulse sweep, every filter command (Lower); the
    // drum's table on Upper
    loadProgram (rig, "Short Kick");
    REQUIRE (rig.proc.getPresets().applyToneFromSlot (slotOf (rig.proc, "Short Kick"), 0, 1).isEmpty());
    REQUIRE (rig.proc.getPresets()
                 .setTable (0, { "bside-table 1", "[wave1]", "    adsr 0 9 a 9, wave noise+pulse+gate =C5", "[wave2]", "    wave saw+sync+gate +7",
                                 "[wave3]", "    wave tri+ring+gate +0", "[pulse1]", "    sweep +40 x8", "[pulse2]", "    pingpong 100 900 20", "[filter]",
                                 "    cutoff 600, res 12, mode bp+hp, route 13, volume 9", "    sweep -4 x60" })
                 .isEmpty());
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("key.mode", 1.0f);
    for (int i = 0; i < 4; ++i)
        rig.tick();
    everyScale ("lanes");
    // marks the second review asked for (9.9.7): values the table first sets at step 41 ("from step N"), a fixed pitch that then
    // follows the key, a wave with the test bit (Lower); a sync bit that moves alone, a ring bit that moves alone and both, a
    // waveform that moves while sync and ring do not (Upper)
    REQUIRE (rig.proc.getPresets()
                 .setTable (0, { "bside-table 1", "[wave1]", "    gate on ticks 40", "    adsr 1 2 3 4, wave saw+gate =72", "    wave saw+gate +0",
                                 "[wave2]", "    wave tri+saw+pulse+test+gate =C#5", "[pulse1]", "    jump p ticks 40", "p:", "    set 100", "[filter]",
                                 "    res 3 ticks 40", "    cutoff 2000, res 12, mode lp+bp+hp, route 13, volume 9", "    sweep -4 x60" })
                 .isEmpty());
    REQUIRE (rig.proc.getPresets()
                 .setTable (1, { "bside-table 1", "[wave1]", "l:", "    wave saw+gate", "    wave saw+sync+gate", "    jump l", "[wave2]", "m:",
                                 "    wave tri+gate", "    wave tri+ring+gate", "    jump m", "[wave3]", "    adsr 0 9 a 9, wave noise+pulse+gate =60",
                                 "    wave pulse+gate +0", "    adsr 0 9 a 8", "[filter]", "    res 3 ticks 2", "    sweep -10 x4" })
                 .isEmpty());
    for (int i = 0; i < 4; ++i)
        rig.tick();
    everyScale ("later");
    // both bits moving: the short wording of the sync and ring line
    REQUIRE (rig.proc.getPresets().setTable (1, { "bside-table 1", "[wave1]", "l:", "    wave tri+gate", "    wave tri+sync+ring+gate", "    jump l" }).isEmpty());
    for (int i = 0; i < 4; ++i)
        rig.tick();
    everyScale ("both");
}

// Hidden "[.uibudgets]" (docs/architecture.md 9.9.9): the editor's costs, best of several runs, printed for the status record.
// Not a gate (the machine may be busy): the limits are the contract's. Run: BSideTests "[.uibudgets]"
TEST_CASE ("B-Side UI budgets: editor open, mirror tick with everything changed, a tick during automation of one parameter per page, a page paint", "[.uibudgets]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const auto ms = [] (auto from) { return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - from).count(); };
    const auto best = [] (const std::vector<double>& v) { return *std::min_element (v.begin(), v.end()); };
    const auto line = [] (const juce::String& what, double value, const char* limit) {
        std::cout << "BUDGET " << what.toStdString() << ": " << juce::String (value, 3).toStdString() << " ms (limit " << limit << ")" << std::endl;
    };

    // editor open: construction to the end of the first paint
    {
        std::vector<double> runs;
        for (int i = 0; i < 7; ++i)
        {
            EditorRig rig;
            rig.editor.reset();
            const auto t0 = std::chrono::steady_clock::now();
            rig.open();
            (void) rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            runs.push_back (ms (t0));
        }
        line ("editor open to first paint", best (runs), "250");
    }

    EditorRig rig;
    loadProgram (rig, "Major Steps");
    rig.set ("upper.osc1.wave", 2.0f);
    for (int i = 0; i < 6; ++i)
        rig.tick();

    // the mirror tick with every parameter changed (all values moved between two ticks)
    {
        std::vector<double> runs;
        auto& proc = rig.proc;
        auto& params = proc.getParameters();
        for (int r = 0; r < 9; ++r)
        {
            for (auto* p : params)
                if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                    rp->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, ((r & 1) != 0 ? 0.3f : 0.7f) + 0.001f * static_cast<float> (r)));
            const auto t0 = std::chrono::steady_clock::now();
            rig.tick();
            runs.push_back (ms (t0));
        }
        line ("mirror tick, all changed (editor tick as a whole, all pages built)", best (runs), "0.060 (the mirror alone)");
    }

    // the mirror alone: a second mirror on the same processor, with no page and no idle client, polls all parameters after every one
    // moved. This is the cost of the contract's 60 us budget (the pages' work on top is the "tick, all changed" line above).
    {
        vs::ui::ParamMirror bare (rig.proc);
        double now = 500000.0;
        bare.tick (now);
        std::vector<double> runs;
        for (int r = 0; r < 25; ++r)
        {
            for (auto* p : rig.proc.getParameters())
                if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                    rp->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, ((r & 1) != 0 ? 0.2f : 0.8f) + 0.001f * static_cast<float> (r)));
            now += 40.0;
            const auto t0 = std::chrono::steady_clock::now();
            bare.tick (now);
            runs.push_back (ms (t0));
        }
        line ("mirror tick alone, all 204 changed", best (runs), "0.060");
    }

    // the draft check of a maximal text: 1024 lines of 30 bytes (rows of every lane up to their limits, then padding lines)
    {
        std::vector<std::string> lines { "bside-table 1" };
        const char* const lanes[] { "[wave1]", "[wave2]", "[wave3]", "[pulse1]", "[pulse2]", "[pulse3]", "[filter]" };
        const char* const rows[] { "    pitch +0 ticks 1", "    pitch +0 ticks 1", "    pitch +0 ticks 1", "    set 2048", "    set 2048", "    set 2048", "    cutoff 600" };
        for (int l = 0; l < 7; ++l)
        {
            lines.push_back (lanes[l]);
            for (int k = 0; k < 64; ++k)
                lines.push_back (std::string (rows[l]));
        }
        for (auto& s : lines)
            s.resize (30, ' ');
        while (lines.size() < 1024)
            lines.push_back (std::string (30, ' '));
        const auto& instrument = rig.proc.getPresets().getSchema().instrument();
        std::vector<double> runs;
        juce::String verdict;
        for (int r = 0; r < 15; ++r)
        {
            const auto t0 = std::chrono::steady_clock::now();
            verdict = vs::presets::validateTableLines (instrument, lines);
            runs.push_back (ms (t0));
        }
        std::cout << "BUDGET draft check text: " << lines.size() << " lines, " << lines.size() * 31 << " bytes; verdict: " << (verdict.isEmpty() ? "valid" : verdict.toStdString()) << std::endl;
        line ("draft check, maximal text", best (runs), "2");
    }

    // continuous automation of a run input (macro.cutoff_offset) with a table on both parts: the marks rerun at most once per part per tick
    {
        loadProgram (rig, "Major Steps");
        REQUIRE (rig.proc.getPresets().setTable (1, rig.proc.getPresets().currentTable (0)).isEmpty());
        for (int i = 0; i < 6; ++i)
            rig.tick();
        auto& source = *rig.editor->getOscillatorsPage (0).getServices().marks;
        std::vector<double> runs;
        int maxRunsPerTick = 0;
        for (int r = 0; r < 40; ++r)
        {
            rig.set ("lower.macro.cutoff_offset", (r & 1) != 0 ? -40.0f : 40.0f);
            rig.set ("upper.macro.cutoff_offset", (r & 1) != 0 ? 40.0f : -40.0f);
            const int before = source.runs();
            const auto t0 = std::chrono::steady_clock::now();
            rig.tick();
            runs.push_back (ms (t0));
            maxRunsPerTick = std::max (maxRunsPerTick, source.runs() - before);
        }
        std::sort (runs.begin(), runs.end());
        line ("tick under automation of macro.cutoff_offset, tables on both parts (best)", runs.front(), "-");
        line ("tick under automation of macro.cutoff_offset, tables on both parts (median)", runs[runs.size() / 2], "-");
        std::cout << "BUDGET mark runs per tick under that automation: at most " << maxRunsPerTick << " (two parts: 2 is one per part)" << std::endl;
    }

    // a tick while one parameter per page is automated, page by page: the pictures follow
    const struct { const char* id; const char* page; int pageIndex, part; } automated[] {
        { "lower.osc1.pw", "Oscillators (scope)", 0, 0 },
        { "lower.osc1.attack", "Oscillators (envelope)", 0, 0 },
        { "lower.filter.cutoff", "Filter + Chip (curve)", 1, 0 },
        { "lower.macro.pw_offset", "Table (timeline run)", 2, 0 },
        { "lower.mix.level", "Play", 3, 0 },
    };
    for (const auto& a : automated)
    {
        rig.editor->selectPage (a.pageIndex, a.part);
        rig.tick();
        rig.tick();
        std::vector<double> runs;
        for (int r = 0; r < 15; ++r)
        {
            rig.set (a.id, (r & 1) != 0 ? 0.25f : 0.75f);
            const auto t0 = std::chrono::steady_clock::now();
            rig.tick();
            runs.push_back (ms (t0));
        }
        line (juce::String ("tick with ") + a.id + " automated, " + a.page, best (runs), "page-dependent: scope 1, envelope 2, curves 1, timeline run 5");
    }

    // a page paint at 100 % and 200 %
    for (int scale : { 100, 200 })
    {
        rig.editor->setSizePercent (scale);
        for (int page = 0; page < 7; ++page)
        {
            rig.editor->selectPage (page, 0);
            rig.tick();
            rig.tick();
            std::vector<double> runs;
            for (int r = 0; r < 5; ++r)
            {
                const auto t0 = std::chrono::steady_clock::now();
                (void) rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
                runs.push_back (ms (t0));
            }
            line (juce::String ("paint of page ") + juce::String (page) + " at " + juce::String (scale) + " % (software snapshot, whole editor)", best (runs),
                  scale == 100 ? "4" : "10");
        }
    }
}

TEST_CASE ("B-Side UI shots: the save flow (Browser, Save window, confirmation) at 100 % as PNG", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_saveshots_" + juce::Uuid().toString());
    REQUIRE (temp.createDirectory());

    {
        EditorRig rig;
        auto& pm = rig.proc.getPresets();
        pm.setLocations ({ temp });
        rig.editor->setSizePercent (100);
        rig.editor->setVisible (true);
        const auto write = [&] (const juce::String& name) {
            rig.tick();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile (name + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        };
        auto& bar = rig.editor->getBar();
        auto& frame = rig.editor->getFrame();
        rig.editor->selectPage (6, 0);
        REQUIRE (pm.selectProgram (2));
        rig.set ("lower.tick.free_hz", 31.0f);
        write ("01_browser_factory_changed");

        bar.getActions().saveAs (bar.getSaveButton());
        write ("02_save_window_new_program");
        auto* window = dynamic_cast<vs::ui::SaveWindow*> (frame.getDialog());
        REQUIRE (window != nullptr);
        window->commit();
        write ("03_browser_after_save"); // User, A1 selected, SAVED in the help line

        // Another version in the slot, User full, and User unreadable: real files, as another instance leaves them.
        const auto user = pm.userBankFile();
        const auto another = [&] { // the same file as it is after a store by another copy of the plugin
            REQUIRE (user.replaceWithText (user.loadFileAsString().replace (pm.currentName(), "Glass Pad")));
            REQUIRE (user.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (5)));
        };
        another();
        rig.set ("lower.tick.free_hz", 33.0f);
        bar.getActions().save (bar.getSaveButton());
        write ("04_save_window_other_version");
        frame.closeDialog();

        REQUIRE (pm.selectProgram (0));
        for (int slot = 0; pm.firstEmptySlot() >= 0;)
            REQUIRE (pm.storeInUser (slot, "Pad " + juce::String (pm.firstEmptySlot() + 1)).isEmpty());
        bar.getActions().saveAs (bar.getSaveButton());
        write ("05_save_window_user_full");
        frame.closeDialog();

        REQUIRE (user.replaceWithText ("{ \"format\": 2 }"));
        bar.getActions().saveAs (bar.getSaveButton());
        write ("06_save_window_user_unreadable");
        frame.closeDialog();
        write ("07_browser_user_unreadable");
    }
    temp.deleteRecursively();
}
