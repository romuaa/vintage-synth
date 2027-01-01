// B-Side's save flow (docs/architecture.md 6b.6 and 6b.7; docs/ui/save-design.md R13, R18, R19 and the texts of
// docs/ui/user-bank-design.md): the shared Save window, confirmations, Current program line and More... menu run in
// B-Side's editor with its own files (.bsprog, .bstone, .bsbank). The model itself is tested once, in
// tests/ui/SaveFlowTests.cpp; the User bank's rules for this plugin in UserBankTests.cpp.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "../../support/UserBank.h"
#include "../../support/FailingSave.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <algorithm>
#include <cmath>
#include <thread>
#include <utility>

using namespace bs::itest;
namespace m = vs::ui::model;

namespace
{
constexpr int kBrowserPage = 6;

struct TempDir
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_save_" + juce::Uuid().toString());
    TempDir() { dir.createDirectory(); }
    ~TempDir() { dir.deleteRecursively(); }
};

struct Said
{
    juce::StringArray messages, errors;
    juce::File answer;
    juce::StringArray questions;                   // R24: each question asked, in order
    std::optional<bool> discardAnswer { true };   // answers at once (true: Discard changes); empty: keeps the callback
    std::vector<std::function<void (bool)>> pendingAnswers;
    std::vector<vs::presets::PresetActions::FileRequest> requests;
    std::vector<juce::PopupMenu> menus;
    std::vector<std::function<void (int)>> menuCallbacks;
    void install (vs::presets::PresetActions& a)
    {
        a.setMessageHandler ([this] (const juce::String& t) { messages.add (t); });
        a.setErrorHandler ([this] (const juce::String& e) { errors.add (e); });
        a.setWarningHandler ([this] (const juce::String& t) { messages.add (t); }); // R26: a message of its own
        a.setDiscardAsker ([this] (const juce::String& q, std::function<void (bool)> answerNow) {
            questions.add (q);
            if (discardAnswer.has_value())
                answerNow (*discardAnswer);
            else
                pendingAnswers.push_back (std::move (answerNow));
        });
        a.setFileSource ([this] (const vs::presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
            requests.push_back (r);
            if (answer != juce::File())
                done (answer);
        });
        a.setMenuRunner ([this] (juce::PopupMenu menu, juce::Component&, std::function<void (int)> done) {
            menus.push_back (std::move (menu));
            menuCallbacks.push_back (std::move (done));
        });
    }
    void clear()
    {
        messages.clear();
        errors.clear();
        requests.clear();
    }
};

struct SaveRig : EditorRig
{
    TempDir temp;
    SaveRig()
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        editor->setVisible (true);
        showPage (*this, kBrowserPage, 0);
    }
    vs::presets::PresetManager& pm() { return proc.getPresets(); }
    vs::ui::BrowserPage& page() { return editor->getBrowserPage(); }
    vs::ui::EditorFrame& frame() { return editor->getFrame(); }
    vs::presets::PresetBar& bar() { return editor->getBar(); }
    void change (float hz) { set ("lower.tick.free_hz", hz); }
    juce::File makeUserBank()
    {
        const auto file = pm().getLocations().banks().getChildFile ("mine.bsbank");
        REQUIRE (vs::tsupport::adoptAsUserBank (pm(), file, "My Bank").isEmpty());
        REQUIRE (pm().selectProgram (0));
        return file;
    }
    vs::ui::SaveWindow& openWindow()
    {
        bar().getActions().saveAs (bar().getSaveButton());
        auto* w = dynamic_cast<vs::ui::SaveWindow*> (frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    }
};

bool pressKey (juce::Component& focused, const juce::KeyPress& key)
{
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed (key))
            return true;
    return false;
}

std::vector<juce::Component*> tabOrder (juce::Component& container)
{
    std::vector<juce::Component*> order;
    auto traverser = container.createKeyboardFocusTraverser();
    REQUIRE (traverser != nullptr);
    auto* c = traverser->getDefaultComponent (&container);
    for (int guard = 0; c != nullptr && guard < 100 && std::find (order.begin(), order.end(), c) == order.end(); ++guard)
    {
        order.push_back (c);
        c = traverser->getNextComponent (c);
    }
    return order;
}
} // namespace

