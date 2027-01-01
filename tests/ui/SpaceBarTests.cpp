// The space bar (task T-28; docs/decisions.md, "B-1 is closed, not a bug"): it starts and stops the host, and types a space
// only while a text field has the focus. A space press that no component uses is what the host receives.
//
// No test depends on the operating system's keyboard focus. The component that would take the focus is computed by the
// rule JUCE applies (Component::grabKeyboardFocusInternal), and the key goes the way ComponentPeer::handleKeyPress sends it:
// to that component, then up through its parents until one uses it.
#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "EditorWalk.h"
#include "../preset_unit/PresetTestHelpers.h"

#include "../support/ui/SaveWindowStates.h"
#include "common/ui/ClickFocus.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/graphs/GraphView.h"
#include "common/ui/graphs/KeyboardStrip.h"
#include "common/ui/pages/BrowserPage.h"

#include <algorithm>
#include <set>
#include <vector>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;
namespace m = vs::ui::model;

namespace
{
constexpr int kArpSeqPage = 4, kBrowserPage = 6;

juce::KeyPress spaceKey() { return juce::KeyPress (juce::KeyPress::spaceKey, juce::ModifierKeys(), ' '); }

/** True when a component used the key; false when it would reach the host. */
bool dispatch (juce::Component& focused, const juce::KeyPress& key)
{
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed (key))
            return true;
    return false;
}

/** The component that has the focus after a mouse click on `clicked`, with nothing focused before; nullptr: none. */
juce::Component* focusAfterClick (juce::Component& clicked, bool canTryParent = true)
{
    if (! clicked.getMouseClickGrabsKeyboardFocus())
        return nullptr;
    if (clicked.getWantsKeyboardFocus() && (clicked.isEnabled() || clicked.getParentComponent() == nullptr))
        return &clicked;
    if (auto traverser = clicked.createKeyboardFocusTraverser())
        if (auto* first = traverser->getDefaultComponent (&clicked))
            return focusAfterClick (*first, false);
    if (canTryParent && clicked.getParentComponent() != nullptr)
        return focusAfterClick (*clicked.getParentComponent());
    return nullptr;
}

/** Every component a mouse click can land on: the hit test on a 4 px grid over the whole editor. */
std::vector<juce::Component*> clickTargets (juce::Component& editor)
{
    std::vector<juce::Component*> found;
    std::set<juce::Component*> seen;
    for (int y = 1; y < editor.getHeight(); y += 4)
        for (int x = 1; x < editor.getWidth(); x += 4)
            if (auto* c = editor.getComponentAt (juce::Point<int> (x, y)); c != nullptr && seen.insert (c).second)
                found.push_back (c);
    return found;
}

std::vector<juce::Component*> tabStops (juce::Component& container)
{
    std::vector<juce::Component*> order;
    auto traverser = container.createKeyboardFocusTraverser(); // what Tab uses
    REQUIRE (traverser != nullptr);
    for (auto* c = traverser->getDefaultComponent (&container); c != nullptr && std::find (order.begin(), order.end(), c) == order.end();
         c = traverser->getNextComponent (c))
        order.push_back (c);
    return order;
}

bool isTextField (juce::Component& c) { return dynamic_cast<juce::TextInputTarget*> (&c) != nullptr; }

juce::String describe (juce::Component& c)
{
    return classNameOf (c) + " id '" + c.getComponentID() + "' title '" + c.getTitle() + "'";
}

/** The class name, with the owner's for the several classes called Button or PartSwitch. */
juce::String kindOf (juce::Component& c)
{
    const auto name = classNameOf (c);
    if (name == "Button" || name == "PartSwitch")
        for (const char* owner : { "PageRail", "StepTypeToggle", "FilterModeToggles", "SaveWindow" })
            if (typeNameOf (c).contains (owner))
                return juce::String (owner) + "::" + name;
    return name;
}

/** The controls that use the space bar themselves once Tab has given them the focus. A mouse click never gives one of them
    the focus (ClickFocus.h); a class added to this list must be left without it too. */
bool usesSpaceItself (juce::Component& c)
{
    const auto kind = kindOf (c);
    for (const char* user : { "Toggle", "PowerSwitch", "LimitChip", "NameButton", "RadioButton", "ToneSourceSwitch", "ChipStrip", "NoteLine", "PageRail::Button", "StepTypeToggle::Button" })
        if (kind == user)
            return true;
    return false;
}

/** Everything a key press could change: parameters, page, part, popover, dialog, and what is visible where. */
juce::String snapshot (EditorRig& rig)
{
    juce::String out;
    for (auto* p : rig.proc.getParameters())
        out << p->getValue() << ",";
    auto& frame = rig.editor->getFrame();
    out << "|" << frame.getPage() << frame.getPart() << (frame.isOutputPopoverOpen() ? 1 : 0) << (frame.isDialogOpen() ? 1 : 0) << "|";
    forEachVisible (*rig.editor, [&out] (juce::Component& c) {
        out << c.getBounds().toString() << ";";
        if (auto* text = dynamic_cast<juce::TextEditor*> (&c))
            out << text->getText() << ";";
    });
    return out;
}

struct SpaceRig : EditorRig
{
    TempDir temp;

    SpaceRig()
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        editor->setVisible (true);
        tick();
    }

    ui::EditorFrame& frame() { return editor->getFrame(); }

    ui::SaveWindow& openSaveWindow (m::SaveAsk ask = m::SaveAsk::NewProgram)
    {
        auto& bar = editor->getBar();
        if (ask == m::SaveAsk::NewProgram)
            bar.getActions().saveAs (bar.getSaveButton());
        else
            bar.getActions().reopenSaveWindow (vs::tsupport::saveChoicesFor (ask, proc.getPresets()));
        auto* w = dynamic_cast<ui::SaveWindow*> (frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    }

    void closeSaveWindow()
    {
        if (auto* w = dynamic_cast<ui::SaveWindow*> (frame().getDialog()))
            w->cancel();
    }

    void set (const juce::String& id, float plain)
    {
        auto& p = param (id);
        p.setValueNotifyingHost (p.convertTo0to1 (plain));
    }
};

struct State
{
    juce::String name;
    std::function<void (SpaceRig&)> enter; // from any other state
};

