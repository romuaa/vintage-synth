// The shared editor hooks for a second instrument (docs/architecture.md 9.9.1, E1a), on Vintage's editor
// where they are never set by the product: KeyboardPanel's caption, the Arp + Seq note line, the Browser's
// extra line, BoundComponent's override mark and text dependency, SegmentedSwitch's rows. Each test first
// shows that the unset hook leaves the page as it is (no component), then what the set hook does.

#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "../support/ui/ComponentWalk.h"
#include "../support/ui/NullGraphicsContext.h"
#include "EditorRig.h"
#include "common/ui/pages/ArpSeqPage.h"
#include "common/ui/pages/BrowserPage.h"
#include "common/ui/pages/KeyboardPanel.h"
#include "vintage/ui/PlayPage.h"

using namespace vs;
using namespace vs::itest;

namespace
{
bool near (float a, float b) { return std::abs (a - b) < 0.001f; }

int countChildren (juce::Component& root)
{
    int n = 0;
    forEachVisible (root, [&] (juce::Component&) { ++n; });
    return n;
}

/** A bound control that counts how often it prepared its drawing (refresh -> valueChanged). */
class Probe final : public ui::BoundComponent
{
public:
    Probe (ui::UiContext& c, const juce::String& id) : ui::BoundComponent (c, id, "Probe", -1, "Probe") {}
    int refreshes = 0;

private:
    void valueChanged() override { ++refreshes; }
};

/** A context of its own (mirror and registry) over the rig's processor, with the editor's theme and help. */
struct OwnContext
{
    explicit OwnContext (EditorRig& rig)
        : mirror (rig.proc), ctx { mirror, rig.editor->getTheme(), registry, rig.editor->getHelpTexts() }
    {
    }
    ui::ParamMirror mirror;
    ui::ControlRegistry registry;
    ui::UiContext ctx;
};
} // namespace

TEST_CASE ("Shared hooks: the Play page's keyboard layout panel is the shared KeyboardPanel with Vintage's caption", "[ui][hooks]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& play = rig.editor->getPlayPage();
    auto& panel = play.getKeyboardPanel();
    CHECK (panel.getTitle() == "Keyboard layout");
    CHECK (panel.getParentComponent() == &play);
    CHECK (&play.getStrip() == &panel.getStrip());
    CHECK (&play.getModeSwitch() == &panel.getModeSwitch());
    CHECK (&play.getBalance() == &panel.getBalance());
    CHECK (panel.getCaption() == ui::KeyboardPanel::defaultCaption());
    CHECK (ui::PlayPage::sentenceFor (1) == ui::KeyboardPanel::sentenceFor (1));

    rig.set ("key.mode", 1.0f);
    rig.tick();
    CHECK (play.modeSentence().startsWith ("Dual"));
    CHECK (panel.modeSentence() == play.modeSentence());

    panel.setCaption ("Another caption.");
    CHECK (panel.getCaption() == "Another caption.");
}

TEST_CASE ("Shared hooks: the Arp + Seq note line is made only when set and opens its page for the arpeggiator's part", "[ui][hooks]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = rig.editor->getArpSeqPage();
    CHECK (page.getNoteLine() == nullptr);
    const int before = countChildren (page);
    page.openNoteTarget(); // unset: does nothing
    CHECK (rig.proc.getEditorState().page.load() == 0);

    page.setNoteLine ("Somewhere else >", 2, "ui.arp_preview");
    auto* note = page.getNoteLine();
    REQUIRE (note != nullptr);
    CHECK (countChildren (page) == before + 1);
    CHECK (note->isVisible());
    CHECK (note->getParentComponent() == &page);
    CHECK (note->getTitle() == "Somewhere else >");
    CHECK (note->getWantsKeyboardFocus());
    CHECK (note->getBounds() == juce::Rectangle<int> (816, 80, 420, 26));
    CHECK (page.getLocalBounds().contains (note->getBounds()));
    {
        const auto owned = note->createAccessibilityHandler();
        REQUIRE (owned != nullptr);
        CHECK (owned->getRole() == juce::AccessibilityRole::hyperlink);
    }

    // Upper: opens page 2 for Upper; Both (the default) and Lower: for Lower.
    rig.set ("arp.target", 1.0f);
    rig.tick();
    page.openNoteTarget();
    CHECK (rig.proc.getEditorState().page.load() == 2);
    CHECK (rig.proc.getEditorState().part.load() == 1);
    rig.tick();
    CHECK (rig.editor->getFrame().getPage() == 2);
    CHECK (rig.editor->getFrame().getPart() == 1);

    rig.editor->selectPage (4, 1);
    rig.set ("arp.target", 2.0f);
    rig.tick();
    page.openNoteTarget();
    CHECK (rig.proc.getEditorState().page.load() == 2);
    CHECK (rig.proc.getEditorState().part.load() == 0);
}