TEST_CASE ("B-Side save: Save stores in place only in a slot of its own, else opens the Save window (R40, R13)", "[bside-ui][save]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& frame = rig.frame();
    REQUIRE (pm.selectProgram (2));
    rig.change (31.0f);
    rig.bar().getSaveButton().onClick();
    REQUIRE (frame.isDialogOpen());
    CHECK_FALSE (pm.getLocations().banks().exists());
    CHECK (pm.isModified());
    dynamic_cast<vs::ui::SaveWindow*> (frame.getDialog())->cancel();
    CHECK (frame.lastFocusReturn() == &rig.bar().getSaveButton());

    const auto file = rig.makeUserBank();
    REQUIRE (pm.selectProgram (4));
    rig.change (32.0f);
    const auto name = pm.currentName();
    rig.bar().getSaveButton().onClick();
    CHECK_FALSE (frame.isDialogOpen());
    CHECK_FALSE (pm.isModified());
    REQUIRE (frame.isShowingMessage());
    CHECK (frame.getHelpLine().getText() == "Saved \"" + name + "\" into A5 of \"My Bank\".");
    CHECK (frame.messageMilliseconds() == 8000);
    CHECK (file.existsAsFile());
}

TEST_CASE ("B-Side save: the window asks for the name and says where the program goes; its More... offers B-Side's own files (R40, R50)", "[bside-ui][save]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.bar().getActions());
    REQUIRE (pm.selectProgram (2));
    rig.change (31.0f);
    auto& w = rig.openWindow();
    CHECK (w.factoryLineShown());
    CHECK (w.targetText() == "Goes into User A1, the first free slot.");
    CHECK (w.nameText() == pm.currentName());
    w.showMore();
    REQUIRE (said.menus.size() == 1);
    juce::StringArray items;
    for (juce::PopupMenu::MenuItemIterator it (said.menus[0]); it.next();)
        items.add (it.getItem().text);
    CHECK (items == juce::StringArray { "Save what you hear", "As a program file...", "Lower part only, as a tone file...", "Upper part only, as a tone file..." });
    w.setNameText ("Chip Lead");
    said.menuCallbacks[0] (vs::presets::PresetActions::kSaveTone);
    CHECK_FALSE (rig.frame().isDialogOpen());
    REQUIRE (said.requests.size() == 1);
    CHECK (said.requests[0].extension == ".bstone");
    CHECK (said.requests[0].suggestedName == "Chip Lead Lower");

    rig.makeUserBank(); // a bank file: no factory program any more
    auto& other = rig.openWindow();
    CHECK_FALSE (other.factoryLineShown());
    other.cancel();
}