/** Every page (the walk helper's list, both parts), every view of the Arp/Seq page, the output popover and the Save window. */
std::vector<State> allStates()
{
    std::vector<State> states;
    const auto leave = [] (SpaceRig& rig) {
        rig.closeSaveWindow();
        rig.frame().closeOutputPopover();
    };
    for (const auto& [page, part] : allPages())
    {
        const int modes = page == kArpSeqPage ? 3 : 1; // arp.mode: off, arpeggiator, sequencer
        for (int mode = 0; mode < modes; ++mode)
            states.push_back ({ "page " + juce::String (page) + " part " + juce::String (part) + " mode " + juce::String (mode),
                                [leave, p = page, q = part, mode, modes] (SpaceRig& rig) {
                                    leave (rig);
                                    if (modes > 1)
                                        rig.set ("arp.mode", static_cast<float> (mode));
                                    showPage (rig, p, q);
                                } });
    }
    states.push_back ({ "output popover", [leave] (SpaceRig& rig) {
                           leave (rig);
                           showPage (rig, 0, 0);
                           rig.frame().openOutputPopover();
                       } });
    for (const auto ask : vs::tsupport::kSaveAsks)
        states.push_back ({ juce::String ("Save window, ") + vs::tsupport::nameOf (ask), [leave, ask] (SpaceRig& rig) {
                               leave (rig);
                               showPage (rig, kBrowserPage, 0);
                               rig.openSaveWindow (ask);
                           } });
    return states;
}

/** Types "a b" into a focused text field and requires every key to be used and to arrive. */
void requireTypesSpace (juce::TextEditor& field)
{
    INFO (describe (field));
    REQUIRE (focusAfterClick (field) == &field);
    field.moveCaretToEnd();
    const auto before = field.getText();
    CHECK (dispatch (field, juce::KeyPress ('a', juce::ModifierKeys(), 'a')));
    CHECK (dispatch (field, spaceKey()));
    CHECK (dispatch (field, juce::KeyPress ('b', juce::ModifierKeys(), 'b')));
    CHECK (field.getText() == before + "a b");
}

juce::TextEditor* newestTextChild (juce::Component& holder, const juce::Array<juce::Component*>& before)
{
    for (auto* child : holder.getChildren())
        if (auto* text = dynamic_cast<juce::TextEditor*> (child); text != nullptr && ! before.contains (child))
            return text;
    return nullptr;
}

juce::MouseEvent rightClick (juce::Component& c)
{
    const auto pos = c.getLocalBounds().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos,
                             juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pos, now,
                             1, false);
}

/** Runs the callbacks of dismissed modal components (the context menu) without a message loop. */
struct FlushModals : juce::ModalComponentManager
{
    static void run()
    {
        // No cast: the singleton is a ModalComponentManager, not this type. &FlushModals::handleAsyncUpdate names the
        // protected member through this class, which the language allows here.
        auto* manager = juce::ModalComponentManager::getInstance();
        (manager->*(&FlushModals::handleAsyncUpdate))();
    }
};
} // namespace

// ==== Text fields ================================================================================================================

TEST_CASE ("Space bar: types a space in the Save window's name field, in every state that has it (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    for (const auto ask : { m::SaveAsk::NewProgram, m::SaveAsk::OtherVersion, m::SaveAsk::Full })
    {
        auto& w = rig.openSaveWindow (ask);
        requireTypesSpace (w.getNameField());
        CHECK (rig.frame().isDialogOpen()); // the space pressed nothing
        rig.closeSaveWindow();
    }
}

TEST_CASE ("Space bar: types a space in the Browser's search field (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    showPage (rig, kBrowserPage, 0);
    auto& search = rig.editor->getBrowserPage().getSearchBox();
    requireTypesSpace (search);
}

TEST_CASE ("Space bar: types a space in the typed value field of every control and graph handle (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    int byReturn = 0, byMenu = 0;
    std::set<juce::String> classes;
    for (const auto& state : allStates())
    {
        state.enter (rig);
        INFO (state.name);
        std::vector<juce::Component*> controls, handles;
        forEachVisible (*rig.editor, [&] (juce::Component& c) {
            if (dynamic_cast<ui::BoundComponent*> (&c) != nullptr && c.getWantsKeyboardFocus())
                controls.push_back (&c);
            if (dynamic_cast<ui::GraphHandle*> (&c) != nullptr)
                handles.push_back (&c);
        });
        // "Enter when focused": sliders, the keyboard strip's split, the step bars.
        for (auto* c : controls)
        {
            if (dynamic_cast<ui::Toggle*> (c) != nullptr) // Return flips it
                continue;
            const auto before = c->getChildren();
            dispatch (*c, juce::KeyPress (juce::KeyPress::returnKey));
            if (auto* field = newestTextChild (*c, before))
            {
                requireTypesSpace (*field);
                classes.insert (classNameOf (*c));
                ++byReturn;
            }
        }
        // Right-click, "Type a value...": the only way to a graph handle's field.
        if (! handles.empty())
        {
            auto* handle = handles.front();
            auto* graph = handle->getParentComponent();
            const auto before = graph->getChildren();
            auto* modals = juce::ModalComponentManager::getInstance();
            REQUIRE (modals->getNumModalComponents() == 0);
            handle->mouseDown (rightClick (*handle));
            REQUIRE (modals->getNumModalComponents() == 1);
            modals->getModalComponent (0)->exitModalState (2); // item 2: "Type a value..."
            FlushModals::run();
            auto* field = newestTextChild (*graph, before);
            REQUIRE (field != nullptr);
            requireTypesSpace (*field);
            ++byMenu;
        }
    }
    CHECK (byReturn > 100);
    CHECK (byMenu >= 4);
    CHECK (classes.count ("Slider") == 1);
    CHECK (classes.count ("KeyboardStrip") == 1);
    CHECK (classes.size() >= 3); // and the sequencer's step bars
}

// ==== Everywhere else ============================================================================================================

TEST_CASE ("Space bar: with no text field focused the editor leaves it to the host, on every page (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    int pressed = 0;
    std::set<int> pages;
    for (const auto& state : allStates())
    {
        state.enter (rig);
        INFO (state.name);
        pages.insert (rig.frame().getPage());

        // Nothing focused: the plugin window hands the key to the editor itself.
        const auto untouched = snapshot (rig);
        CHECK_FALSE (dispatch (*rig.editor, spaceKey()));
        CHECK (snapshot (rig) == untouched);

        // After a mouse click anywhere.
        for (auto* clicked : clickTargets (*rig.editor))
        {
            auto* focused = focusAfterClick (*clicked);
            if (focused == nullptr)
                focused = rig.editor.get();
            if (isTextField (*focused))
                continue;
            INFO ("clicked " << describe (*clicked) << ", focused " << describe (*focused));
            CHECK_FALSE (dispatch (*focused, spaceKey()));
            CHECK (snapshot (rig) == untouched);
            ++pressed;
        }
    }
    CHECK (pages.size() == ui::kVintagePageNames.size()); // a page added to the editor must be in allPages()
    CHECK (pressed > 500);
}

