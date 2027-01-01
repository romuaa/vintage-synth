// Accessibility and keyboard inventory of B-Side's editor (docs/architecture.md 9.2.5, 9.9.10): walks the whole component
// tree on every page and fails for any component that takes mouse clicks but has no accessibility handler with a role and a
// non-empty name, or cannot take keyboard focus, or cannot be reached by walking the focus order (Tab). Pure display
// components and containers are listed with a reason. Every control of the 204 parameters is one of the keyboard targets.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/params/PartMappings.h"
#include "bside/ui/FilterChipPage.h"
#include "bside/ui/OscillatorsPage.h"
#include "bside/ui/RoutingView.h"
#include "../../support/ui/SaveWindowStates.h"
#include "common/ui/SaveWindow.h"

#include <set>

using namespace bs::itest;
using namespace vs::itest;
namespace ui = vs::ui;

namespace
{
enum class Kind
{
    Container,   // takes clicks only to pass them on or to dismiss: its children are the interactive things and are checked themselves
    Alternative, // takes clicks for the mouse only; the keyboard has another control that does the same
    Display      // shows something and has an accessibility handler with a name, but no action: no focus needed
};

struct Allowed
{
    const char* typeName; // the class's own name (not its enclosing classes)
    Kind kind;
    bool needsFocusableChild; // Container only: the component must contain at least one keyboard target (its handles, buttons, text)
    const char* reason;
};

const Allowed kAllowList[] {
    { "BSideEditor", Kind::Container, false, "the editor window: the frame and the pages inside it are checked" },
    { "EditorFrame", Kind::Container, false, "the frame takes clicks only for the hover help; every control in it is checked" },
    { "OscillatorsPage", Kind::Container, false, "a page: its controls are checked" },
    { "FilterChipPage", Kind::Container, false, "a page: its controls are checked" },
    { "TablePage", Kind::Container, false, "a page: its controls are checked" },
    { "BSidePlayPage", Kind::Container, false, "a page: its controls are checked" },
    { "ArpSeqPage", Kind::Container, false, "a page: its controls are checked" },
    { "EffectsPage", Kind::Container, false, "a page: its controls are checked" },
    { "BrowserPage", Kind::Container, false, "a page: its controls are checked" },
    { "PageRail", Kind::Container, false, "groups the page buttons, each checked" },
    { "PresetBar", Kind::Container, false, "the bar groups the preset buttons, each checked" },
    { "StepGrid", Kind::Container, false, "its pitch and velocity bars, Rest/Tie toggles and length flag are the focus targets and are checked" },
    { "StepTypeToggle", Kind::Container, false, "its two buttons (Rest, Tie) are the focus targets and are checked" },
    { "ResponseCurveView", Kind::Container, true, "a graph: its handles are the focus targets and are checked" },
    { "EnvelopeView", Kind::Container, true, "a graph: its handles are the focus targets and are checked" },
    { "DelayView", Kind::Container, false, "a graph: its handles are the focus targets and are checked" },
    { "ReverbView", Kind::Container, false, "a graph: its handles are the focus targets and are checked" },
    { "ChorusView", Kind::Display, false, "a picture of the chorus (role image, text summary); its handle, if any, is checked" },
    { "ScopeView", Kind::Display, false, "oscilloscope picture (role image, named by the waveform); nothing to operate" },
    { "PianoRollView", Kind::Display, false, "the arpeggio preview (role image with a text summary of the notes); nothing to operate" },
    { "OutputMeter", Kind::Display, false, "level meter (progress bar with the level as its value); its click opens the output settings, which the LIMIT button and the arrow button open from the keyboard" },
    { "ResizableCornerComponent", Kind::Alternative, false, "the corner resize grip is for the mouse; the Size button and its menu set the same sizes from the keyboard" },
    { "OutputPopover", Kind::Container, false, "the output settings dialog: its controls are checked, Esc closes it" },
    { "Scrim", Kind::Container, false, "hidden from accessibility; a click outside the open output settings closes them, Esc does the same from the keyboard" },
    { "PlayPartPanels", Kind::Container, false, "a panel of the Play page: its controls are checked" },
    { "CurrentLine", Kind::Display, false, "the Browser's Current program line (static text named by its sentence, help on hover); nothing to operate" },
    { "SaveWindow", Kind::Container, false, "the Save window (role dialog): its name field, radios, program list and buttons are checked; Esc closes it" },
    { "Label", Kind::Container, false, "the text inside the Save window's program list (a combo box): the list itself is the target and is checked" },
    { "ExtraLine", Kind::Display, false, "E7: the Browser's step speed line (static text with a name, help on hover); nothing to operate" },
    // ---- Entries for the classes of the later steps (9.9.12): none is a blanket exemption, each says what is still required. ----
    // E3: B-Side's ScopeView (above, Display: role and name required) and EnvelopeView (above, Container) are the shared classes; the
    //     envelope's four handles are GraphHandles and are checked as keyboard targets.
    // E4: the filter picture is the shared ResponseCurveView (above): its cutoff handle is checked. RoutingView and FilterModeToggles are
    //     containers whose controls are checked: at least one keyboard target inside each is required.
    { "RoutingView", Kind::Container, true, "E4: the routing picture; its four oscN.filter / osc3.mute switches are checked targets (role, name, focus, Tab)" },
    { "FilterModeToggles", Kind::Container, true, "E4: three toggle buttons are the targets (checked: role, name, checked state, focus, Tab); the group itself takes no keys" },
    // E5: the timeline is display only: it needs a handler with a role and a non-empty name (the summary text), no focus.
    { "TableTimelineView", Kind::Display, false, "E5: picture of what the table plays (role image, text summary required); nothing to operate" },
    // E6: the text editor groups JUCE's code editor and our overlay and buttons; at least one keyboard target inside is required. The code
    //     editor itself (CodeEditorComponent) is NOT listed: it must have a role, a name, keyboard focus and be reached by Tab. Its
    //     scroll bars are JUCE's and mouse-only: the keys scroll the text (arrows, Page Up/Down, Home, End).
    { "TableTextEditor", Kind::Container, true, "E6: the editor panel; the code editor and the Apply, Revert and Clear buttons are the checked targets" },
    { "ScrollBar", Kind::Alternative, false, "E6: JUCE's scroll bars inside the code editor: mouse only, the keyboard scrolls the same text" },
    // E8: the "set by table" marks (9.9.7). The caption line under a control is static text (role and name required); the area over
    //     a control's badge only shows the mark's help on hover and passes clicks on to the control, whose description carries the mark.
    { "MarkLine", Kind::Display, false, "E8: a mark's caption line (static text with a name, help on hover); nothing to operate" },
    { "MarkHover", Kind::Alternative, false, "E8: the hover area over a mark's badge (help for the mouse); the control's own description has the mark" },
};

const Allowed* allowedFor (const juce::Component& c)
{
    const auto name = classNameOf (c);
    for (const auto& a : kAllowList)
        if (name == a.typeName)
            return &a;
    return nullptr;
}

bool takesClicks (const juce::Component& c)
{
    bool onThis = false, onChildren = false;
    c.getInterceptsMouseClicks (onThis, onChildren);
    return onThis && c.isEnabled();
}

/** The components the Tab key visits, starting from the editor's default component. A dialog that keeps the focus
    inside it (a focus container: the Save window) is walked from its own first control: Tab cycles through it. */
std::set<const juce::Component*> focusOrder (juce::Component& root)
{
    std::set<const juce::Component*> visited;
    const auto walk = [&visited] (juce::Component& container) {
        auto traverser = container.createFocusTraverser();
        REQUIRE (traverser != nullptr);
        auto* c = traverser->getDefaultComponent (&container);
        for (int guard = 0; c != nullptr && guard < 2000 && visited.insert (c).second; ++guard)
            c = traverser->getNextComponent (c);
    };
    walk (root);
    forEachVisible (root, [&] (juce::Component& c) {
        if (&c != &root && c.isFocusContainer())
            walk (c);
    });
    return visited;
}

struct Counts
{
    int clickable = 0, containers = 0, displays = 0, targets = 0, nameBlocks = 0;
    std::set<std::string> targetTypes;
};

void inspect (EditorRig& rig, Counts& counts, const juce::String& where)
{
    const auto order = focusOrder (*rig.editor);
    int nameBlocks = 0;
    forEachVisible (*rig.editor, [&] (juce::Component& c) {
        if (classNameOf (c) != "ProductBlock")
            return;
        ++nameBlocks;
        INFO (where << ": the product name block");
        const auto owned = c.createAccessibilityHandler();
        REQUIRE (owned != nullptr);
        CHECK (owned->getRole() == juce::AccessibilityRole::staticText);
        CHECK (owned->getTitle() == juce::String (bs::BSideProcessor::kName) + ", version " + JucePlugin_VersionString);
        CHECK (! takesClicks (c));
        CHECK (! c.getWantsKeyboardFocus());
    });
    CHECK (nameBlocks == 1);
    counts.nameBlocks += nameBlocks;
    forEachVisible (*rig.editor, [&] (juce::Component& c) {
        if (! takesClicks (c))
            return;
        ++counts.clickable;
        const auto* allowed = allowedFor (c);
        if (allowed != nullptr && (allowed->kind == Kind::Container || allowed->kind == Kind::Alternative))
        {
            ++counts.containers;
            if (allowed->needsFocusableChild)
            {
                bool found = false;
                forEachVisible (c, [&] (juce::Component& d) { found |= (&d != &c && d.getWantsKeyboardFocus()); });
                INFO (where << ": " << allowed->typeName << " must contain a keyboard target");
                CHECK (found);
            }
            return;
        }
        INFO (where << ": " << typeNameOf (c) << " id \"" << c.getComponentID() << "\" title \"" << c.getTitle() << "\"");
        const auto owned = c.createAccessibilityHandler();
        const auto* handler = owned.get();
        CHECK (c.isAccessible());
        if (handler == nullptr)
        {
            FAIL_CHECK ("no accessibility handler");
            return;
        }
        CHECK (handler->getRole() != juce::AccessibilityRole::unspecified);
        CHECK (handler->getRole() != juce::AccessibilityRole::ignored);
        CHECK (handler->getTitle().isNotEmpty());
        if (allowed != nullptr)
        {
            ++counts.displays;
            return;
        }
        ++counts.targets;
        counts.targetTypes.insert (typeNameOf (c).toStdString());
        CHECK (c.getWantsKeyboardFocus());
        CHECK (order.count (&c) == 1); // Tab reaches it
    });
}
} // namespace