TEST_CASE ("Shared hooks: the Browser's extra line is made only when set, follows the selection and fits the panel", "[ui][hooks]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = rig.editor->getBrowserPage();
    CHECK (page.getExtraLine() == nullptr);
    CHECK (page.extraLineText().isEmpty());
    const int before = countChildren (page);

    page.setExtraLine ("Caption", [] (int slot) { return "Slot " + juce::String (slot); }, "ui.program_cell");
    auto* line = page.getExtraLine();
    REQUIRE (line != nullptr);
    CHECK (countChildren (page) == before + 1);
    CHECK (line->getTitle() == "Caption");
    CHECK (page.extraLineText() == "Slot " + juce::String (page.selectedSlot()));
    page.selectSlot (5);
    CHECK (page.extraLineText() == "Slot 5");
    CHECK (line->getDescription() == "Slot 5");

    // Every control of the selected-program panel stays inside it, and none overlaps another.
    auto* panel = line->getParentComponent();
    REQUIRE (panel != nullptr);
    std::vector<juce::Rectangle<int>> boxes;
    for (auto* c : panel->getChildren())
        if (c->isVisible() && ! c->getBounds().isEmpty())
        {
            INFO (c->getTitle() << " " << c->getBounds().toString());
            CHECK (panel->getLocalBounds().contains (c->getBounds()));
            boxes.push_back (c->getBounds());
        }
    for (size_t i = 0; i < boxes.size(); ++i)
        for (size_t j = i + 1; j < boxes.size(); ++j)
        {
            INFO (boxes[i].toString() << " and " << boxes[j].toString());
            CHECK_FALSE (boxes[i].intersects (boxes[j]));
        }
}

TEST_CASE ("Shared hooks: the override mark is display only and its description survives the inactive state", "[ui][hooks]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    OwnContext own (rig);
    Probe probe (own.ctx, "mix.balance");
    probe.setSize (300, 40);
    const auto help = probe.getDescription();
    CHECK_FALSE (probe.hasOverrideMark());

    NullGraphicsContext context;
    juce::Graphics g (context);
    int calls = context.calls;
    probe.paintOverChildren (g);
    CHECK (context.calls == calls); // unset: nothing drawn

    probe.setOverrideMark ("table: 40 %");
    CHECK (probe.hasOverrideMark());
    CHECK (probe.getOverrideCaption() == "table: 40 %");
    CHECK (probe.getDescription().startsWith (help));
    CHECK (probe.getDescription().contains ("table: 40 %"));
    calls = context.calls;
    probe.paintOverChildren (g);
    CHECK (context.calls > calls);

    probe.setInactive (true);
    CHECK (probe.getDescription().contains ("table: 40 %"));
    CHECK (probe.getDescription().endsWith ("(no effect in this mode)"));
    probe.setOverrideMark ("table: 50 %");
    CHECK_FALSE (probe.getDescription().contains ("40 %"));
    CHECK (probe.getDescription().contains ("table: 50 %"));
    CHECK (probe.getDescription().endsWith ("(no effect in this mode)"));
    probe.setInactive (false);
    CHECK (probe.getDescription().contains ("table: 50 %"));
    probe.clearOverrideMark();
    CHECK_FALSE (probe.hasOverrideMark());
    CHECK (probe.getDescription() == help);
    calls = context.calls;
    probe.paintOverChildren (g);
    CHECK (context.calls == calls);

#if VS_SEQ_COUNT_ALLOCATIONS
    probe.setOverrideMark ("table: 60 %");
    probe.setSize (200, 40); // laid out again on resize, not while painting
    probe.paintOverChildren (g);
    vs::seq::test::AllocationCounter counter;
    probe.paintOverChildren (g);
    CHECK (counter.count() == 0);
#endif
}

TEST_CASE ("Shared hooks: a text dependency refreshes the control when the other parameter changes", "[ui][hooks]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    OwnContext own (rig);
    Probe probe (own.ctx, "mix.balance");
    own.mirror.tick (1000.0);
    const int start = probe.refreshes;

    rig.set ("key.mode", 1.0f);
    own.mirror.tick (1020.0);
    CHECK (probe.refreshes == start); // no dependency: another parameter does not concern it

    probe.addTextDependency (own.mirror.indexOf ("key.mode"));
    probe.addTextDependency (own.mirror.indexOf ("key.mode")); // twice is once
    rig.set ("key.mode", 2.0f);
    own.mirror.tick (1040.0);
    CHECK (probe.refreshes == start + 1);
    CHECK (probe.getMarkerAlpha() <= 0.0f); // the external-change marker is its own parameter's only

    rig.set ("mix.balance", 0.3f);
    own.mirror.tick (1060.0);
    CHECK (probe.refreshes > start + 1); // its own parameter: as always (the marker may refresh it again)
}

TEST_CASE ("Shared hooks: a segmented switch in rows keeps its order and stays one row by default", "[ui][hooks]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    OwnContext own (rig);
    ui::SegmentedSwitch one (own.ctx, "key.mode", "Mode", -1);
    ui::SegmentedSwitch rows (own.ctx, "key.mode", "Mode", -1);
    for (auto* s : { &one, &rows })
        s->setSize (300, ui::metrics::kLabelRow + 2 * ui::metrics::kSegment + 4);
    CHECK (one.numRows() == 1);
    const auto a0 = one.segmentBounds (0), a2 = one.segmentBounds (2);
    CHECK (near (a0.getY(), a2.getY()));
    CHECK (a2.getX() > a0.getX());

    rows.setRowLayout ({ 2, 1 });
    CHECK (rows.numRows() == 2);
    const auto r0 = rows.segmentBounds (0), r1 = rows.segmentBounds (1), r2 = rows.segmentBounds (2);
    CHECK (near (r0.getY(), r1.getY()));
    CHECK (r1.getX() > r0.getX());
    CHECK (r2.getY() >= r0.getBottom() + 4.0f); // the second row, below the gap
    CHECK (near (r2.getX(), r0.getX()));
    CHECK (r2.getWidth() > r0.getWidth()); // one segment fills its row
    CHECK (rows.getLocalBounds().toFloat().contains (r2));

    NullGraphicsContext context;
    juce::Graphics g (context);
    const int calls = context.calls;
    rows.paint (g);
    CHECK (context.calls > calls);

    rows.setRowLayout ({});
    CHECK (rows.numRows() == 1);
    CHECK (rows.segmentBounds (2).toNearestInt() == one.segmentBounds (2).toNearestInt());
}