// The same rule named by control, so that a failure says which ones. A click on an empty part of the frame or of a page
// hands the focus to the first control inside it, so it counts too.
TEST_CASE ("Space bar: a mouse click on a control does not take the space bar from the host (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    std::set<juce::String> offenders;
    for (const auto& state : allStates())
    {
        state.enter (rig);
        for (auto* clicked : clickTargets (*rig.editor))
        {
            auto* focused = focusAfterClick (*clicked);
            if (focused == nullptr || isTextField (*focused) || ! usesSpaceItself (*focused))
                continue;
            offenders.insert (kindOf (*focused) + (clicked == focused ? juce::String() : " (by a click on " + kindOf (*clicked) + ")"));
        }
    }
    juce::String list;
    for (const auto& o : offenders)
        list << o << "\n";
    INFO (list);
    CHECK (offenders.empty());
}

// ==== Tab users: today's behaviour, pinned (a question for the owner) =============================================================

TEST_CASE ("Space bar: a control focused by Tab uses it if it is one of the button-like controls, else the host gets it (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    std::set<juce::String> users;
    for (const auto& state : allStates())
    {
        state.enter (rig);
        // In an open dialog Tab moves inside it.
        juce::Component* container = rig.editor.get();
        if (auto* dialog = rig.frame().getDialog())
            container = dialog;
        const auto stops = tabStops (*container);
        for (size_t i = 0; i < stops.size(); ++i)
        {
            state.enter (rig); // a press may have changed the page or opened something; a dialog is a new one
            juce::Component* again = rig.editor.get();
            if (auto* dialog = rig.frame().getDialog())
                again = dialog;
            const auto current = tabStops (*again);
            REQUIRE (current.size() == stops.size());
            auto* c = current[i];
            if (isTextField (*c))
                continue;
            INFO (state.name << ": " << describe (*c));
            const bool used = dispatch (*c, spaceKey());
            CHECK (used == usesSpaceItself (*c));
            if (used)
                users.insert (kindOf (*c));
            juce::PopupMenu::dismissAllActiveMenus();
            FlushModals::run();
        }
    }
    // Every entry of the list is met by Tab somewhere, so the walk is not empty and the list has no dead entry.
    const std::set<juce::String> expected { "ChipStrip", "LimitChip", "NameButton", "PageRail::Button", "PowerSwitch", "RadioButton", "StepTypeToggle::Button", "Toggle", "ToneSourceSwitch" };
    CHECK (users == expected);
}

// ==== Independent review of T-28: the same rules with JUCE's own focus code =====================================================
//
// A window that exists only in memory: a ComponentPeer that always says it has the operating system's focus. JUCE's own
// Component focus code, mouse routing and ComponentPeer::handleKeyPress run unchanged on it, on every platform and without a
// display, so these tests see what a computed focus cannot: toFront (true), hiding or disabling what has the focus, a
// window that loses the focus and gets it back.

namespace
{
class MemoryPeer final : public juce::ComponentPeer
{
public:
    MemoryPeer (juce::Component& c, int windowStyle) : juce::ComponentPeer (c, windowStyle)
    {
       #if JUCE_LINUX || JUCE_BSD
        handleOwner.setSize (8, 8);
        handleOwner.addToDesktop (0);
       #endif
    }
    void* getNativeHandle() const override
    {
       #if JUCE_LINUX || JUCE_BSD
        return handleOwner.getWindowHandle(); // X11 sets the mouse cursor on it: a window id of 0 ends the process
       #else
        return nullptr;
       #endif
    }
    void setVisible (bool) override {}
    void setTitle (const juce::String&) override {}
    void setBounds (const juce::Rectangle<int>& b, bool) override { area = b; }
    juce::Rectangle<int> getBounds() const override { return area; }
    juce::Point<float> localToGlobal (juce::Point<float> p) override { return p + area.getPosition().toFloat(); }
    juce::Point<float> globalToLocal (juce::Point<float> p) override { return p - area.getPosition().toFloat(); }
    using juce::ComponentPeer::globalToLocal;
    using juce::ComponentPeer::localToGlobal;
    void setMinimised (bool) override {}
    bool isMinimised() const override { return false; }
    bool isShowing() const override { return true; }
    void setFullScreen (bool) override {}
    bool isFullScreen() const override { return false; }
    void setIcon (const juce::Image&) override {}
    bool contains (juce::Point<int> p, bool) const override { return area.withZeroOrigin().contains (p); }
    OptionalBorderSize getFrameSizeIfPresent() const override { return {}; }
    juce::BorderSize<int> getFrameSize() const override { return {}; }
    bool setAlwaysOnTop (bool) override { return true; }
    void toFront (bool) override {}
    void toBehind (juce::ComponentPeer*) override {}
    bool isFocused() const override { return hasSystemFocus; }
    void grabFocus() override {}
    void repaint (const juce::Rectangle<int>&) override {}
    void performAnyPendingRepaintsNow() override {}
    void setAlpha (float) override {}
    juce::StringArray getAvailableRenderingEngines() override { return { "None" }; }

    bool hasSystemFocus = true;

private:
    void textInputRequired (juce::Point<int>, juce::TextInputTarget&) override {}
    juce::Rectangle<int> area;
   #if JUCE_LINUX || JUCE_BSD
    juce::Component handleOwner; // a real window that is never shown
   #endif
};

/** The plugin wrapper's window: holds the editor, wants no focus itself. */
struct MemoryWindow final : juce::Component
{
    explicit MemoryWindow (juce::Component& editor)
    {
        setSize (editor.getWidth(), editor.getHeight());
        addAndMakeVisible (editor);
        setVisible (true);
        addToDesktop (0);
    }
    ~MemoryWindow() override
    {
        removeAllChildren();
        removeFromDesktop();
    }
    juce::ComponentPeer* createNewPeer (const juce::DesktopWindowOptions& options) override { return new MemoryPeer (*this, options.getStyleFlags()); }
};

struct WindowRig : SpaceRig
{
    std::unique_ptr<MemoryWindow> window { std::make_unique<MemoryWindow> (*editor) };
    juce::int64 time = 1000;

    WindowRig() { tick(); }
    ~WindowRig() { window.reset(); }

