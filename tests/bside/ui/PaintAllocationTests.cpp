// Paint allocations of B-Side's whole editor (docs/architecture.md 9.5, 9.9.10): every component of every page, both parts,
// painted through a context that draws nothing, allocates nothing of our own. The walk covers a component added by a later
// step without anyone remembering to add it; JUCE's own widgets (buttons, labels, text editors, and the code editor of the
// Table text, E6) are listed and not asserted: their drawing is the look-and-feel's (or JUCE's, by type name). The marks of 9.9.7
// (MarkLine, the badge's hover area) are measured with a table on both parts.

#include <catch2/catch_test_macros.hpp>

#include "../../support/ui/NullGraphicsContext.h"
#include "BSideEditorRig.h"
#include "common/ui/controls/Slider.h"

#include <set>

using namespace bs::itest;
using namespace vs::itest;
namespace ui = vs::ui;

#if VS_SEQ_COUNT_ALLOCATIONS
namespace
{
/** JUCE's own widgets (and what they contain): painted by the look-and-feel, not our code. A class of JUCE's own has the
    juce namespace in its name; ours never does (a component of ours derived from a JUCE class is measured). */
bool isJuceWidget (const juce::Component& c)
{
    return typeNameOf (c).contains ("juce");
}

/** Allocations of two paints of `c` after a warm-up, or the first count when they differ (`stable` false). */
int allocationsOf (juce::Component& c, NullGraphicsContext& context, bool& stable)
{
    juce::Graphics g (context);
    const auto paintIt = [&] {
        c.paint (g);
        c.paintOverChildren (g);
    };
    paintIt(); // warm-up: lazily made things are not paint()'s own
    int counts[3];
    for (int& n : counts)
    {
        vs::seq::test::AllocationCounter counter;
        paintIt();
        n = counter.count();
    }
    stable = counts[0] == counts[1] && counts[1] == counts[2];
    return counts[0];
}

struct Walked
{
    int components = 0, measured = 0, juceOwn = 0;
    std::set<std::string> types;
};

void measurePage (EditorRig& rig, Walked& walked, const juce::String& state)
{
    NullGraphicsContext context;
    forEachVisible (*rig.editor, [&] (juce::Component& c) {
        ++walked.components;
        if (isJuceWidget (c))
        {
            ++walked.juceOwn;
            return;
        }
        for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
            if (isJuceWidget (*p))
                return;
        // The one known exception (9.1.5): the dashed outline of the external-change marker is built in paint() while a
        // marker shows. The test lets that window pass before it measures and fails if a marker is still showing.
        if (auto* bound = dynamic_cast<ui::BoundComponent*> (&c))
            CHECK (bound->getMarkerAlpha() <= 0.0f);
        ++walked.measured;
        walked.types.insert (typeNameOf (c).toStdString());
        for (const bool focused : { false, true })
        {
            if (focused)
            {
                if (! c.getWantsKeyboardFocus())
                    continue;
                c.grabKeyboardFocus();
            }
            bool stable = false;
            const int n = allocationsOf (c, context, stable);
            INFO (state << ", " << typeNameOf (c) << " \"" << c.getComponentID() << "\" \"" << c.getTitle() << "\"" << (focused ? ", focused" : "")
                        << ": " << n << " allocations per paint");
            CHECK (stable);
            CHECK (n == 0);
        }
    });
}
} // namespace

