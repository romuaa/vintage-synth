// The space bar in B-Side's editor (task T-28): it starts and stops the host, and types a space only while a text field has
// the focus. A space press that no component uses is what the host receives. The pattern of tests/ui/SpaceBarTests.cpp.
//
// No test depends on the operating system's keyboard focus. The component that would take the focus is computed by the
// rule JUCE applies (Component::grabKeyboardFocusInternal), and the key goes the way ComponentPeer::handleKeyPress sends it:
// to that component's key listeners and the component itself, then up through its parents until one uses it.
#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"

#include "../../support/ui/SaveWindowStates.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/graphs/GraphView.h"
#include "common/ui/graphs/KeyboardStrip.h"
#include "common/ui/pages/BrowserPage.h"
#include "bside/ui/TablePage.h"
#include "bside/ui/TableTextEditor.h"

#include <algorithm>
#include <set>
#include <vector>

using namespace bs::itest;
using vs::itest::classNameOf;
using vs::itest::forEachVisible;
using vs::itest::typeNameOf;
namespace ui = vs::ui;
namespace m = vs::ui::model;

namespace
{
constexpr int kTablePage = 2, kArpSeqPage = 4, kBrowserPage = 6;

juce::KeyPress spaceKey() { return juce::KeyPress (juce::KeyPress::spaceKey, juce::ModifierKeys(), ' '); }

/** True when a component used the key; false when it would reach the host. */
bool dispatch (juce::Component& focused, const juce::KeyPress& key)
{
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
    {
        // The table text editor is a key listener of its code component: listeners are asked first.
        if (dynamic_cast<juce::CodeEditorComponent*> (c) != nullptr)
            if (auto* table = dynamic_cast<bs::ui::TableTextEditor*> (c->getParentComponent()); table != nullptr && table->takeKey (key))
                return true;
        if (c->keyPressed (key))
            return true;
    }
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
    for (const char* user : { "Toggle", "PowerSwitch", "LimitChip", "NameButton", "RadioButton", "ToneSourceSwitch", "ChipStrip", "NoteLine", "PageRail::Button", "StepTypeToggle::Button", "FilterModeToggles::Button", "TableLink", "MistakeList" })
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
        if (auto* code = dynamic_cast<juce::CodeEditorComponent*> (&c))
            out << code->getDocument().getAllContent() << ";";
    });
    return out;
}

struct TempDir
{
    juce::File dir { juce::File::createTempFile ("bsspace") };
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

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
        auto* w = dynamic_cast<vs::ui::SaveWindow*> (frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    }