    void mouse (juce::Point<float> where, bool down)
    {
        time += 1000; // never a double-click
        window->getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, where,
                                             down ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(), 0.0f, 0.0f, time);
    }
    void clickAt (juce::Point<int> where)
    {
        mouse (where.toFloat(), false);
        mouse (where.toFloat(), true);
        mouse (where.toFloat(), false);
    }
    /** Presses at `where` and lets go outside the window: a control that acts on the press acts, a button does not. */
    void pressAndLeave (juce::Point<int> where)
    {
        mouse (where.toFloat(), false);
        mouse (where.toFloat(), true);
        mouse ({ -50.0f, -50.0f }, true);
        mouse ({ -50.0f, -50.0f }, false);
        juce::PopupMenu::dismissAllActiveMenus();
        FlushModals::run();
    }
    void setWindowFocus (bool hasIt)
    {
        auto* peer = dynamic_cast<MemoryPeer*> (window->getPeer());
        REQUIRE (peer != nullptr);
        peer->hasSystemFocus = hasIt;
        if (hasIt)
            peer->handleFocusGain();
        else
            peer->handleFocusLoss();
    }
    void loseAndRegainWindowFocus()
    {
        setWindowFocus (false);
        setWindowFocus (true);
    }
    /** Hovers, presses and lets go with a finger or a pen; false: this system has no such pointer. */
    bool tapWith (juce::MouseInputSource::InputSourceType type, juce::Component& c)
    {
        const auto where = pointOf (c).toFloat();
        for (const bool down : { false, true, false })
        {
            time += 1000;
            window->getPeer()->handleMouseEvent (type, where, down ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(),
                                                 0.0f, 0.0f, time);
        }
        const auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumMouseSources(); ++i)
            if (desktop.getMouseSource (i)->getType() == type)
                return true;
        return false;
    }
    /** Return on a focused button or in the name field. JUCE posts the action as a message; there is no message loop here, so
        `action` stands for its arrival. */
    void returnKeyOn (juce::Component& c, const std::function<void()>& action)
    {
        c.grabKeyboardFocus();
        REQUIRE (focused() == &c);
        CHECK (key (juce::KeyPress (juce::KeyPress::returnKey)));
        REQUIRE (action != nullptr);
        action();
    }
    ui::SaveWindow& saveWindow()
    {
        auto* w = dynamic_cast<ui::SaveWindow*> (frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    }
    juce::Point<int> pointOf (juce::Component& c) const { return window->getLocalPoint (&c, c.getLocalBounds().getCentre()); }
    void click (juce::Component& c)
    {
        INFO ("click on " << describe (c));
        REQUIRE (editor->getComponentAt (editor->getLocalPoint (window.get(), pointOf (c))) == &c); // nothing covers it
        clickAt (pointOf (c));
    }
    bool key (const juce::KeyPress& k) { return window->getPeer()->handleKeyPress (k); }
    bool space() { return key (spaceKey()); }
    static juce::Component* focused() { return juce::Component::getCurrentlyFocusedComponent(); }
    static juce::String focusName() { return focused() != nullptr ? describe (*focused()) : juce::String ("nothing"); }

    juce::Component& byId (const juce::String& id)
    {
        juce::Component* found = nullptr;
        forEachVisible (*editor, [&] (juce::Component& c) {
            if (c.getComponentID() == id && found == nullptr)
                found = &c;
        });
        INFO (id);
        REQUIRE (found != nullptr);
        return *found;
    }
};
} // namespace

TEST_CASE ("Space bar, JUCE's own focus: after a press on anything it goes to the host or into a text field (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    int pressed = 0;
    for (const auto& state : allStates())
    {
        state.enter (rig);
        std::vector<juce::Point<int>> places;
        std::set<juce::Component*> seen;
        for (int y = 1; y < rig.editor->getHeight(); y += 4)
            for (int x = 1; x < rig.editor->getWidth(); x += 4)
                if (auto* c = rig.editor->getComponentAt (juce::Point<int> (x, y)); c != nullptr && seen.insert (c).second)
                    places.emplace_back (x, y);
        for (const auto& place : places)
        {
            state.enter (rig); // a press may have changed the page or opened something
            rig.editor->grabKeyboardFocus();
            auto* target = rig.editor->getComponentAt (place);
            REQUIRE (target != nullptr);
            INFO (state.name << ": pressed " << describe (*target));
            rig.pressAndLeave (place);
            if (auto* f = WindowRig::focused(); f != nullptr && isTextField (*f))
                continue;
            INFO ("focused " << WindowRig::focusName());
            CHECK_FALSE (rig.space());
            ++pressed;
        }
    }
    CHECK (pressed > 400);
}

TEST_CASE ("Space bar, JUCE's own focus: what has the focus goes away and no page button gets it (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    const juce::KeyPress esc (juce::KeyPress::escapeKey);

    SECTION ("the page changes")
    {
        showPage (rig, kBrowserPage, 0);
        rig.click (rig.editor->getBrowserPage().getSearchBox());
        REQUIRE (WindowRig::focused() == &rig.editor->getBrowserPage().getSearchBox());
        showPage (rig, 0, 0);
        CHECK (WindowRig::focused() == rig.editor.get());
    }
    SECTION ("the part switch goes with a part page")
    {
        showPage (rig, 0, 0);
        juce::Component* parts = nullptr;
        forEachVisible (*rig.editor, [&] (juce::Component& c) {
            if (classNameOf (c) == "PartSwitch")
                parts = &c;
        });
        REQUIRE (parts != nullptr);
        rig.click (*parts);
        REQUIRE (WindowRig::focused() == parts);
        showPage (rig, kBrowserPage, 0);
        CHECK (WindowRig::focused() == rig.editor.get());
    }
    SECTION ("the output popover, by Esc and by a click outside")
    {
        for (const bool byEsc : { true, false })
        {
            rig.click (rig.byId ("ui.limit"));
            REQUIRE (rig.frame().isOutputPopoverOpen());
            CHECK_FALSE (rig.space());
            if (byEsc)
                CHECK (rig.key (esc));
            else
                rig.clickAt ({ rig.editor->getWidth() / 3, rig.editor->getHeight() / 2 });
            CHECK_FALSE (rig.frame().isOutputPopoverOpen());
            CHECK (WindowRig::focused() == rig.editor.get());
        }
    }
    SECTION ("the host changes the view of the Arp/Seq page")
    {
        int moved = 0;
        for (const float from : { 1.0f, 2.0f })
        {
            const auto show = [&] (float mode) {
                rig.set ("arp.mode", mode);
                rig.tick();
                rig.tick();
            };
            showPage (rig, kArpSeqPage, 0);
            show (from);
            const auto count = tabStops (*rig.editor).size();
            for (size_t i = 0; i < count; ++i)
            {
                show (from);
                const auto stops = tabStops (*rig.editor);
                REQUIRE (stops.size() == count);
                if (usesSpaceItself (*stops[i]))
                    continue;
                stops[i]->grabKeyboardFocus();
                INFO ("from mode " << from << ", had " << WindowRig::focusName());
                show (3.0f - from); // the arpeggiator to the sequencer and back
                moved += WindowRig::focused() != stops[i] ? 1 : 0;
                INFO ("now " << WindowRig::focusName());
                CHECK_FALSE (rig.space());
            }
        }
        CHECK (moved > 0);
    }
}