TEST_CASE ("Paint allocations: no component of any B-Side page builds a string, path or font while painting", "[ui][alloc][paint][allpages][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    Walked walked;

    const auto sweep = [&] (const juce::String& state) {
        for (const auto& [page, part] : allPages())
        {
            showPage (rig, page, part);
            rig.tick (2200.0); // the library draws a dashed marker (and allocates) for 2 s after a change from outside
            rig.tick (100.0);
            measurePage (rig, walked, state + ", page " + juce::String (page) + " part " + juce::String (part));
        }
    };

    sweep ("defaults");

    // A busy state: Split, an arpeggio and a sequencer step, all effects on, both parts' waves, filters and clocks changed,
    // so the branches that draw only in those states are reached.
    rig.set ("key.mode", 2.0f);
    rig.set ("arp.mode", 1.0f);
    rig.set ("seq.step03.type", 1.0f);
    rig.set ("fx.chorus.mode", 1.0f);
    rig.set ("fx.delay.level", 0.4f);
    rig.set ("fx.reverb.level", 0.4f);
    rig.set ("lower.osc1.wave", 8.0f);
    rig.set ("lower.osc2.wave", 1.0f);
    rig.set ("lower.osc3.filter", 0.0f);
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("upper.tick.rate", 2.0f);
    rig.set ("upper.assign.mode", 1.0f);
    rig.set ("upper.porta.time", 0.5f);
    sweep ("busy, arpeggiator");
    rig.set ("arp.mode", 2.0f);
    sweep ("busy, sequencer");

    // Marks showing on both parts (9.9.7): a table that writes every lane, so every mark line, badge and badge hover area is drawn,
    // with values the table first sets later ("from step N"), a fixed pitch that then follows the key and a sync bit that moves.
    for (int part = 0; part < 2; ++part)
        REQUIRE (rig.proc.getPresets()
                     .setTable (part, { "bside-table 1", "[wave1]", "    adsr 0 9 a 9, wave noise+pulse+gate =C#5", "    wave pulse+gate +0",
                                        "[wave2]", "l:", "    wave saw+gate", "    wave saw+sync+gate", "    jump l",
                                        "[wave3]", "    gate on ticks 4", "    wave tri+saw+pulse+test+ring+gate =D5", "    adsr f f f f",
                                        "[pulse1]", "    sweep +40 x8", "[pulse2]", "    pingpong 100 900 20", "[pulse3]", "    set 2048",
                                        "[filter]", "    cutoff 2047, res 12, mode lp+bp+hp, route 13, volume 9", "    sweep -4 x60" })
                     .isEmpty());
    sweep ("marks on both parts");

    // The popover, the hover help and the help bubble are on top of the page: measured over every page.
    {
        auto& frame = rig.editor->getFrame();
        for (const auto& [page, part] : allPages())
        {
            showPage (rig, page, part);
            frame.openOutputPopover();
            frame.hoverHelp (&frame.getMasterSlider());
            frame.getHelpBubble().showFor ("A help bubble: a few sentences long enough to wrap onto a second and a third line inside its box.",
                                           frame.getLocalArea (&frame.getMasterSlider(), frame.getMasterSlider().getLocalBounds()),
                                           frame.getLocalBounds().reduced (4));
            REQUIRE (frame.getHelpBubble().isVisible());
            rig.tick (2200.0);
            rig.tick (100.0);
            measurePage (rig, walked, "popover open, help bubble shown, hover, page " + juce::String (page) + " part " + juce::String (part));
            frame.closeOutputPopover();
        }
    }

    for (const char* name : { "Slider", "SegmentedSwitch", "Toggle", "Panel", "KeyboardStrip", "StepGrid", "ProgramGrid", "ChipStrip", "PageRail", "ProductBlock",
                              "PartSwitch", "OutputMeter", "HelpLine", "HelpBubble", "OutputPopover", "OscillatorsPage", "FilterChipPage",
                              "TablePage", "BSidePlayPage", "PlayPartPanels", "PianoRollView", "MarkLine", "MarkHover" })
    {
        bool found = false;
        for (const auto& t : walked.types)
            found |= juce::String (t).contains (name);
        INFO ("class " << name << " was not reached by the walk");
        CHECK (found);
    }
    INFO (walked.components << " components visited, " << walked.measured << " measured, " << walked.juceOwn << " JUCE widgets skipped");
    CHECK (walked.measured > 200);
}
#endif
