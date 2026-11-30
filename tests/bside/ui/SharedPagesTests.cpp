// B-Side's contents of the shared pages (docs/architecture.md 9.9.3.4, 9.9.3.5, 9.9.8, 9.9.10), step E7:
// - the Play page's "Table steps" line and its "Table page >" link, per part (PlayPartPanels);
// - the Arp + Seq note line and the Browser's "Step speed (table)" line (SharedPageHooks).
//
// What each test compares with (never the path the line itself uses for its text):
// - the Play line against literal strings worked out from the formula (clock / period) for each mode, and against the Table page's
//   own sentence for the same state (the same figures, in the sentence's words);
// - the Browser line, for the factory bank, against the program loaded for real (the live parameters, the live tables) and
//   rendered through StepSpeedText; for a user bank against literal strings, with the stored values set by the test.

#include <catch2/catch_test_macros.hpp>

#include "../../seq_unit/AllocationCounter.h"
#include "../../support/ui/NullGraphicsContext.h"
#include "../unit/TableTestUtil.h"
#include "BSideEditorRig.h"
#include "bside/ui/PageList.h"
#include "bside/ui/PlayPartPanels.h"
#include "bside/ui/SharedPageHooks.h"
#include "bside/ui/TablePage.h"
#include "bside/ui/models/StepSpeedText.h"

#include <cmath>
#include <sstream>

using namespace bs::itest;
namespace model = bs::ui::model;

namespace
{
std::vector<std::string> linesOf (const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
        out.push_back (line);
    return out;
}

bs::ui::PlayPartPanels& panelOf (EditorRig& rig, int part)
{
    return rig.editor->getPlayPage().getPartPanels (part);
}

bs::ui::TablePage& tablePageOf (EditorRig& rig, int part)
{
    showPage (rig, 2, part);
    auto& page = rig.editor->getTablePage (part);
    page.refreshNow();
    return page;
}

void setTable (EditorRig& rig, int part, const char* text)
{
    REQUIRE (rig.proc.getPresets().setTable (part, linesOf (text)).isEmpty());
    rig.tick();
}

void clearTable (EditorRig& rig, int part)
{
    REQUIRE (rig.proc.getPresets().setTable (part, {}).isEmpty());
    rig.tick();
}

/** The numbers in a text, in order ("12 per beat (25.6 per second at 128 bpm)" -> 12, 25.6, 128). */
std::vector<std::string> numbersIn (const std::string& text)
{
    std::vector<std::string> out;
    std::string current;
    for (char c : text)
    {
        if ((c >= '0' && c <= '9') || (c == '.' && ! current.empty()))
            current += c;
        else if (! current.empty())
        {
            if (current.back() == '.')
                current.pop_back();
            out.push_back (current);
            current.clear();
        }
    }
    if (! current.empty())
        out.push_back (current);
    return out;
}

bool has (const std::string& text, const std::string& part) { return text.find (part) != std::string::npos; }

/** The Table page's sentence says the same figures as the Play line, in its own words (9.9.8's table). */
void checkSentenceAgrees (const std::string& line, const std::string& sentence, int mode)
{
    const auto n = numbersIn (line);
    INFO ("line \"" << line << "\" sentence \"" << sentence << "\"");
    if (mode == 2)
    {
        REQUIRE (n.size() >= 3);
        CHECK (has (sentence, n[0] + " per beat"));
        CHECK (has (sentence, " at " + n[2] + " bpm"));
        CHECK (has (sentence, "= " + n[1] + " steps a second"));
    }
    else
    {
        REQUIRE (n.size() >= 2);
        CHECK (has (sentence, n[0] + (mode == 1 ? " a second (" : " times a second (")));
        CHECK (has (sentence, "(" + n[1] + " ms each"));
    }
}

struct Mouse
{
    static void click (juce::Component& c, juce::ModifierKeys mods = {})
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto pos = c.getLocalBounds().getCentre().toFloat();
        const juce::MouseEvent e (source, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, juce::Time::getCurrentTime(), pos,
                                  juce::Time::getCurrentTime(), 1, false);
        c.mouseUp (e);
    }
};

void press (juce::Component& c)
{
    const auto owned = c.createAccessibilityHandler();
    REQUIRE (owned != nullptr);
    REQUIRE (owned->getActions().invoke (juce::AccessibilityActionType::press));
}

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

/** A parameter's plain value as the engine reads it (from the host-side parameter, not from the editor's mirror). */
float plain (EditorRig& rig, const juce::String& id)
{
    auto& p = rig.param (id);
    return p.convertFrom0to1 (p.getValue());
}