TEST_CASE ("B-Side save: confirmations for a new bank, a program file and a tone file; a failure is an error only (R13, R19)", "[bside-ui][save]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.bar().getActions());
    REQUIRE (pm.selectProgram (2));
    rig.change (31.0f);
    const auto programName = pm.currentName();

    said.answer = pm.getLocations().banks().getChildFile ("My bank.bsbank");
    rig.bar().getActions().handleMoreChoice (vs::presets::PresetActions::kIntoNewBank);
    REQUIRE (said.requests.size() == 1);
    CHECK (said.requests[0].extension == ".bsbank");
    CHECK (said.requests[0].suggestedName == "My bank");
    REQUIRE (said.messages.size() == 1);
    CHECK (said.messages[0]
           == "Saved \"" + programName + "\" into A1 of the new bank \"My bank\" (Banks folder). The grid now shows it; the factory bank is unchanged.");

    said.clear();
    pm.initialise(); // in no slot: the program becomes the file's (R6)
    said.answer = pm.getLocations().programs().getChildFile ("Chip Lead.bsprog");
    auto& w = rig.openWindow();
    w.setNameText ("Chip Lead");
    w.saveToFile (vs::presets::PresetActions::kSaveProgram);
    REQUIRE (said.messages.size() == 1);
    CHECK (said.requests[0].extension == ".bsprog");
    CHECK (said.messages[0] == "Saved a copy of \"Chip Lead\" as Chip Lead.bsprog in "
                                  + juce::String (m::shortFolder (vs::presets::PresetActions::pathText (said.answer, pm.getLocations().programs()).toStdString())) + ".");
    rig.tick();
    CHECK (rig.page().currentLineText() == "Current program: \"Chip Lead\", in no slot (from a program file). Save puts it into User.");

    said.clear();
    said.answer = pm.getLocations().tones().getChildFile ("Chip Lead Lower.bstone");
    auto& t = rig.openWindow();
    t.saveToFile (vs::presets::PresetActions::kSaveTone);
    REQUIRE (said.messages.size() == 1);
    CHECK (said.requests[0].extension == ".bstone");
    CHECK (said.requests[0].suggestedName == "Chip Lead Lower");
    CHECK (said.messages[0] == "Saved the Lower part's sound as Chip Lead Lower.bstone (Tones folder). Nothing else changed.");

    said.clear();
    said.answer = rig.temp.dir.getChildFile ("Away.bsbank");
    rig.bar().getActions().saveIntoNewBank ({});
    REQUIRE (said.messages.size() == 2); // R26: the confirmation, then the warning as a message of its own
    CHECK (said.messages[1] == "Songs find banks only in the Banks folder, so this one will be reported as not found when a song is reopened.");

    said.clear();
    const auto folder = pm.getLocations().programs().getChildFile ("Taken.bsprog");
    REQUIRE (folder.createDirectory());
    said.answer = folder;
    rig.bar().getActions().saveProgramFile ("Taken");
    CHECK (said.messages.isEmpty());
    CHECK (said.errors.size() == 1);
}

TEST_CASE ("B-Side save: the Current program line, the Browser's texts and the More... menu", "[bside-ui][save]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& page = rig.page();
    REQUIRE (pm.selectProgram (2));
    rig.tick();
    const auto name = pm.currentName();
    CHECK (page.currentLineText() == "Current program: Factory A3 \"" + name + "\".");
    rig.change (31.0f);
    rig.tick();
    CHECK (page.currentLineText() == "Current program: Factory A3 \"" + name + "\" *, changed. Save puts your version into User.");
    CHECK (page.noteText() == "The 64 programs that come with the plugin. They never change.");
    pm.initialise();
    rig.tick();
    CHECK (page.currentLineText() == "Current program: \"Init\" *, in no slot. Save puts it into User.");
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (10));
    rig.tick();
    CHECK (page.currentLineText() == "Current program: B3 \"" + pm.currentName() + "\" of \"My Bank\".");
    CHECK (page.noteText() == "Bank file \"My Bank\" (mine.bsbank). Save stores its programs back into it.");

    Said said;
    said.install (rig.bar().getActions());
    rig.bar().getMoreButton().onClick();
    REQUIRE (said.menus.size() == 1);
    std::vector<std::pair<juce::String, juce::String>> items;
    for (juce::PopupMenu::MenuItemIterator it (said.menus[0]); it.next();)
        if (! it.getItem().isSeparator)
            items.emplace_back (it.getItem().text, it.getItem().shortcutKeyDescription);
    const std::vector<std::pair<juce::String, juce::String>> expected {
        { "Save what you hear", "" },
        { "As a program file...", "" },
        { "Lower part only, as a tone file...", "" },
        { "Upper part only, as a tone file...", "" },
        { "Load", "" },
        { "Program file...", "both parts and all settings" },
        { "Tone file into Lower...", "one part's sound" },
        { "Tone file into Upper...", "one part's sound" },
        { "Bank files (64 programs in one file)", "" },
        { "Open bank file...", "" },
        { "Save \"My Bank\" as a bank file...", "" },
        { "Save this program into a bank file...", "" },
        { "Save this program into a new bank file...", "" },
    };
    CHECK (items == expected);
}