TEST_CASE ("Accessibility inventory: every clickable component on every B-Side page has a role and a name and is reached by Tab", "[ui][a11y][inventory][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    rig.editor->setSize (1360, 784);
    Counts counts;
    const auto sweep = [&] (const juce::String& state) {
        for (const auto& [page, part] : allPages())
        {
            showPage (rig, page, part);
            inspect (rig, counts, state + ", page " + juce::String (page) + " part " + juce::String (part));
        }
    };
    sweep ("defaults");
    rig.set ("arp.mode", 2.0f);
    rig.set ("key.mode", 2.0f);
    sweep ("sequencer, split");
    rig.set ("arp.mode", 1.0f);
    sweep ("arpeggiator");
    rig.editor->getFrame().openOutputPopover();
    sweep ("output settings open");
    rig.editor->getFrame().closeOutputPopover();
    // The Save window (6b.7) in each of its states.
    auto& bar = rig.editor->getBar();
    for (const auto ask : vs::tsupport::kSaveAsks)
    {
        bar.getActions().reopenSaveWindow (vs::tsupport::saveChoicesFor (ask, rig.proc.getPresets()));
        REQUIRE (rig.editor->getFrame().isDialogOpen());
        sweep (vs::tsupport::nameOf (ask));
        rig.editor->getFrame().closeDialog();
    }
    CHECK_FALSE (rig.editor->getFrame().isDialogOpen());

    INFO (counts.clickable << " clickable components, " << counts.containers << " containers, " << counts.displays << " displays, " << counts.targets
                           << " keyboard targets");
    CHECK (counts.targets > 300);
    CHECK (counts.nameBlocks > 30);
    for (const char* name : { "Slider", "SegmentedSwitch", "Toggle", "KeyboardStrip", "ProgramGrid", "ChipStrip", "ToneSourceSwitch", "PartSwitch", "RadioButton", "TextEditor", "Button", "GraphHandle" })
    {
        bool found = false;
        for (const auto& t : counts.targetTypes)
            found |= juce::String (t).contains (name);
        INFO ("class " << name << " was not reached by the inventory");
        CHECK (found);
    }
}