TEST_CASE ("Space bar, JUCE's own focus: a click on a choice of the Save window leaves Esc and Tab to the window (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    const auto stopsBefore = tabStops (*rig.editor).size();
    const auto clickChoice = [&rig] (ui::SaveWindow& w) {
        REQUIRE (classNameOf (w.getReplaceButton()) == "RadioButton");
        rig.click (w.getReplaceButton());
    };
    auto& w = rig.openSaveWindow (m::SaveAsk::OtherVersion);
    REQUIRE_FALSE (w.replaces());
    clickChoice (w);
    CHECK (w.replaces());
    CHECK (WindowRig::focused() == &w);
    CHECK_FALSE (rig.space());
    CHECK (w.replaces());
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::tabKey)));
    REQUIRE (WindowRig::focused() != nullptr);
    CHECK (w.isParentOf (WindowRig::focused()));
    CHECK_FALSE (w.getWantsKeyboardFocus()); // a Tab stop only while it has the focus
    clickChoice (w);
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK_FALSE (rig.space());
    CHECK (tabStops (*rig.editor).size() == stopsBefore);
}

/** Ends a control's typed value as Return and Esc do, without a message loop (they do it in a callAsync). */
struct TypedEntry : ui::BoundComponent
{
    static void close (ui::BoundComponent& c) { (c.*(&TypedEntry::closeTypedEntry))(); } // named through this class, as in FlushModals
};

TEST_CASE ("Space bar, JUCE's own focus: a typed value of a toggle, ended or left by a click, does not leave the focus on the toggle (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    std::vector<ui::Toggle*> toggles;
    for (const auto& [page, part] : allPages()) // the first page with two of them
    {
        toggles.clear();
        showPage (rig, page, part);
        forEachVisible (*rig.editor, [&toggles] (juce::Component& c) {
            if (auto* t = dynamic_cast<ui::Toggle*> (&c))
                toggles.push_back (t);
        });
        if (toggles.size() >= 2)
            break;
    }
    REQUIRE (toggles.size() >= 2);
    auto& toggle = *toggles[0];
    auto* modals = juce::ModalComponentManager::getInstance();
    REQUIRE (modals->getNumModalComponents() == 0);
    toggle.mouseDown (rightClick (toggle));
    REQUIRE (modals->getNumModalComponents() == 1);
    modals->getModalComponent (0)->exitModalState (2); // "Type a value..."
    FlushModals::run();
    REQUIRE (WindowRig::focused() != nullptr);
    REQUIRE (isTextField (*WindowRig::focused()));

    SECTION ("ended")
    {
        TypedEntry::close (toggle);
        CHECK (WindowRig::focused() == rig.editor.get());
        CHECK_FALSE (rig.space());
    }
    SECTION ("a click on another toggle")
    {
        rig.click (*toggles[1]);
        CHECK (WindowRig::focused() == rig.editor.get());
        CHECK_FALSE (rig.space());
    }
}

TEST_CASE ("Space bar, JUCE's own focus: the Save window closed after its opener went away, and a click on its background (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    showPage (rig, kBrowserPage, 0);
    auto& browser = rig.editor->getBrowserPage();
    browser.getActions().saveAs (browser.getSaveAsButton());
    auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
    REQUIRE (w != nullptr);
    juce::Component::unfocusAllComponents();
    rig.clickAt (rig.window->getLocalPoint (w, juce::Point<int> (w->getWidth() / 2, 4))); // the title row
    CHECK (WindowRig::focused() == w);
    showPage (rig, 0, 0); // a host's restore can do that: the button that opened the window is hidden
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK (WindowRig::focused() == rig.editor.get());
    CHECK_FALSE (rig.space());
}

TEST_CASE ("Space bar, JUCE's own focus: the Save window keeps Esc and Tab when the plugin window loses the focus and gets it back (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& w = rig.openSaveWindow();
    ui::focusSurface (w); // where a click on a choice, and opening it with the mouse, leave the focus
    REQUIRE (WindowRig::focused() == &w);
    rig.loseAndRegainWindowFocus();
    CHECK (WindowRig::focused() == &w);
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (rig.frame().isDialogOpen());
}

TEST_CASE ("Space bar, JUCE's own focus: the Save window opened again after a failed save (R29) leaves the space bar to the host (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& actions = rig.editor->getBar().getActions();
    juce::StringArray errors;
    actions.setErrorHandler ([&errors] (const juce::String& e) { errors.add (e); });
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (rig.temp.dir.getChildFile ("Banks").replaceWithText ("a file")); // the bank cannot be written: its folder cannot be made
    auto& first = rig.openSaveWindow();
    first.setNameText ("Taken");
    juce::Component* saveButton = nullptr;
    for (auto* c : first.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getX() > first.getWidth() / 2 && b->getY() > first.getHeight() / 2)
            if (saveButton == nullptr || b->getX() > saveButton->getX())
                saveButton = b;
    REQUIRE (saveButton != nullptr);
    rig.click (*saveButton); // the mouse only
    REQUIRE (errors.size() == 1);
    REQUIRE (rig.frame().isDialogOpen());
    INFO ("focused " << WindowRig::focusName());
    CHECK_FALSE (rig.space());
}

TEST_CASE ("Space bar, JUCE's own focus: a click on the empty part of the page rail ends a typed value (T-28 review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& master = rig.byId ("master.volume");
    master.grabKeyboardFocus();
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::returnKey)));
    auto* field = WindowRig::focused();
    REQUIRE (field != nullptr);
    REQUIRE (isTextField (*field));
    juce::Point<int> empty (-1, -1);
    for (int y = 1; y < rig.editor->getHeight() && empty.x < 0; y += 4)
        if (auto* c = rig.editor->getComponentAt (juce::Point<int> (20, y)); c != nullptr && classNameOf (*c) == "PageRail")
            empty = { 20, y };
    REQUIRE (empty.x >= 0);
    rig.clickAt (empty);
    CHECK (WindowRig::focused() != field);
}