TEST_CASE ("B-Side save: the extension is added behind a name with a dot, and a file of that longer name is asked about first", "[bside-ui][save]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    said.discardAnswer = false; // Cancel
    const auto folder = rig.temp.dir.getChildFile ("Out");
    REQUIRE (folder.createDirectory());
    const auto& inst = pm.getSchema().instrument();
    std::function<void()> save;
    juce::String extension;
    SECTION ("a new bank")
    {
        save = [&] { actions.saveIntoNewBank ({}); };
        extension = inst.bankExtension;
    }
    SECTION ("a program file")
    {
        save = [&] { actions.saveProgramFile(); };
        extension = inst.programExtension;
    }
    SECTION ("a tone file")
    {
        save = [&] { actions.saveToneFile (0); };
        extension = inst.toneExtension;
    }
    const auto neighbour = folder.getChildFile ("Live v1" + extension);
    REQUIRE (neighbour.replaceWithText ("kept"));
    const auto written = folder.getChildFile ("Live v1.5" + extension);
    pm.setBank ({}, juce::File());
    said.answer = folder.getChildFile ("Live v1.5");
    save();
    CHECK (written.existsAsFile());
    CHECK (neighbour.loadFileAsString() == "kept");
    CHECK (said.questions.isEmpty());

    REQUIRE (written.replaceWithText ("also kept"));
    pm.setBank ({}, juce::File());
    save();
    CHECK (said.questions == juce::StringArray { "\"Live v1.5" + extension + "\" exists already. Replace it?" });
    CHECK (written.loadFileAsString() == "also kept");
}

TEST_CASE ("B-Side save: the window keeps Tab inside it; Esc from every control closes it and the focus goes back", "[bside-ui][save][a11y]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    rig.makeUserBank();
    rig.change (31.0f);
    auto& opener = rig.page().getSaveAsButton();
    size_t controls = 0;
    for (size_t index = 0;; ++index)
    {
        rig.page().getActions().saveAs (opener);
        auto* w = dynamic_cast<vs::ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        const auto order = tabOrder (*w);
        controls = order.size();
        CHECK (w->isKeyboardFocusContainer());
        auto traverser = w->getCloseButton().createKeyboardFocusTraverser(); // what Tab and Shift+Tab use from inside the window
        REQUIRE (traverser != nullptr);
        for (auto* c : order)
        {
            CHECK (w->isParentOf (c));
            auto* next = traverser->getNextComponent (c);
            auto* previous = traverser->getPreviousComponent (c);
            CHECK ((next == nullptr || w->isParentOf (next)));
            CHECK ((previous == nullptr || w->isParentOf (previous)));
        }
        if (index >= order.size())
        {
            w->cancel();
            break;
        }
        INFO ("Esc on " << order[index]->getTitle());
        CHECK (pressKey (*order[index], juce::KeyPress (juce::KeyPress::escapeKey)));
        if (auto* field = dynamic_cast<juce::TextEditor*> (order[index]))
            static_cast<juce::Component&> (*field).handleCommandMessage (0x10003003); // the field reports Esc through a message
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (rig.frame().lastFocusReturn() == &opener);
    }
    CHECK (controls == 5); // name, More..., Cancel, Save, close
    CHECK (rig.pm().isModified());
}

namespace
{
struct ProgramSnapshot
{
    std::vector<float> values;
    juce::String name;
    int index = 0;
    bool detached = false, modified = false;
    bool operator== (const ProgramSnapshot& o) const
    {
        return values == o.values && name == o.name && index == o.index && detached == o.detached && modified == o.modified;
    }
};

ProgramSnapshot snapshotOf (SaveRig& rig)
{
    ProgramSnapshot s;
    auto& schema = rig.pm().getSchema();
    for (int i = 0; i < schema.numParams(); ++i)
        s.values.push_back (rig.proc.getState().getRawParameterValue (schema.spec (i).id)->load());
    s.name = rig.pm().currentName();
    s.index = rig.pm().currentIndex();
    s.detached = rig.pm().isDetached();
    s.modified = rig.pm().isModified();
    return s;
}
} // namespace