    void closeSaveWindow()
    {
        if (auto* w = dynamic_cast<ui::SaveWindow*> (frame().getDialog()))
            w->cancel();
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
    // The list of mistakes is shown only while the text has one.
    for (int part = 0; part < 2; ++part)
        states.push_back ({ "table text with a mistake, part " + juce::String (part), [leave, part] (SpaceRig& rig) {
                               leave (rig);
                               showPage (rig, kTablePage, part);
                               auto& text = rig.editor->getTablePage (part).getTextEditor();
                               text.getDocument().replaceAllContent ("bside-table 1\n[wave1]\nfrobnicate\n");
                               rig.tick(); // the check runs 150 ms after the last change
                               rig.tick (500.0);
                               rig.tick();
                               REQUIRE (text.getMistakeRows() > 0);
                           } });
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

TEST_CASE ("B-Side space bar: types a space in the Save window's name field, in every state that has it (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    for (const auto ask : { m::SaveAsk::NewProgram, m::SaveAsk::OtherVersion, m::SaveAsk::Full })
    {
        auto& w = rig.openSaveWindow (ask);
        requireTypesSpace (w.getNameField());
        CHECK (rig.frame().isDialogOpen()); // the space pressed nothing
        rig.closeSaveWindow();
    }
}

TEST_CASE ("B-Side space bar: types a space in the Browser's search field (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    showPage (rig, kBrowserPage, 0);
    auto& search = rig.editor->getBrowserPage().getSearchBox();
    requireTypesSpace (search);
}

TEST_CASE ("B-Side space bar: types a space in the table text, for both parts (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    for (int part = 0; part < 2; ++part)
    {
        showPage (rig, kTablePage, part);
        auto& table = rig.editor->getTablePage (part).getTextEditor();
        auto& code = table.getCodeEditor();
        REQUIRE (focusAfterClick (code) == &code);
        code.getDocument().replaceAllContent ({});
        CHECK (dispatch (code, juce::KeyPress ('a', juce::ModifierKeys(), 'a')));
        CHECK (dispatch (code, spaceKey()));
        CHECK (dispatch (code, juce::KeyPress ('b', juce::ModifierKeys(), 'b')));
        CHECK (code.getDocument().getAllContent() == "a b");
    }
}

TEST_CASE ("B-Side space bar: types a space in the typed value field of every control and graph handle (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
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

TEST_CASE ("B-Side space bar: with no text field focused the editor leaves it to the host, on every page (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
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
    CHECK (pages.size() == bs::ui::kBSidePageNames.size()); // a page added to the editor must be in allPages()
    CHECK (pressed > 500);
}

// The same rule named by control, so that a failure says which ones. A click on an empty part of the frame or of a page
// hands the focus to the first control inside it, so it counts too.
TEST_CASE ("B-Side space bar: a mouse click on a control does not take the space bar from the host (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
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

TEST_CASE ("B-Side space bar: a control focused by Tab uses it if it is one of the button-like controls, else the host gets it (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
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
    const std::set<juce::String> expected { "ChipStrip", "FilterModeToggles::Button", "LimitChip", "MistakeList", "NameButton", "NoteLine", "PageRail::Button", "PowerSwitch", "RadioButton", "StepTypeToggle::Button", "TableLink", "Toggle", "ToneSourceSwitch" };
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
    bool isFocused() const override { return true; }
    void grabFocus() override {}
    void repaint (const juce::Rectangle<int>&) override {}
    void performAnyPendingRepaintsNow() override {}
    void setAlpha (float) override {}
    juce::StringArray getAvailableRenderingEngines() override { return { "None" }; }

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
    void loseAndRegainWindowFocus()
    {
        window->getPeer()->handleFocusLoss();
        window->getPeer()->handleFocusGain();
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

TEST_CASE ("B-Side space bar, JUCE's own focus: after a press on anything it goes to the host or into a text field (T-28 review)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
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

TEST_CASE ("B-Side space bar, JUCE's own focus: a button of the table text that disables or hides itself leaves it to the host (T-28 review)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    showPage (rig, kTablePage, 0);
    auto& table = rig.editor->getTablePage (0).getTextEditor();
    const auto typeMistake = [&] {
        table.getDocument().replaceAllContent ("bside-table 1\n[wave1]\nfrobnicate\n");
        rig.tick();
        rig.tick (500.0); // the check runs 150 ms after the last change
        rig.tick();
        REQUIRE (table.getMistakeRows() > 0);
    };
    const auto clickAndPress = [&] (juce::Component& button) {
        rig.click (button);
        INFO ("focused " << WindowRig::focusName());
        CHECK_FALSE (rig.space());
    };
    typeMistake();
    clickAndPress (table.getRevertButton());
    CHECK_FALSE (table.getRevertButton().isEnabled());
    typeMistake();
    clickAndPress (table.getClearButton());
    CHECK_FALSE (table.getClearButton().isEnabled());
    typeMistake();
    auto& presets = rig.proc.getPresets();
    REQUIRE (presets.selectProgram ((presets.currentIndex() + 1) % presets.bankSize())); // brings another table
    rig.tick();
    REQUIRE (table.getKeepButton().isShowing());
    clickAndPress (table.getKeepButton());
    CHECK_FALSE (table.getKeepButton().isShowing());
    // A row of the list jumps to the text, which then takes the space.
    rig.click (table.getMistakeList());
    CHECK (WindowRig::focused() == &table.getCodeEditor());
}

TEST_CASE ("B-Side space bar, JUCE's own focus: a click on the empty part of the Filter page and of the page rail ends a typed value (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    for (const auto& [page, part] : { std::pair<int, int> { 1, 0 }, std::pair<int, int> { 1, 1 } })
    {
        showPage (rig, page, part);
        for (juce::Component* area : { rig.frame().currentPageComponent(), static_cast<juce::Component*> (&rig.frame().getRail()) })
        {
            juce::Point<int> empty (-1, -1);
            for (int y = 1; y < rig.editor->getHeight() && empty.x < 0; y += 4)
                for (int x = 1; x < rig.editor->getWidth() && empty.x < 0; x += 4)
                    if (rig.editor->getComponentAt (juce::Point<int> (x, y)) == area)
                        empty = { x, y };
            INFO (describe (*area));
            REQUIRE (empty.x >= 0);
            rig.byId ("master.volume").grabKeyboardFocus();
            CHECK (rig.key (juce::KeyPress (juce::KeyPress::returnKey)));
            REQUIRE (WindowRig::focused() != nullptr);
            REQUIRE (isTextField (*WindowRig::focused()));
            rig.clickAt (empty);
            CHECK (WindowRig::focused() == rig.editor.get());
            CHECK_FALSE (rig.space());
        }
    }
}

TEST_CASE ("B-Side space bar, JUCE's own focus: the Save window by the mouse and by Return, Esc after the plugin window's focus came back (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    auto& save = rig.editor->getBar().getSaveButton();
    rig.click (save);
    REQUIRE (rig.frame().isDialogOpen());
    CHECK (WindowRig::focused() == rig.frame().getDialog());
    CHECK_FALSE (rig.space());
    rig.loseAndRegainWindowFocus();
    CHECK (WindowRig::focused() == rig.frame().getDialog());
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK (WindowRig::focused() == &save);
    CHECK (rig.key (juce::KeyPress (juce::KeyPress::returnKey))); // JUCE posts the click; there is no message loop here
    save.onClick();
    REQUIRE (rig.frame().isDialogOpen());
    CHECK (WindowRig::focused() == tabStops (*rig.frame().getDialog()).front());
}

TEST_CASE ("B-Side space bar, JUCE's own focus: Esc and Tab in the table text are the text's, behind an open Save window the window's (T-28 second review)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    const juce::KeyPress esc (juce::KeyPress::escapeKey), tab (juce::KeyPress::tabKey);
    showPage (rig, kTablePage, 0);
    auto& code = rig.editor->getTablePage (0).getTextEditor().getCodeEditor();
    const auto text = [&code] { return code.getDocument().getAllContent(); };
    const auto before = text();
    for (const bool escape : { true, false })
    {
        rig.click (rig.editor->getBar().getSaveButton());
        REQUIRE (rig.frame().isDialogOpen());
        code.grabKeyboardFocus();
        REQUIRE (WindowRig::focused() == &code);
        CHECK (rig.key (escape ? esc : tab));
        CHECK (rig.frame().isDialogOpen() != escape);
        CHECK (text() == before);
        if (! escape)
        {
            CHECK (rig.frame().getDialog()->isParentOf (WindowRig::focused()));
            CHECK (rig.key (esc)); // in the name field: JUCE posts it as a message, and there is no message loop here
            auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
            REQUIRE (w != nullptr);
            REQUIRE (WindowRig::focused() == &w->getNameField());
            w->getNameField().onEscapeKey();
        }
        CHECK_FALSE (rig.frame().isDialogOpen());
    }
    code.grabKeyboardFocus();
    CHECK (rig.key (tab)); // types spaces, as before
    CHECK (WindowRig::focused() == &code);
    CHECK (text() != before);
    CHECK (rig.key (esc)); // leaves the text
    CHECK (WindowRig::focused() != &code);
}

TEST_CASE ("B-Side space bar, JUCE's own focus: a click on the empty part of the Filter page leaves the focus on a control of the page (T-28 second review)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    WindowRig rig;
    showPage (rig, 1, 0);
    auto* page = rig.frame().currentPageComponent();
    REQUIRE (page != nullptr);
    juce::Point<int> empty (-1, -1);
    for (int y = 1; y < rig.editor->getHeight() && empty.x < 0; y += 4)
        for (int x = 1; x < rig.editor->getWidth() && empty.x < 0; x += 4)
            if (rig.editor->getComponentAt (juce::Point<int> (x, y)) == page)
                empty = { x, y };
    REQUIRE (empty.x >= 0);
    int kept = 0;
    for (auto* stop : tabStops (*page))
    {
        stop->grabKeyboardFocus();
        rig.clickAt (empty);
        INFO (describe (*stop));
        CHECK (WindowRig::focused() == stop);
        ++kept;
    }
    CHECK (kept > 3);
}

TEST_CASE ("B-Side space bar, JUCE's own focus: the Save window: opened with a press Return saves from the window itself; opened with a key the name is selected, and typing replaces it (F-12)", "[bside-ui][space][user-bank]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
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