// ---- The Save window, the plugin window's focus and what opened it ---------------------------------------------------------------

TEST_CASE ("Space bar, JUCE's own focus: Esc and Tab are the open Save window's wherever the system's focus comes back to (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    const juce::KeyPress esc (juce::KeyPress::escapeKey), tab (juce::KeyPress::tabKey);
    const juce::KeyPress backTab (juce::KeyPress::tabKey, juce::ModifierKeys (juce::ModifierKeys::shiftModifier), 0);
    const auto stopsBefore = tabStops (*rig.editor).size();
    // Tab in both directions stays in the window; then Esc closes it.
    const auto requireTabAndEsc = [&] (ui::SaveWindow& w) {
        INFO ("focused " << WindowRig::focusName());
        for (const auto& k : { tab, tab, backTab, backTab, backTab })
        {
            CHECK (rig.key (k));
            REQUIRE (WindowRig::focused() != nullptr);
            CHECK (w.isParentOf (WindowRig::focused()));
        }
        CHECK_FALSE (w.getWantsKeyboardFocus()); // no Tab stop
        CHECK (rig.key (esc));
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (tabStops (*rig.editor).size() == stopsBefore);
    };

    SECTION ("a control of the window had it")
    {
        auto& w = rig.openSaveWindow();
        for (auto* c : tabStops (w))
        {
            c->grabKeyboardFocus();
            rig.loseAndRegainWindowFocus();
            CHECK (WindowRig::focused() == c);
        }
        requireTabAndEsc (w);
    }
    SECTION ("the window itself had it, and Tab follows")
    {
        auto& w = rig.openSaveWindow();
        ui::focusSurface (w);
        rig.loseAndRegainWindowFocus();
        CHECK (WindowRig::focused() == &w);
        CHECK_FALSE (rig.space());
        requireTabAndEsc (w);
    }
    SECTION ("the window stops being a Tab stop however the focus moves on inside it")
    {
        auto& w = rig.openSaveWindow();
        const std::vector<std::function<void()>> ways { [&] { rig.click (w.getNameField()); }, [&] { rig.key (tab); }, [&] { w.getCancelButton().grabKeyboardFocus(); } };
        for (const auto& moveOn : ways)
        {
            ui::focusSurface (w);
            REQUIRE (w.getWantsKeyboardFocus());
            moveOn();
            CHECK (w.isParentOf (WindowRig::focused()));
            CHECK_FALSE (w.getWantsKeyboardFocus());
        }
        requireTabAndEsc (w);
    }
    SECTION ("another window of the plugin takes it, before or after the plugin window hears that it lost it")
    {
        juce::TextButton inOther ("OK"); // a question or an error window
        inOther.setSize (100, 40);
        MemoryWindow other (inOther);
        auto& w = rig.openSaveWindow();
        for (const bool lossFirst : { true, false })
        {
            ui::focusSurface (w);
            if (lossFirst)
                rig.setWindowFocus (false);
            inOther.grabKeyboardFocus();
            REQUIRE (WindowRig::focused() == &inOther);
            if (! lossFirst)
                rig.setWindowFocus (false);
            CHECK (w.getWantsKeyboardFocus());
            rig.setWindowFocus (true);
            CHECK (WindowRig::focused() == &w);
        }
        requireTabAndEsc (w);
    }
    SECTION ("the window was opened by a press while the plugin window was without it")
    {
        rig.setWindowFocus (false);
        rig.click (rig.editor->getBar().getSaveButton());
        auto& w = rig.saveWindow();
        CHECK_FALSE (w.hasKeyboardFocus (true));
        CHECK_FALSE (w.getWantsKeyboardFocus()); // it did not get it: no Tab stop is left behind
        rig.setWindowFocus (true);
        CHECK_FALSE (rig.space());
        SECTION ("Tab") { requireTabAndEsc (w); }
        SECTION ("Esc")
        {
            CHECK (rig.key (esc));
            CHECK_FALSE (rig.frame().isDialogOpen());
        }
    }
    SECTION ("a control behind the window has it")
    {
        auto& w = rig.openSaveWindow();
        rig.byId ("master.volume").grabKeyboardFocus();
        REQUIRE_FALSE (w.hasKeyboardFocus (true));
        requireTabAndEsc (w);
    }
}

TEST_CASE ("Space bar, JUCE's own focus: what has the focus in the Save window depends on the input that opened it (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& save = rig.editor->getBar().getSaveButton();
    // What the last mouse event was over. (Component::isMouseOver asks for the position of the real pointer.)
    const auto underPointer = [] { return juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); };
    const auto requireByPress = [&rig] {
        auto& w = rig.saveWindow();
        INFO ("focused " << WindowRig::focusName());
        CHECK (WindowRig::focused() == &w);
        CHECK_FALSE (rig.space());
    };
    const auto requireByKey = [&rig] {
        auto& w = rig.saveWindow();
        INFO ("focused " << WindowRig::focusName());
        CHECK (WindowRig::focused() == tabStops (w).front());
        CHECK (WindowRig::focused() == &w.getNameField());
    };

    SECTION ("the mouse")
    {
        rig.click (save);
        requireByPress();
    }
    SECTION ("the mouse, which has moved away when the window opens")
    {
        rig.pressAndLeave (rig.pointOf (save));
        REQUIRE (underPointer() != &save);
        rig.openSaveWindow();
        requireByPress();
    }
    SECTION ("a pen, and a finger where the system has touch")
    {
        using Type = juce::MouseInputSource::InputSourceType;
        for (const auto type : { Type::pen, Type::touch })
        {
            rig.key (juce::KeyPress (juce::KeyPress::rightKey)); // the last input before it is a key
            if (! rig.tapWith (type, save))
            {
                CHECK (type == Type::touch); // JUCE makes no touch source here (macOS)
                continue;
            }
            requireByPress();
            rig.closeSaveWindow();
        }
    }
    SECTION ("Return, with the pointer resting on the button, after a click on something else")
    {
        rig.click (rig.byId ("ui.part"));
        rig.mouse (rig.pointOf (save).toFloat(), false);
        REQUIRE (underPointer() == &save);
        rig.returnKeyOn (save, save.onClick);
        requireByKey();
    }
    SECTION ("by turns")
    {
        for (int i = 0; i < 2; ++i)
        {
            rig.click (save);
            requireByPress();
            CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
            CHECK (WindowRig::focused() == &save); // the focus is back on the button
            rig.returnKeyOn (save, save.onClick);
            requireByKey();
            CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
            rig.saveWindow().getNameField().onEscapeKey(); // JUCE posts a field's Esc as a message; no message loop here
            CHECK_FALSE (rig.frame().isDialogOpen());
        }
    }
    SECTION ("the Browser's button, and no input at all")
    {
        showPage (rig, kBrowserPage, 0);
        auto& saveAs = rig.editor->getBrowserPage().getSaveAsButton();
        rig.openSaveWindow(); // as a screen reader's press does
        requireByKey();
        rig.closeSaveWindow();
        rig.click (saveAs);
        requireByPress();
        rig.closeSaveWindow();
        rig.click (rig.editor->getBrowserPage().getSearchBox()); // the last input before Return is a press
        rig.returnKeyOn (saveAs, saveAs.onClick);
        requireByKey();
    }
}