TEST_CASE ("B-Side: New blank program has its own group, and it and every bank file route ask before discarding a changed program (R23, R24)", "[bside-ui][save][discard]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& page = rig.page();
    CHECK (page.scratchHeadingText() == "Start from scratch");
    CHECK (page.getInitButton().getButtonText() == "New blank program");
    CHECK (page.getInitButton().getY() > page.getSaveButton().getBottom());

    const auto file = rig.makeUserBank();
    pm.setBank ({}, juce::File());
    Said barSaid, pageSaid;
    barSaid.install (rig.bar().getActions());
    pageSaid.install (page.getActions());
    barSaid.discardAnswer.reset();
    pageSaid.discardAnswer.reset();
    pageSaid.answer = barSaid.answer = file;
    rig.change (31.0f);
    rig.tick();
    const auto before = snapshotOf (rig);
    const auto question = "Discard your unsaved changes to \"" + before.name + "\"?";

    page.getInitButton().onClick();
    REQUIRE (pageSaid.questions.size() == 1);
    CHECK (pageSaid.questions[0] == question);
    CHECK (snapshotOf (rig) == before);
    pageSaid.pendingAnswers.back() (false);
    CHECK (snapshotOf (rig) == before);

    rig.bar().getActions().handleMoreChoice (vs::presets::PresetActions::kOpenBank);
    CHECK (barSaid.questions.size() == 1);
    barSaid.pendingAnswers.back() (false);
    page.getActions().handleMoreChoice (vs::presets::PresetActions::kOpenBank);
    CHECK (pageSaid.questions.size() == 2);
    pageSaid.pendingAnswers.back() (false);
    page.chooseBank (3);
    CHECK (pageSaid.questions.size() == 3);
    pageSaid.pendingAnswers.back() (false);
    CHECK (barSaid.requests.empty());
    CHECK (pageSaid.requests.empty());
    CHECK (snapshotOf (rig) == before);

    page.getActions().handleMoreChoice (vs::presets::PresetActions::kOpenBank); // the previous one was answered Cancel: asks again
    REQUIRE (pageSaid.pendingAnswers.size() == 4);
    pageSaid.pendingAnswers.back() (true);
    CHECK (pageSaid.requests.size() == 1);
    CHECK (pm.bankFile() == file);

    // Init: Discard starts blank; an unchanged program starts blank without a question.
    rig.change (31.0f);
    page.getInitButton().onClick();
    REQUIRE (pageSaid.pendingAnswers.size() == 5);
    pageSaid.pendingAnswers.back() (true);
    CHECK (pm.currentName() == "Init");
    pm.selectProgram (2);
    REQUIRE_FALSE (pm.isModified());
    const auto asked = pageSaid.questions.size();
    page.getInitButton().onClick();
    CHECK (pageSaid.questions.size() == asked);
    CHECK (pm.currentName() == "Init");
}

TEST_CASE ("B-Side: a program change closes the Save window and the question (R25)", "[bside-ui][save][discard]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (3));
    Said said;
    said.install (rig.bar().getActions());
    said.install (rig.page().getActions());
    rig.change (31.0f);
    rig.tick();

    // R25: the window closes when another program is loaded, and nothing is saved.
    auto& w = rig.openWindow();
    (void) w;
    const auto epoch = pm.programEpoch();
    REQUIRE (pm.selectProgram (5));
    CHECK (pm.programEpoch() != epoch);
    rig.tick();
    CHECK_FALSE (rig.frame().isDialogOpen());

    // R25: an open question is dismissed the same way, and answering it later does nothing.
    rig.change (32.0f);
    said.discardAnswer.reset();
    rig.page().getInitButton().onClick();
    REQUIRE (said.pendingAnswers.size() == 1);
    CHECK (rig.page().getActions().isAsking());
    REQUIRE (pm.selectProgram (2));
    rig.tick();
    CHECK_FALSE (rig.page().getActions().isAsking());
    const auto name = pm.currentName();
    said.pendingAnswers[0] (true);
    CHECK (pm.currentName() == name);
}