TEST_CASE ("Accessibility: every parameter's primary control has the parameter's name with the part, a role and a description", "[ui][a11y][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    int checked = 0;
    for (const auto& e : rig.editor->getRegistry().entries())
    {
        if (e.placement != ui::Placement::Primary)
            continue;
        auto* c = dynamic_cast<juce::Component*> (const_cast<ui::BoundControl*> (e.view));
        REQUIRE (c != nullptr);
        INFO (e.paramId << " on " << e.page);
        const auto handler = c->createAccessibilityHandler();
        REQUIRE (handler != nullptr);
        CHECK (handler->getTitle().isNotEmpty());
        CHECK (c->getDescription().isNotEmpty());
        if (e.part >= 0 && e.paramId != "chip.clock")
            CHECK (handler->getTitle().startsWith (e.part == 0 ? "Lower" : "Upper"));
        ++checked;
    }
    CHECK (checked == 204);
}

TEST_CASE ("Accessibility: each picture says what it shows now, with its part and the values", "[bside-ui][accessibility][descriptions]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.set ("lower.osc1.wave", 3.0f);
    rig.set ("lower.osc1.pw", 30.0f);
    rig.set ("lower.osc1.attack", 4.0f);
    rig.set ("lower.osc1.release", 9.0f);
    rig.set ("lower.filter.resonance", 6.0f);
    rig.set ("lower.filter.mode", 1.0f);
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("upper.chip.model", 1.0f);
    for (int i = 0; i < 4; ++i)
        rig.tick();

    // the scope: the wave and its width; the envelope: the four values
    auto& osc = rig.editor->getOscillatorsPage (0);
    CHECK (osc.getStrip (0).scope->getTitle() == "Lower Oscillator 1 wave");
    CHECK (osc.getStrip (0).scope->getDescription().startsWith ("Pulse, width 30"));
    const auto env = osc.getStrip (0).envelope->getDescription();
    CHECK (env.contains ("Attack"));
    CHECK (env.contains ("decay"));
    CHECK (env.contains ("sustain"));
    CHECK (env.contains ("release"));
    CHECK (osc.getStrip (0).envelope->getTitle().startsWith ("Lower"));

    // the filter curve: the passes, the cutoff in Hz, the resonance and the model, per part
    auto& lower = rig.editor->getFilterChipPage (0).getCurveView();
    CHECK (lower.getTitle() == "Lower Filter response");
    const auto d = lower.getDescription();
    CHECK (d.startsWith ("Passes Low, cutoff "));
    CHECK (d.contains ("Hz"));
    CHECK (d.contains ("resonance 6"));
    CHECK (d.endsWith ("Model A, variation 50 %"));
    CHECK (rig.editor->getFilterChipPage (1).getCurveView().getTitle() == "Upper Filter response");
    CHECK (rig.editor->getFilterChipPage (1).getCurveView().getDescription().endsWith ("Model B"));
    // it follows a change
    rig.set ("lower.filter.resonance", 11.0f);
    rig.set ("lower.filter.mode", 0.0f);
    for (int i = 0; i < 4; ++i)
        rig.tick();
    CHECK (lower.getDescription().startsWith ("Nothing passes, cutoff "));
    CHECK (lower.getDescription().contains ("resonance 11"));
    // the cutoff it names is the one drawn: with the cutoff offset (the parameter's own text of cutoff + offset)
    rig.set ("lower.filter.cutoff", 1000.0f);
    rig.set ("lower.macro.cutoff_offset", 5.0f); // 5 % of the range: + 102.35 registers (bs::map::cutoffOffsetRegister)
    for (int i = 0; i < 4; ++i)
        rig.tick();
    auto& cutoffParam = rig.param ("lower.filter.cutoff");
    const auto drawn = cutoffParam.getText ((1000.0f + bs::map::cutoffOffsetRegister (5.0f)) / 2047.0f, 0), own = cutoffParam.getText (1000.0f / 2047.0f, 0);
    INFO (lower.getDescription() << " / drawn " << drawn << " / own " << own);
    CHECK (lower.getDescription().contains ("cutoff " + drawn + " (with the Cutoff offset)"));
    CHECK_FALSE (lower.getDescription().contains (own));
    rig.set ("lower.macro.cutoff_offset", 0.0f);
    for (int i = 0; i < 4; ++i)
        rig.tick();
    CHECK (lower.getDescription().contains ("cutoff " + own + ", resonance"));

    // the routing picture and the timeline
    CHECK (rig.editor->getFilterChipPage (0).getRouting().getTitle().startsWith ("Lower"));
    CHECK (rig.editor->getFilterChipPage (0).getRouting().summary().contains ("Filter passes"));
}

TEST_CASE ("Filter + Chip: the Model A note under the Cutoff is static text and shows on Model A only", "[bside-ui][accessibility][descriptions]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto find = [&] (int part) -> juce::Component* {
        juce::Component* hit = nullptr;
        for (auto* c : rig.editor->getFilterChipPage (part).getChildren())
            for (auto* d : c->getChildren())
                if (d->getTitle() == "On Model A a higher number can give a lower Hz.")
                    hit = d;
        return hit;
    };
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("upper.chip.model", 1.0f);
    for (int i = 0; i < 3; ++i)
        rig.tick();
    auto* a = find (0);
    auto* b = find (1);
    REQUIRE (a != nullptr);
    REQUIRE (b != nullptr);
    CHECK (a->isVisible());
    CHECK_FALSE (b->isVisible());
    const auto handler = a->createAccessibilityHandler();
    REQUIRE (handler != nullptr);
    CHECK (handler->getRole() == juce::AccessibilityRole::staticText);
    bool onThis = true, onKids = true;
    a->getInterceptsMouseClicks (onThis, onKids);
    CHECK_FALSE (onThis);
    rig.set ("lower.chip.model", 1.0f);
    rig.tick();
    rig.tick();
    CHECK_FALSE (a->isVisible());
}