TEST_CASE ("Space bar, JUCE's own focus: the Save window opened again (R29) follows the input that saved (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& save = rig.editor->getBar().getSaveButton();
    auto& actions = rig.editor->getBar().getActions();
    int errors = 0;
    actions.setErrorHandler ([&errors] (const juce::String&) { ++errors; });
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (rig.temp.dir.getChildFile ("Banks").replaceWithText ("a file")); // the bank cannot be written: its folder cannot be made
    for (const bool openedByKey : { false, true })
        for (const juce::String how : { "click", "Return in the name field", "Return on Save" })
        {
            INFO ("opened by " << (openedByKey ? "Return" : "a click") << ", saved by " << how);
            if (openedByKey)
                rig.returnKeyOn (save, save.onClick);
            else
                rig.click (save);
            auto& first = rig.saveWindow();
            first.setNameText ("Taken");
            const int before = errors;
            if (how == "click")
                rig.click (first.getSaveButton());
            else if (how == "Return on Save")
                rig.returnKeyOn (first.getSaveButton(), first.getSaveButton().onClick);
            else
                rig.returnKeyOn (first.getNameField(), first.getNameField().onReturnKey);
            REQUIRE (errors == before + 1);
            auto& again = rig.saveWindow();
            INFO ("focused " << WindowRig::focusName());
            CHECK (again.nameText() == "Taken");
            if (how == "click")
            {
                CHECK (WindowRig::focused() == &again);
                CHECK_FALSE (rig.space());
            }
            else
                CHECK (WindowRig::focused() == tabStops (again).front());
            rig.closeSaveWindow();
        }
}

TEST_CASE ("Space bar, JUCE's own focus: a click on an empty area ends the search and the typing in the name field where it always did (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& rail = rig.frame().getRail();
    juce::Point<int> empty (-1, -1); // of the rail
    for (int y = 1; y < rig.editor->getHeight() && empty.x < 0; y += 4)
        if (rig.editor->getComponentAt (juce::Point<int> (20, y)) == &rail)
            empty = { 20, y };
    REQUIRE (empty.x >= 0);

    SECTION ("the rail: the search")
    {
        showPage (rig, kBrowserPage, 0);
        rig.click (rig.editor->getBrowserPage().getSearchBox());
        REQUIRE (isTextField (*WindowRig::focused()));
        rig.clickAt (empty);
        CHECK (WindowRig::focused() == rig.editor.get());
        CHECK_FALSE (rig.space());
    }
    SECTION ("the rail: a page button reached with Tab keeps the focus")
    {
        auto& button = rig.byId ("page.sound");
        button.grabKeyboardFocus();
        rig.clickAt (empty);
        CHECK (WindowRig::focused() == &button);
    }
    SECTION ("the Save window: its Replace button while it is disabled, and its background")
    {
        auto& w = rig.openSaveWindow (m::SaveAsk::Full);
        REQUIRE_FALSE (w.getSaveButton().isEnabled()); // nothing chosen yet
        rig.click (w.getNameField());
        rig.clickAt (rig.window->getLocalPoint (&w, juce::Point<int> (w.getWidth() / 2, 4))); // the title row
        CHECK (WindowRig::focused() == &w.getNameField());
        rig.click (w.getSaveButton());
        CHECK (WindowRig::focused() == &w);
        CHECK (rig.editor->getFrame().isDialogOpen()); // and it did nothing
    }
}

// ---- Second review: the frame's key watch, a failed save whose error window takes the focus, lifetimes --------------------------

TEST_CASE ("Space bar, JUCE's own focus: a key nothing uses comes back to the host from every Tab stop (T-28 second review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    int asked = 0;
    for (const auto& state : allStates())
    {
        state.enter (rig);
        juce::Component* container = rig.editor.get();
        if (auto* dialog = rig.frame().getDialog())
            container = dialog;
        for (auto* stop : tabStops (*container))
        {
            stop->grabKeyboardFocus();
            REQUIRE (WindowRig::focused() == stop);
            INFO (state.name << ": " << describe (*stop));
            const auto before = snapshot (rig);
            CHECK_FALSE (rig.key (juce::KeyPress (juce::KeyPress::F5Key)));
            if (! isTextField (*stop))
                CHECK_FALSE (rig.key (juce::KeyPress ('a', juce::ModifierKeys(), 'a')));
            CHECK (snapshot (rig) == before);
            CHECK (WindowRig::focused() == stop);
            ++asked;
        }
    }
    CHECK (asked > 300);
}

TEST_CASE ("Space bar, JUCE's own focus: a failed save whose error window takes the system's focus leaves Esc and Tab to the window opened again (T-28 second review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& save = rig.editor->getBar().getSaveButton();
    auto& actions = rig.editor->getBar().getActions();
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (rig.temp.dir.getChildFile ("Banks").replaceWithText ("a file")); // the bank cannot be written: its folder cannot be made
    for (const bool lostBefore : { true, false }) // the plugin window hears of it before or after the Save window opens again
        for (const bool byKey : { false, true })
            for (const bool escape : { true, false })
            {
                INFO ("lost before: " << lostBefore << ", by key: " << byKey << ", then " << (escape ? "Esc" : "Tab"));
                actions.setErrorHandler ([&rig, lostBefore] (const juce::String&) {
                    if (lostBefore)
                        rig.setWindowFocus (false);
                });
                if (byKey)
                    rig.returnKeyOn (save, save.onClick);
                else
                    rig.click (save);
                auto& first = rig.saveWindow();
                first.setNameText ("Taken");
                if (byKey)
                    rig.returnKeyOn (first.getSaveButton(), first.getSaveButton().onClick);
                else
                    rig.click (first.getSaveButton());
                if (! lostBefore)
                    rig.setWindowFocus (false);
                rig.setWindowFocus (true); // the error window is answered
                auto& again = rig.saveWindow();
                CHECK (again.nameText() == "Taken");
                if (! byKey)
                    CHECK_FALSE (rig.space());
                if (escape)
                {
                    const bool inField = WindowRig::focused() == &again.getNameField();
                    CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
                    if (inField) // JUCE posts a field's Esc as a message, and there is no message loop here
                        again.getNameField().onEscapeKey();
                    CHECK_FALSE (rig.frame().isDialogOpen());
                }
                else
                {
                    CHECK (rig.key (juce::KeyPress (juce::KeyPress::tabKey)));
                    CHECK (again.isParentOf (WindowRig::focused()));
                }
                rig.closeSaveWindow();
            }
}