TEST_CASE ("B-Side: R25 beyond a program change: a session restore, a host's restore on its own thread, a reopened window and the question", "[bside-ui][save][stale]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank();
    REQUIRE (pm.selectProgram (2));
    rig.change (27.0f);
    juce::MemoryBlock session; // the session's sound: program 2, changed
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (3));
    rig.change (31.0f);
    rig.tick();
    Said said;
    said.install (rig.bar().getActions());
    said.install (rig.page().getActions());
    const auto before = file.loadFileAsString();
    const auto restore = [&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); };
    const auto saidProgramChanged = [&] { return said.messages.contains (m::kProgramChanged); };

    SECTION ("a session restore while the window is open closes it; nothing is stored")
    {
        rig.openWindow();
        restore();
        rig.tick();
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (saidProgramChanged());
        CHECK (file.loadFileAsString() == before);
    }
    SECTION ("a host restores on its own thread (nobody tells the window), then Save: nothing is stored")
    {
        auto& w = rig.openWindow();
        std::thread host (restore);
        host.join();
        REQUIRE (rig.frame().isDialogOpen());
        w.commit();
        CHECK (said.errors.isEmpty());
        CHECK (saidProgramChanged());
        CHECK (file.loadFileAsString() == before);
    }
    SECTION ("a host restores right before the manager captures the sound: nothing is stored, no window opens again")
    {
        bool fired = false;
        pm.setBeforeCaptureHookForTest ([&] {
            if (fired)
                return;
            fired = true;
            std::thread host (restore);
            host.join();
        });
        auto& w = rig.openWindow();
        w.commit();
        pm.setBeforeCaptureHookForTest ({});
        REQUIRE (fired);
        CHECK (said.errors.isEmpty());
        CHECK (saidProgramChanged());
        CHECK (file.loadFileAsString() == before);
        CHECK_FALSE (pm.userBankFile().exists());
        CHECK_FALSE (rig.frame().isDialogOpen());
    }
    SECTION ("a window opened again after a failed save closes when the host changes the program")
    {
        int slot = -1; // User's file exists and cannot be written
        REQUIRE (pm.storeInUser (slot, "First").isEmpty());
        vs::tsupport::ReadOnlyFileScope readOnly (pm.userBankFile());
        REQUIRE (readOnly.stopsWrites());
        auto& w = rig.openWindow();
        w.commit();
        readOnly.release();
        REQUIRE (said.errors.size() == 1);
        REQUIRE (rig.frame().isDialogOpen()); // R29
        rig.proc.setCurrentProgram (7);
        rig.tick();
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (saidProgramChanged());
        CHECK (file.loadFileAsString() == before);
        CHECK (pm.firstEmptySlot() == 1); // User holds "First" only
    }
    SECTION ("the question is dismissed as Cancel by a session restore; a late Discard does nothing")
    {
        said.discardAnswer.reset();
        rig.page().getInitButton().onClick();
        REQUIRE (said.pendingAnswers.size() == 1);
        restore();
        rig.tick();
        CHECK_FALSE (rig.page().getActions().isAsking());
        const auto name = pm.currentName();
        said.pendingAnswers[0] (true);
        CHECK (pm.currentName() == name);
        CHECK (said.messages.isEmpty()); // the question says nothing when it is dismissed
    }
    SECTION ("the question after a host's restore on its own thread (no change message yet): Discard does nothing")
    {
        said.discardAnswer.reset();
        rig.page().getInitButton().onClick();
        REQUIRE (said.pendingAnswers.size() == 1);
        std::thread host (restore);
        host.join();
        const auto name = pm.currentName();
        said.pendingAnswers[0] (true);
        CHECK (name != "Init");
        CHECK (pm.currentName() == name);
    }
}

