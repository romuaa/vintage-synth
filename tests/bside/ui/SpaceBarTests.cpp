// The space bar in B-Side's editor (task T-28): it starts and stops the host, and types a space only while a text field has
// the focus. A space press that no component uses is what the host receives. The pattern of tests/ui/SpaceBarTests.cpp.
//
// No test depends on the operating system's keyboard focus. The component that would take the focus is computed by the
// rule JUCE applies (Component::grabKeyboardFocusInternal), and the key goes the way ComponentPeer::handleKeyPress sends it:
// to that component's key listeners and the component itself, then up through its parents until one uses it.
#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"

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

/** The controls that use the space bar themselves today (finding T-28, hidden test below; each is also what a Tab user gets).
    A class added to this list is a new place where the host does not get the space bar. */
bool usesSpaceItself (juce::Component& c)
{
    const auto kind = kindOf (c);
    for (const char* user : { "Toggle", "PowerSwitch", "LimitChip", "NameButton", "RadioButton", "ToneSourceSwitch", "ChipStrip", "NoteLine", "PageRail::Button", "StepTypeToggle::Button", "SaveWindow::PartSwitch", "FilterModeToggles::Button", "TableLink", "MistakeList" })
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

    ui::SaveWindow& openSaveWindow()
    {
        auto& bar = editor->getBar();
        bar.getActions().saveAs (bar.getSaveButton());
        auto* w = dynamic_cast<ui::SaveWindow*> (frame().getDialog());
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
    for (const auto what : { m::SaveWhat::Program, m::SaveWhat::Tone })
        states.push_back ({ juce::String ("Save window, ") + (what == m::SaveWhat::Tone ? "one tone" : "program"),
                            [leave, what] (SpaceRig& rig) {
                                leave (rig);
                                showPage (rig, kBrowserPage, 0);
                                rig.openSaveWindow().chooseWhat (what);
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

TEST_CASE ("B-Side space bar: types a space in the Save window's name field, for a program and for a tone (T-28)", "[bside-ui][space]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SpaceRig rig;
    for (const auto what : { m::SaveWhat::Program, m::SaveWhat::Tone })
    {
        auto& w = rig.openSaveWindow();
        w.chooseWhat (what);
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

        // After a mouse click anywhere. A control of usesSpaceItself() is the finding below: for it, everything above it
        // must still let the key through.
        for (auto* clicked : clickTargets (*rig.editor))
        {
            auto* focused = focusAfterClick (*clicked);
            if (focused == nullptr)
                focused = rig.editor.get();
            if (isTextField (*focused))
                continue;
            auto* start = usesSpaceItself (*focused) ? focused->getParentComponent() : focused;
            INFO ("clicked " << describe (*clicked) << ", focused " << describe (*focused));
            CHECK_FALSE (dispatch (*start, spaceKey()));
            CHECK (snapshot (rig) == untouched);
            ++pressed;
        }
    }
    CHECK (pages.size() == bs::ui::kBSidePageNames.size()); // a page added to the editor must be in allPages()
    CHECK (pressed > 500);
}

// Finding T-28 (open): these controls take the focus on a mouse click and then use the space bar, so the host does not get it.
// A click on an empty part of the frame or of a page hands the focus to the first control inside it, so it counts too. The list
// is by the focus the click gives, before the clicked component acts, so it can name more than a user meets:
// the LIMIT chip and the level meter move it to the popover they open; a row of the mistake list moves it to the text.
TEST_CASE ("B-Side space bar: a mouse click on a control does not take the space bar from the host (T-28)", "[.t28-finding]")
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
    const std::set<juce::String> expected { "ChipStrip", "FilterModeToggles::Button", "LimitChip", "MistakeList", "NameButton", "NoteLine", "PageRail::Button", "PowerSwitch", "RadioButton", "SaveWindow::PartSwitch", "StepTypeToggle::Button", "TableLink", "Toggle", "ToneSourceSwitch" };
    CHECK (users == expected);
}