TEST_CASE ("Space bar, JUCE's own focus: Esc in a popup menu over the Save window closes the menu only (T-28 second review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& w = rig.openSaveWindow();
    for (juce::Component* focus : { static_cast<juce::Component*> (&w.getCancelButton()), static_cast<juce::Component*> (rig.editor.get()) })
    {
        focus->grabKeyboardFocus();
        juce::PopupMenu menu;
        menu.addItem (1, "A1");
        int result = -1;
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (w.getCancelButton()), [&result] (int r) { result = r; });
        REQUIRE (juce::ModalComponentManager::getInstance()->getNumModalComponents() == 1);
        CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
        FlushModals::run();
        CHECK (result == 0);
        CHECK (rig.frame().isDialogOpen());
    }
    rig.editor->grabKeyboardFocus();
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (rig.frame().isDialogOpen());
}

// Says nothing by itself: the sanitizer builds read it (a listener that outlives what it listens to, or the reverse).
TEST_CASE ("Space bar, JUCE's own focus: the editor goes with the Save window open, closed from its own key or never opened (T-28 second review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const juce::KeyPress esc (juce::KeyPress::escapeKey), tab (juce::KeyPress::tabKey);
    for (int how = 0; how < 5; ++how)
    {
        WindowRig rig;
        if (how > 0)
        {
            auto& w = rig.openSaveWindow();
            if (how == 2) // the redirect closes it, from a listener of the editor
            {
                rig.editor->grabKeyboardFocus();
                CHECK (rig.key (esc));
            }
            if (how == 3) // its own keyPressed closes it; then another one
            {
                ui::focusSurface (w);
                CHECK (rig.key (esc));
                rig.openSaveWindow();
            }
            if (how == 4) // another state, with a control of its own
            {
                rig.closeSaveWindow();
                rig.openSaveWindow (m::SaveAsk::OtherVersion);
                CHECK (rig.key (tab));
            }
        }
        // The editor leaves its window and comes back; then it is closed and another one opens in the same window.
        rig.window->removeChildComponent (rig.editor.get());
        rig.window->addAndMakeVisible (*rig.editor);
        rig.editor->grabKeyboardFocus();
        rig.key (tab);
        rig.window->removeAllChildren();
        rig.editor.reset();
        rig.key (tab);
        rig.open();
        rig.window->addAndMakeVisible (*rig.editor);
        rig.editor->grabKeyboardFocus();
        CHECK (rig.key (tab));
        CHECK_FALSE (rig.key (esc));
    }
}

TEST_CASE ("Space bar, JUCE's own focus: Tab goes to the first and Shift+Tab to the last place of the Save window, from the window and from behind it (T-28 second review)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& w = rig.openSaveWindow();
    const auto inside = tabStops (w);
    REQUIRE (inside.size() > 2);
    for (const bool fromBehind : { false, true })
        for (const bool backwards : { false, true })
        {
            INFO ("from behind: " << fromBehind << ", backwards: " << backwards);
            if (fromBehind)
                rig.editor->grabKeyboardFocus();
            else
                ui::focusSurface (w);
            CHECK (rig.key (juce::KeyPress (juce::KeyPress::tabKey, juce::ModifierKeys (backwards ? juce::ModifierKeys::shiftModifier : 0), 0)));
            CHECK (WindowRig::focused() == (backwards ? inside.back() : inside.front()));
        }
}

// What was an open point of T-28's second review (the slot chooser of the old window): a click on a disabled button of the
// window ends the typing in the name field.
TEST_CASE ("Space bar, JUCE's own focus: a click on the disabled Replace button (User is full) leaves the space bar to the host or the field (T-28)", "[ui][space]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& w = rig.openSaveWindow (m::SaveAsk::Full);
    REQUIRE_FALSE (w.getSaveButton().isEnabled());
    rig.click (w.getNameField());
    REQUIRE (WindowRig::focused() == &w.getNameField());
    rig.clickAt (rig.pointOf (w.getSaveButton()));
    CHECK (rig.frame().isDialogOpen());
    CHECK (WindowRig::focused() == &w); // the typing in the field has ended
    CHECK_FALSE (rig.space());
}

TEST_CASE ("Space bar, JUCE's own focus: the Save window: opened with a press Return saves from the window itself; opened with a key the name is selected, and typing replaces it (F-12)", "[ui][space][user-bank]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& save = rig.editor->getBar().getSaveButton();
    auto& pm = rig.proc.getPresets();
    const juce::KeyPress enter (juce::KeyPress::returnKey);
    const auto window = [&rig] {
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        return w;
    };
    rig.click (save);
    auto* w = window();
    REQUIRE (WindowRig::focused() == w);
    CHECK_FALSE (rig.space()); // the host's
    REQUIRE (rig.key (enter));
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK (pm.firstEmptySlot() == 1);

    pm.showFactoryBankFirstProgram();
    rig.tick();
    save.grabKeyboardFocus();
    REQUIRE (rig.key (enter));
    save.onClick(); // JUCE posts a button's Return as a message, and there is no message loop here
    w = window();
    REQUIRE (WindowRig::focused() == &w->getNameField());
    CHECK (w->getNameField().getText().isNotEmpty());
    CHECK (w->getNameField().getHighlightedText() == w->getNameField().getText());
    CHECK (rig.key (juce::KeyPress ('Q', juce::ModifierKeys(), 'Q')));
    CHECK (w->nameText() == "Q");
    CHECK (rig.space()); // a text field types it
    w->getNameField().onReturnKey();
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK (pm.userSlotMeta (1).name == "Q");
    CHECK (pm.firstEmptySlot() == 2);
}