// Review of B-8 (R31) in B-Side's editor, which shares the bar, the Browser and the save flow but has pages of its own:
// while a host's program request from another thread is queued, Save in place stores into the slot of the current sound,
// the bar and the Browser show that slot, and once the poll applies the request every display follows it.
TEST_CASE ("B-Side save: while a host's program request is queued Save in place and the displays use the slot of the current sound (R31)", "[bside-ui][save][r31]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.bar().getActions());
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (5));
    const auto name5 = pm.currentName(), name7 = pm.programName (7);
    REQUIRE (name5 != name7);
    rig.change (37.0f);
    REQUIRE (pm.isModified());
    const auto hz = rig.proc.getState().getRawParameterValue ("lower.tick.free_hz")->load();
    const int hzIndex = pm.getSchema().indexOf ("lower.tick.free_hz");
    REQUIRE (hzIndex >= 0);
    const auto stored7 = pm.slotValue (7, hzIndex);
    rig.tick();

    std::thread ([&rig] { rig.proc.setCurrentProgram (7); }).join();
    REQUIRE (pm.currentIndex() == 7);
    rig.tick();
    const auto pos5 = pm.positionName (5), pos7 = pm.positionName (7);
    INFO ("bar: " << rig.bar().describe() << "; current line: " << rig.page().currentLineText());
    CHECK (rig.bar().describe().contains ("  " + pos5 + "  "));
    CHECK (rig.page().getGrid().current() == 5);
    CHECK (rig.page().currentLineText().contains (pos5));

    rig.bar().getActions().save (rig.bar().getSaveButton());
    INFO ("messages: " << said.messages.joinIntoString (" | ") << "; errors: " << said.errors.joinIntoString (" | "));
    CHECK (said.errors.isEmpty());
    CHECK (said.messages.joinIntoString (" | ").contains (" into " + pos5 + " of \"My Bank\""));
    CHECK (pm.programName (7) == name7);
    CHECK_FALSE (pm.slotValue (7, hzIndex) < stored7);
    CHECK_FALSE (pm.slotValue (7, hzIndex) > stored7);
    CHECK (std::abs (pm.slotValue (5, hzIndex) - hz) <= 1.0e-3f * std::max (1.0f, std::abs (hz)));

    pm.pollRequests();
    rig.tick();
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.currentName() == name7);
    CHECK (rig.bar().describe().contains ("  " + pos7 + "  "));
    CHECK (rig.page().getGrid().current() == 7);
    CHECK (rig.page().selectedSlot() == 7);
    CHECK (rig.page().currentLineText().contains (pos7));
}

// R32 (bug B-10) in B-Side's editor: a program the user chooses (the Browser, the bar's next button, "New blank program"
// after Discard) while a host's program request from another thread is queued drops the request: the host is told the
// user's program at once and the poll applies nothing.
TEST_CASE ("B-Side save: a program the user chooses while a host's program request is queued stays and the host is told it (R32)", "[bside-ui][save][r32]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.page().getActions());
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (5));
    rig.change (37.0f);
    REQUIRE (pm.isModified());
    rig.tick();
    std::thread ([&rig] { rig.proc.setCurrentProgram (9); }).join();
    REQUIRE (pm.currentIndex() == 9);

    int expected = -1;
    juce::String name;
    SECTION ("picked in the Browser")
    {
        rig.page().selectSlot (3);
        rig.page().loadSelected();
        expected = 3;
        name = pm.programName (3);
    }
    SECTION ("the bar's next button")
    {
        juce::Button* next = nullptr;
        for (auto* c : rig.bar().getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getButtonText() == ">")
                next = b;
        REQUIRE (next != nullptr);
        next->onClick();
        expected = 6; // from slot 5, which the bar shows; not 10
        name = pm.programName (6);
    }
    SECTION ("New blank program after Discard")
    {
        rig.page().getInitButton().onClick();
        CHECK (said.questions.size() == 1);
        expected = -1; // in no slot (R7): the host is told 0
        name = "Init";
    }
    CHECK (rig.proc.getCurrentProgram() == juce::jmax (0, expected));
    pm.pollRequests();
    rig.tick();
    CHECK (pm.isDetached() == (expected < 0));
    CHECK (pm.linkedIndex() == juce::jmax (0, expected));
    CHECK (pm.currentName() == name);
    CHECK (rig.proc.getCurrentProgram() == juce::jmax (0, expected));
    CHECK (rig.bar().describe().contains ("  " + (expected < 0 ? juce::String ("--") : pm.positionName (expected)) + "  "));
    CHECK (rig.page().getGrid().current() == expected);
}