/** The StepSpeed of a part as the live parameters and tables of the loaded program give it (the path the Browser does not use). */
model::StepSpeed liveSpeed (EditorRig& rig, int part)
{
    const juce::String prefix = part == 0 ? "lower." : "upper.";
    model::StepSpeed s;
    s.rate = static_cast<int> (std::lround (plain (rig, prefix + "tick.rate")));
    s.freeHz = static_cast<double> (plain (rig, prefix + "tick.free_hz"));
    s.mult = static_cast<int> (std::lround (plain (rig, prefix + "tick.mult")));
    s.sync = static_cast<int> (std::lround (plain (rig, prefix + "tick.sync")));
    s.clockChoice = static_cast<int> (std::lround (plain (rig, "chip.clock")));
    s.hasTable = ! rig.proc.getPresets().currentTable (part).empty();
    return s;
}

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_e7_" + juce::Uuid().toString());
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};
} // namespace

// ---- the Play page's Table steps line -----------------------------------------------------------------------------------------

TEST_CASE ("Play page: the Table steps line says the step speed of each part in all three modes, host stopped and playing", "[bside-ui][e7shared][play][stepspeed]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& feed = rig.proc.getUiFeed();
    showPage (rig, 3, 0);
    for (int part = 0; part < 2; ++part)
    {
        const juce::String p = part == 0 ? "lower." : "upper.";
        auto& panel = panelOf (rig, part);
        INFO ("part " << part);

        // no table: the contract's wording of StepSpeedText for no table
        clearTable (rig, part);
        CHECK (panel.stepsText() == "No table");

        setTable (rig, part, bst::kArpeggio);
        rig.set ("chip.clock", 0.0f);
        rig.set (p + "tick.mult", 1.0f);
        rig.set (p + "tick.sync", 1.0f); // 12 per beat

        // Fixed rate: 985 248 cycles a second / 19 656 cycles a step
        rig.set (p + "tick.rate", 0.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Fixed rate, 50.1 per second (20.0 ms)");
        checkSentenceAgrees (panel.stepsText().toStdString(), tablePageOf (rig, part).getSpeedSentence().getText().toStdString(), 0);
        showPage (rig, 3, 0);

        // Free rate at 30 steps a second
        rig.set (p + "tick.rate", 1.0f);
        rig.set (p + "tick.free_hz", 30.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Free rate, 30.0 per second (33.3 ms)");
        checkSentenceAgrees (panel.stepsText().toStdString(), tablePageOf (rig, part).getSpeedSentence().getText().toStdString(), 1);
        showPage (rig, 3, 0);

        // Follow tempo, the host stopped: the tempo parameter in the mirror (985 248 x 60 / (128 x 12) = 38 486 cycles a step)
        feed.hostPlaying.store (false);
        rig.set (p + "tick.rate", 2.0f);
        rig.set ("arp.tempo", 128.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Follow tempo, 12 per beat (25.6 per second at 128 bpm)");
        checkSentenceAgrees (panel.stepsText().toStdString(), tablePageOf (rig, part).getSpeedSentence().getText().toStdString(), 2);
        showPage (rig, 3, 0);

        // the host plays: its tempo (from the feed), whatever arp.tempo says (985 248 x 60 / (140 x 12) = 35 187 cycles a step)
        feed.hostPlaying.store (true);
        feed.hostBpm.store (140.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Follow tempo, 12 per beat (28.0 per second at 140 bpm)");
        checkSentenceAgrees (panel.stepsText().toStdString(), tablePageOf (rig, part).getSpeedSentence().getText().toStdString(), 2);
        showPage (rig, 3, 0);
        // ... and Fixed rate and Free rate do not care for the tempo
        rig.set (p + "tick.rate", 0.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Fixed rate, 50.1 per second (20.0 ms)");
        feed.hostPlaying.store (false);
        rig.tick();
        CHECK (panel.stepsText() == "Fixed rate, 50.1 per second (20.0 ms)");

        // the multiplier and the chip clock reach the line
        rig.set (p + "tick.mult", 2.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Fixed rate x2, 100.2 per second (10.0 ms)");
        rig.set (p + "tick.mult", 1.0f);
        rig.set ("chip.clock", 1.0f);
        rig.tick();
        CHECK (panel.stepsText() == "Fixed rate, 59.8 per second (16.7 ms)"); // 1 022 727 / 17 095 cycles (the 60 Hz system's frame)
        rig.set ("chip.clock", 0.0f);
        rig.tick();

        // the line holds exactly what the Table page builds its sentence from
        auto& table = tablePageOf (rig, part);
        CHECK (model::stepSpeedPlayLine (table.stepSpeed()) == panel.stepsText().toStdString());
        showPage (rig, 3, 0);
    }
    feed.hostPlaying.store (false);
}

TEST_CASE ("Play page: the line is the Table page's StepSpeed for the same state (every field), with and without a table", "[bside-ui][e7shared][play][stepspeed]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& feed = rig.proc.getUiFeed();
    for (int part = 0; part < 2; ++part)
        for (bool withTable : { true, false })
            for (bool playing : { false, true })
            {
                const juce::String p = part == 0 ? "lower." : "upper.";
                if (withTable)
                    setTable (rig, part, bst::kArpeggio);
                else
                    clearTable (rig, part);
                feed.hostPlaying.store (playing);
                feed.hostBpm.store (133.0f);
                rig.set ("arp.tempo", 97.0f);
                rig.set (p + "tick.rate", 2.0f);
                rig.set (p + "tick.sync", 3.0f);
                rig.set (p + "tick.mult", 3.0f);
                rig.set (p + "tick.free_hz", 77.0f);
                rig.set ("chip.clock", 1.0f);
                rig.tick();
                auto& table = tablePageOf (rig, part);
                const auto& a = table.stepSpeed();
                showPage (rig, 3, 0);
                const auto& b = panelOf (rig, part).stepSpeed();
                INFO ("part " << part << " table " << withTable << " playing " << playing);
                CHECK (a.rate == b.rate);
                CHECK (a.mult == b.mult);
                CHECK (a.sync == b.sync);
                CHECK (a.clockChoice == b.clockChoice);
                CHECK (a.hostPlaying == b.hostPlaying);
                CHECK (a.hasTable == b.hasTable);
                CHECK (std::lround (a.freeHz * 100.0) == std::lround (b.freeHz * 100.0));
                CHECK (std::lround (a.bpm * 100.0) == std::lround (b.bpm * 100.0));
                CHECK (std::lround (b.bpm) == (playing ? 133 : 97));
                CHECK (panelOf (rig, part).stepsText().toStdString() == model::stepSpeedPlayLine (a));
                if (! withTable)
                    CHECK (panelOf (rig, part).stepsText() == "No table");
            }
    feed.hostPlaying.store (false);
}

TEST_CASE ("Play page: the Table page link opens the Table page for its part (mouse, keyboard, accessibility action)", "[bside-ui][e7shared][play][link]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    for (int part = 0; part < 2; ++part)
        for (int how = 0; how < 4; ++how)
        {
            showPage (rig, 3, 1 - part); // the edited part is the other one: the link names its own
            REQUIRE (rig.editor->getFrame().getPage() == 3);
            auto& link = panelOf (rig, part).getTableLink();
            INFO ("part " << part << " how " << how);
            CHECK (link.getWantsKeyboardFocus());
            switch (how)
            {
                case 0: Mouse::click (link); break;
                case 1: CHECK (link.keyPressed (juce::KeyPress (juce::KeyPress::returnKey))); break;
                case 2: CHECK (link.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey))); break;
                default: press (link); break;
            }
            rig.tick();
            CHECK (rig.editor->getFrame().getPage() == static_cast<int> (bs::ui::BSidePage::Table));
            CHECK (rig.editor->getFrame().getPart() == part);
            CHECK (rig.proc.getEditorState().part.load() == part);
        }
    // a right click (the popup-menu click) does not open it; a left click on the far left of the bar does
    showPage (rig, 3, 0);
    Mouse::click (panelOf (rig, 0).getTableLink(), juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
    rig.tick();
    CHECK (rig.editor->getFrame().getPage() == 3);
    // another key does nothing
    CHECK_FALSE (panelOf (rig, 0).getTableLink().keyPressed (juce::KeyPress ('a')));
    rig.tick();
    CHECK (rig.editor->getFrame().getPage() == 3);
}

TEST_CASE ("Play page: the line follows tick.*, a table, the tempo and the host's playing state; an unrelated write does not rebuild it", "[bside-ui][e7shared][play][follow]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& feed = rig.proc.getUiFeed();
    showPage (rig, 3, 0);
    auto& lower = panelOf (rig, 0);
    auto& upper = panelOf (rig, 1);
    setTable (rig, 0, bst::kArpeggio);
    rig.set ("lower.tick.rate", 0.0f);
    rig.tick();
    CHECK (lower.stepsText() == "Fixed rate, 50.1 per second (20.0 ms)");

    const auto rebuilt = [&] (auto&& action) {
        const int before = lower.lineRebuilds();
        action();
        rig.tick();
        return lower.lineRebuilds() - before;
    };

    // a host write of tick.rate (from another thread, as automation does), and of the others
    CHECK (rebuilt ([&] { rig.set ("lower.tick.rate", 1.0f); }) == 1);
    CHECK (lower.stepsText().startsWith ("Free rate, "));
    CHECK (rebuilt ([&] { rig.set ("lower.tick.free_hz", 100.0f); }) == 1);
    CHECK (lower.stepsText() == "Free rate, 100.0 per second (10.0 ms)");
    CHECK (rebuilt ([&] { rig.set ("lower.tick.mult", 2.0f); }) == 1);
    CHECK (rebuilt ([&] { rig.set ("lower.tick.rate", 2.0f); }) == 1);
    CHECK (rebuilt ([&] { rig.set ("lower.tick.sync", 0.0f); }) == 1);
    CHECK (rebuilt ([&] { rig.set ("chip.clock", 1.0f); }) == 1);
    // the tempo while the host is stopped: arp.tempo
    CHECK (rebuilt ([&] { rig.set ("arp.tempo", 100.0f); }) == 1);
    CHECK (lower.stepsText().contains ("at 100 bpm"));
    // ... and the host's playing state with its tempo
    CHECK (rebuilt ([&] { feed.hostBpm.store (150.0f); feed.hostPlaying.store (true); }) == 1);
    CHECK (lower.stepsText().contains ("at 150 bpm"));
    CHECK (rebuilt ([&] { feed.hostBpm.store (90.0f); }) == 1);
    CHECK (lower.stepsText().contains ("at 90 bpm"));
    // the host's playing state alone (its tempo equals the one in use, so the text stays): the line is rebuilt all the same
    (void) rebuilt ([&] { feed.hostPlaying.store (false); feed.hostBpm.store (100.0f); rig.set ("arp.tempo", 100.0f); });
    int n = rebuilt ([&] { feed.hostPlaying.store (true); });
    CHECK (n == 1);
    n = rebuilt ([&] { feed.hostPlaying.store (false); });
    CHECK (n == 1);
    feed.hostBpm.store (90.0f);
    feed.hostPlaying.store (true);
    rig.tick();
    CHECK (lower.stepsText().contains ("at 90 bpm"));
    // while the host plays, arp.tempo is not the tempo
    CHECK (rebuilt ([&] { rig.set ("arp.tempo", 111.0f); }) == 0);
    CHECK (rebuilt ([&] { feed.hostPlaying.store (false); }) == 1);
    CHECK (lower.stepsText().contains ("at 111 bpm"));
    // a table applied (the part had one: another table; the generation moves)
    n = rebuilt ([&] { setTable (rig, 0, bst::kArpeggio); });
    CHECK (n == 1);
    n = rebuilt ([&] { clearTable (rig, 0); });
    CHECK (n == 1);
    CHECK (lower.stepsText() == "No table");
    n = rebuilt ([&] { setTable (rig, 0, bst::kArpeggio); });
    CHECK (n == 1);
    CHECK (lower.stepsText().startsWith ("Follow tempo x2"));
    // a program load changes the line with the program
    const int sawSlot = slotOf (rig.proc, "Slow Saw Pad");
    const int sawRebuilds = rebuilt ([&] { (void) rig.proc.getPresets().selectProgram (sawSlot); });
    CHECK (sawRebuilds >= 1);
    CHECK (lower.stepsText() == "No table");

    // unrelated: other parameters, the other part's step speed, the other part's table, the host's tempo while stopped
    const int upperBefore = upper.lineRebuilds();
    CHECK (rebuilt ([&] { rig.set ("lower.filter.resonance", 7.0f); }) == 0);
    CHECK (rebuilt ([&] { rig.set ("lower.osc1.wave", 3.0f); }) == 0);
    CHECK (rebuilt ([&] { rig.set ("upper.tick.rate", 1.0f); }) == 0);
    n = rebuilt ([&] { setTable (rig, 1, bst::kArpeggio); });
    CHECK (n == 0);
    CHECK (rebuilt ([&] { feed.hostBpm.store (77.0f); }) == 0); // stopped: the host's tempo is not used
    CHECK (rebuilt ([&] { rig.set ("master.volume", -12.0f); }) == 0);
    CHECK (upper.lineRebuilds() > upperBefore); // the upper line did follow its own
    CHECK (upper.stepsText().startsWith ("Free rate"));
    feed.hostPlaying.store (false);

    // the tempo and the playing state matter only under Follow tempo, and are picked up when the mode becomes Follow tempo
    rig.set ("lower.tick.rate", 0.0f);
    rig.tick();
    setTable (rig, 0, bst::kArpeggio);
    rig.tick();
    CHECK (rebuilt ([&] { rig.set ("arp.tempo", 140.0f); }) == 0);
    CHECK (rebuilt ([&] { feed.hostBpm.store (170.0f); feed.hostPlaying.store (true); }) == 0);
    CHECK (rebuilt ([&] { feed.hostPlaying.store (false); }) == 0);
    CHECK (rebuilt ([&] { rig.set ("arp.tempo", 150.0f); }) == 0);
    CHECK (rebuilt ([&] { rig.set ("lower.tick.rate", 2.0f); }) == 1);
    CHECK (lower.stepsText().contains ("at 150 bpm"));
    CHECK (rebuilt ([&] { rig.set ("arp.tempo", 160.0f); }) == 1);
    CHECK (lower.stepsText().contains ("at 160 bpm"));
    CHECK (rebuilt ([&] { feed.hostPlaying.store (true); }) == 1);
    CHECK (lower.stepsText().contains ("at 170 bpm"));
    feed.hostPlaying.store (false);
}

TEST_CASE ("Play page: the line and the link are in the registry's world: roles, names, help, focus, place", "[bside-ui][e7shared][play][a11y]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    rig.editor->setSize (1360, 784);
    showPage (rig, 3, 0);
    setTable (rig, 0, bst::kArpeggio);
    const auto& reg = rig.editor->getRegistry();
    // the new line and link are no parameter bindings: the Play page still has exactly its 25 primary entries, all of its own
    {
        int playPrimaries = 0;
        for (const auto& e : reg.entries())
            if (e.page == "play" && e.placement == vs::ui::Placement::Primary)
                ++playPrimaries;
        CHECK (playPrimaries == 25);
    }
    for (int part = 0; part < 2; ++part)
    {
        auto& panel = panelOf (rig, part);
        auto& link = panel.getTableLink();
        INFO ("part " << part);
        CHECK (&panel.getStepsLine() == &link); // one component: the whole bar is the link
        // a hyperlink named with the step speed and where it leads, with the help text, focusable, taking clicks over the whole bar
        {
            const auto h = link.createAccessibilityHandler();
            REQUIRE (h != nullptr);
            CHECK (h->getRole() == juce::AccessibilityRole::hyperlink);
            CHECK (h->getTitle() == "Table steps: " + panel.stepsText() + ". Opens the Table page, " + (part == 0 ? "Lower" : "Upper") + " part");
            CHECK (link.getDescription().isNotEmpty());
            CHECK (link.getProperties()["vsHelpId"].toString() == "ui.table_steps");
            CHECK (link.getWantsKeyboardFocus());
            CHECK (link.isAccessible());
            bool onThis = false, onChildren = false;
            link.getInterceptsMouseClicks (onThis, onChildren);
            CHECK (onThis);
            // reached by Tab: in the editor's order, and in the panel's: the Level slider is followed by the link
            auto traverser = rig.editor->createFocusTraverser();
            REQUIRE (traverser != nullptr);
            bool reached = false;
            auto* c = traverser->getDefaultComponent (rig.editor.get());
            for (int guard = 0; c != nullptr && guard < 2000 && ! reached; ++guard, c = traverser->getNextComponent (c))
                reached = c == &link;
            CHECK (reached);
            juce::Component* level = nullptr;
            for (auto* child : panel.getChildren())
                if (child->getComponentID() == (part == 0 ? "lower.mix.level" : "upper.mix.level"))
                    level = child;
            REQUIRE (level != nullptr);
            CHECK (traverser->getNextComponent (level) == &link);
            CHECK (traverser->getPreviousComponent (&link) == level);
        }
        // placement: the bar is inside the panel and below every control
        const auto bar = link.getBounds();
        CHECK (panel.getLocalBounds().contains (bar));
        CHECK (bar.getWidth() >= panel.getWidth() - 30); // the link spans the whole bar: a click anywhere on it opens the Table page
        for (auto* child : panel.getChildren())
            if (child != &link && child->isVisible())
            {
                INFO (child->getTitle() << " " << child->getBounds().toString());
                CHECK_FALSE (child->getBounds().intersects (bar));
            }
    }
    // the panels' controls are the same eleven as before, each bound
    for (int part = 0; part < 2; ++part)
        for (const char* id : { "assign.mode", "assign.unison_voices", "unison.detune", "porta.time", "porta.mode", "bend.range", "mod.wheel_vibrato",
                                "vibrato.rate", "vel.volume", "mix.pan", "mix.level" })
        {
            bool found = false;
            for (const auto& e : reg.entries())
                found |= e.paramId == (part == 0 ? "lower." : "upper.") + juce::String (id) && e.placement == vs::ui::Placement::Primary;
            INFO (id);
            CHECK (found);
        }
}

TEST_CASE ("Play page: the longest line fits beside the Table page label at 75 %, 100 % and 200 % (measured in the line's own fonts)", "[bside-ui][e7shared][play][layout]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& feed = rig.proc.getUiFeed();
    showPage (rig, 3, 0);
    setTable (rig, 0, bst::kArpeggio);
    setTable (rig, 1, bst::kArpeggio);
    rig.set ("lower.tick.rate", 2.0f);
    rig.set ("lower.tick.mult", 8.0f);
    rig.set ("lower.tick.sync", 3.0f);
    feed.hostPlaying.store (true);
    feed.hostBpm.store (300.0f);
    rig.set ("chip.clock", 1.0f); // the 60 Hz clock: 1 022 727 x 60 / (300 x 48 x 8) = 533 cycles a step
    rig.tick();
    auto& panel = panelOf (rig, 0);
    CHECK (panel.stepsText() == "Follow tempo x8, 48 per beat (1918.8 per second at 300 bpm)");
    for (int scale : { 75, 100, 200 })
    {
        rig.editor->setSizePercent (scale);
        showPage (rig, 3, 0);
        for (int part = 0; part < 2; ++part)
        {
            float needed = 0.0f, available = 0.0f;
            panelOf (rig, part).measureStepsLine (needed, available);
            INFO ("scale " << scale << " part " << part << ": needs " << needed << " px, room " << available << " px");
            CHECK (needed > 150.0f); // measured something
            CHECK (needed < available);
        }
    }
    feed.hostPlaying.store (false);
}

TEST_CASE ("Play page: panels register their idle client and give it back when they are destroyed", "[bside-ui][e7shared][play][lifetime]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const int before = bs::ui::PlayPartPanels::registeredIdleClients();
    {
        EditorRig rig;
        CHECK (bs::ui::PlayPartPanels::registeredIdleClients() == before + 2);
        for (int i = 0; i < 5; ++i)
        {
            rig.editor.reset();
            CHECK (bs::ui::PlayPartPanels::registeredIdleClients() == before);
            rig.open();
            CHECK (bs::ui::PlayPartPanels::registeredIdleClients() == before + 2);
            rig.tick();
            rig.set ("lower.tick.rate", static_cast<float> (i % 3));
            rig.tick();
        }
    }
    CHECK (bs::ui::PlayPartPanels::registeredIdleClients() == before);
}

TEST_CASE ("Browser: the line shows Upper when the stored key mode is missing, as the Browser's own heard rule does", "[bside-ui][e7shared][browser][keymode]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    // a slot out of range has no stored values: NaN for the key mode
    CHECK (std::isnan (pm.slotValue (999, pm.getSchema().indexOf ("key.mode"))));
    CHECK (bs::ui::browserStepSpeedText (pm, 999) == "Lower: No table\nUpper: No table");
    // a stored Whole program shows Lower only
    for (int slot = 0; slot < pm.bankSize(); ++slot)
        if (pm.slotValue (slot, pm.getSchema().indexOf ("key.mode")) < 0.5f)
        {
            CHECK_FALSE (bs::ui::browserStepSpeedText (pm, slot).contains ("Upper"));
            break;
        }
}

// ---- the Arp + Seq note ---------------------------------------------------------------------------------------------------------

TEST_CASE ("Arp + Seq: the note line points at the Table page, for the arpeggiator's part", "[bside-ui][e7shared][arpseq]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    rig.editor->setSize (1360, 784);
    showPage (rig, 4, 0);
    auto& page = rig.editor->getArpSeqPage();
    auto* note = page.getNoteLine();
    REQUIRE (note != nullptr);
    CHECK (note->getTitle() == "Arpeggios inside a sound (its table) are timed on the Table page >");
    CHECK (note->getProperties()["vsHelpId"].toString() == "ui.table_arp_note");
    CHECK (note->getDescription().isNotEmpty());
    CHECK (note->getWantsKeyboardFocus());
    CHECK (visibleInEditor (*rig.editor, *note));
    {
        const auto h = note->createAccessibilityHandler();
        REQUIRE (h != nullptr);
        CHECK (h->getRole() == juce::AccessibilityRole::hyperlink);
    }
    // the target: Both (0) and Lower (2): the Table page of Lower; Upper (1): of Upper (mouse, keyboard, accessibility action)
    for (int how = 0; how < 3; ++how)
        for (const auto& [target, part] : { std::pair { 0.0f, 0 }, std::pair { 1.0f, 1 }, std::pair { 2.0f, 0 } })
        {
            showPage (rig, 4, 1);
            rig.set ("arp.target", target);
            rig.tick();
            INFO ("target " << target << " how " << how);
            switch (how)
            {
                case 0: Mouse::click (*note); break;
                case 1: CHECK (note->keyPressed (juce::KeyPress (juce::KeyPress::returnKey))); break;
                default: press (*note); break;
            }
            rig.tick();
            CHECK (rig.editor->getFrame().getPage() == static_cast<int> (bs::ui::BSidePage::Table));
            CHECK (rig.editor->getFrame().getPart() == part);
        }
}

// ---- the Browser's line --------------------------------------------------------------------------------------------------------

TEST_CASE ("Browser: the step speed line of every stored program of the factory bank equals the program loaded for real", "[bside-ui][e7shared][browser]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    showPage (rig, 6, 0);
    auto& browser = rig.editor->getBrowserPage();
    REQUIRE (browser.getExtraLine() != nullptr);
    CHECK (browser.getExtraLine()->getTitle() == "Step speed (table)");
    CHECK (browser.getExtraLine()->getProperties()["vsHelpId"].toString() == "ui.browser_steps");
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.bankStatus() == vs::presets::BankStatus::Factory);
    int withTable = 0, withoutTable = 0, tempo = 0, fixed = 0, free = 0, both = 0;
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        REQUIRE (pm.selectProgram (slot));
        rig.tick();
        const bool upperShown = plain (rig, "key.mode") >= 0.5f;
        const auto lower = liveSpeed (rig, 0);
        const auto upper = liveSpeed (rig, 1);
        const auto text = [] (const model::StepSpeed& s) { return juce::String (model::stepSpeedBrowserLine (s)); };
        const juce::String expected = upperShown ? "Lower: " + text (lower) + "\nUpper: " + text (upper) : text (lower);
        browser.selectSlot (slot);
        INFO ("slot " << slot << " " << pm.programName (slot));
        CHECK (browser.extraLineText() == expected);
        CHECK_FALSE (browser.extraLineText().contains (" ms"));
        if (lower.rate == 2 && lower.hasTable)
        {
            CHECK_FALSE (browser.extraLineText().contains ("bpm"));
            CHECK_FALSE (text (lower).contains ("per second")); // Follow tempo: no figures
        }
        (lower.hasTable ? withTable : withoutTable)++;
        if (lower.hasTable)
            (lower.rate == 2 ? tempo : lower.rate == 1 ? free : fixed)++;
        both += upperShown ? 1 : 0;
    }
    INFO ("with table " << withTable << ", without " << withoutTable << ", tempo " << tempo << ", free " << free << ", fixed " << fixed
                       << ", upper shown " << both);
    CHECK (withTable > 0);
    CHECK (withoutTable > 0);
    CHECK (tempo > 0);
    CHECK (fixed > 0);
}

TEST_CASE ("Browser: the line of a user bank's stored programs, from the stored values", "[bside-ui][e7shared][browser][userbank]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    TempDir temp;
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    pm.setLocations ({ temp.dir });
    REQUIRE (pm.saveBankFile (temp.dir.getChildFile ("Banks").getChildFile ("e7.bsbank"), "E7 Bank").isEmpty());
    rig.tick();
    REQUIRE (pm.bankStatus() == vs::presets::BankStatus::User);
    showPage (rig, 6, 0);
    auto& browser = rig.editor->getBrowserPage();

    // slot 3: Lower has a Free rate table, Whole mode: one line
    REQUIRE (pm.selectProgram (3));
    rig.set ("key.mode", 0.0f);
    setTable (rig, 0, bst::kArpeggio);
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.free_hz", 30.0f);
    rig.set ("chip.clock", 0.0f);
    rig.tick();
    REQUIRE (pm.storeInBank (3).isEmpty());
    // slot 4: Follow tempo x2 at 12 per beat on Lower, Upper with no table, Dual: two lines
    REQUIRE (pm.selectProgram (4));
    rig.set ("key.mode", 1.0f);
    setTable (rig, 0, bst::kArpeggio);
    clearTable (rig, 1);
    rig.set ("lower.tick.rate", 2.0f);
    rig.set ("lower.tick.sync", 1.0f);
    rig.set ("lower.tick.mult", 2.0f);
    rig.tick();
    REQUIRE (pm.storeInBank (4).isEmpty());
    // slot 5: Fixed rate on both tones, the 60 per second clock, Split
    REQUIRE (pm.selectProgram (5));
    rig.set ("key.mode", 2.0f);
    setTable (rig, 0, bst::kArpeggio);
    setTable (rig, 1, bst::kArpeggio);
    rig.set ("lower.tick.rate", 0.0f);
    rig.set ("upper.tick.rate", 1.0f);
    rig.set ("upper.tick.free_hz", 400.0f);
    rig.set ("chip.clock", 1.0f);
    rig.tick();
    REQUIRE (pm.storeInBank (5).isEmpty());
    // slot 6: no table at all
    REQUIRE (pm.selectProgram (6));
    rig.set ("key.mode", 0.0f);
    clearTable (rig, 0);
    clearTable (rig, 1);
    rig.tick();
    REQUIRE (pm.storeInBank (6).isEmpty());

    // load another program so that nothing of the above is "current" for the page
    REQUIRE (pm.selectProgram (0));
    rig.tick();

    browser.selectSlot (3);
    CHECK (browser.extraLineText() == "Free rate, 30.0 per second");
    browser.selectSlot (4);
    CHECK (browser.extraLineText() == "Lower: Follow tempo x2, 12 per beat\nUpper: No table");
    browser.selectSlot (5);
    {
        const auto text = browser.extraLineText().toStdString();
        INFO (text);
        CHECK (text == "Lower: Fixed rate, 59.8 per second\nUpper: Free rate, 400.0 per second");
        CHECK_FALSE (has (text, " ms"));
    }
    browser.selectSlot (6);
    CHECK (browser.extraLineText() == "No table");
    browser.selectSlot (1);
    CHECK (browser.extraLineText().isNotEmpty());
    // no figures under Follow tempo, in any stored program of this bank
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        browser.selectSlot (slot);
        const auto t = browser.extraLineText().toStdString();
        if (has (t, "Follow tempo"))
        {
            INFO ("slot " << slot << ": " << t);
            CHECK_FALSE (has (t, "bpm"));
            CHECK_FALSE (has (t, "Follow tempo, 12 per beat (") );
        }
    }
    // the line follows a stored change: slot 6 gets a table and is stored again
    REQUIRE (pm.selectProgram (6));
    setTable (rig, 0, bst::kArpeggio);
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.free_hz", 50.0f);
    rig.tick();
    browser.selectSlot (6);
    CHECK (browser.extraLineText() == "No table"); // not stored yet: the stored program is shown
    REQUIRE (pm.storeInBank (6).isEmpty());
    rig.tick();
    CHECK (browser.extraLineText() == "Free rate, 50.0 per second");
}

// ---- paint allocations ---------------------------------------------------------------------------------------------------------

TEST_CASE ("Shared pages: the Table steps line, its link, the note line and the Browser line allocate nothing while painting", "[bside-ui][e7shared][paint]")
{
#if VS_SEQ_COUNT_ALLOCATIONS
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    vs::itest::NullGraphicsContext context;
    juce::Graphics g (context);
    setTable (rig, 0, bst::kArpeggio);
    const auto paintCounted = [&] (juce::Component& c, const char* what) {
        c.paint (g); // warm-up
        int counts[3];
        for (int& n : counts)
        {
            vs::seq::test::AllocationCounter counter;
            c.paint (g);
            n = counter.count();
        }
        INFO (what << ": " << counts[0] << " " << counts[1] << " " << counts[2]);
        CHECK (counts[1] == 0);
        CHECK (counts[2] == 0);
    };
    showPage (rig, 3, 0);
    for (int rate = 0; rate < 3; ++rate)
        for (int part = 0; part < 2; ++part)
        {
            rig.set (juce::String (part == 0 ? "lower." : "upper.") + "tick.rate", static_cast<float> (rate));
            rig.tick();
            paintCounted (panelOf (rig, part).getStepsLine(), "Table steps line");
            paintCounted (panelOf (rig, part).getTableLink(), "Table page link");
            panelOf (rig, part).getTableLink().grabKeyboardFocus();
            paintCounted (panelOf (rig, part).getTableLink(), "Table page link, focused");
        }
    showPage (rig, 4, 0);
    paintCounted (*rig.editor->getArpSeqPage().getNoteLine(), "Arp + Seq note line");
    showPage (rig, 6, 0);
    rig.editor->getBrowserPage().selectSlot (2);
    paintCounted (*rig.editor->getBrowserPage().getExtraLine(), "Browser line");
#else
    SKIP ("allocation counting is not available in this build");
#endif
}

// ---- screenshots (hidden) -------------------------------------------------------------------------------------------------------

TEST_CASE ("Shared pages shots: Play in the three step speeds, Arp + Seq, Browser", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    EditorRig rig;
    const auto shoot = [&] (const juce::String& name, int page, int part, int scale) {
        rig.editor->setSizePercent (scale);
        showPage (rig, page, part);
        rig.tick();
        const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
        const auto file = out.getChildFile ("e7_" + name + "_" + juce::String (scale) + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        REQUIRE (stream.openedOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
    };
    // Lower: an arpeggio program; Upper: a sound without a table
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    clearTable (rig, 1);
    rig.set ("key.mode", 1.0f);
    rig.set ("arp.tempo", 128.0f);
    for (int mode = 0; mode < 3; ++mode)
    {
        rig.set ("lower.tick.rate", static_cast<float> (mode));
        rig.set ("lower.tick.free_hz", 30.0f);
        rig.set ("lower.tick.sync", 1.0f);
        rig.tick();
        const juce::String name = juce::String ("play_") + (mode == 0 ? "fixed" : mode == 1 ? "free" : "tempo");
        shoot (name, 3, 0, 100);
        if (mode == 0)
        {
            shoot (name, 3, 0, 75);
            shoot (name, 3, 0, 200);
        }
    }
    // the longest text, and both parts with a table
    setTable (rig, 1, bst::kArpeggio);
    rig.set ("lower.tick.mult", 8.0f);
    rig.set ("lower.tick.sync", 3.0f);
    rig.set ("arp.tempo", 127.5f);
    rig.set ("upper.tick.rate", 2.0f);
    rig.tick();
    shoot ("play_longest", 3, 0, 100);
    shoot ("play_longest", 3, 0, 75);
    shoot ("arpseq", 4, 0, 100);
    rig.set ("arp.mode", 1.0f);
    shoot ("arpseq_arp", 4, 0, 100);
    shoot ("effects", 5, 0, 100);
    // Browser: a program with a table, one without
    auto& browser = rig.editor->getBrowserPage();
    browser.selectSlot (slotOf (rig.proc, "Major Steps"));
    shoot ("browser_table", 6, 0, 100);
    browser.selectSlot (slotOf (rig.proc, "Slow Saw Pad"));
    shoot ("browser_no_table", 6, 0, 100);
    // a program with both tones shown and a table on Upper
    auto& pm = rig.proc.getPresets();
    for (int slot = 0; slot < pm.bankSize(); ++slot)
        if (pm.slotHasTable (slot, 0) && pm.slotHasTable (slot, 1))
        {
            browser.selectSlot (slot);
            shoot ("browser_two_tables", 6, 0, 100);
            break;
        }
    browser.selectSlot (slotOf (rig.proc, "Major Steps"));
    shoot ("browser_table", 6, 0, 75);
}
