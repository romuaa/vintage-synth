// The User bank in the editor (docs/ui/user-bank-design.md R38 to R50, step 1; docs/architecture.md 6b.7), as scripts
// both plugins run: tests/ui/UserBankTests.cpp and tests/bside/ui/UserBankTests.cpp. The manager's own half of the
// rules is in tests/support/UserBankScript.h.
//
// Templates over the rig: the plugin's EditorRig with `presets()` and `temp.dir` (a temporary folder, its preset
// folder), an editor that shows the Browser, and the two static names `kProgramExtension` and `kBankExtension`. What
// another instance does is a file written here, without the manager of the rig.
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../UserBankScript.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

namespace vs::tsupport::userflow
{
namespace ub = vs::tsupport::userbank;
namespace m = vs::ui::model;
using presets::PresetActions;
using ub::bankIn;
using ub::bytesOf;
using ub::programNamed;
using ub::turnKnob;
using ub::userFile;
using ub::writeSlot;

/** Everything the two action objects of an editor say and ask. */
struct Heard
{
    juce::StringArray messages, errors;
    std::vector<PresetActions::FileRequest> requests;
    juce::File answer; // none: the dialog stays open
    std::vector<juce::PopupMenu> menus;
    std::vector<std::function<void (int)>> menuCallbacks;
    std::vector<juce::File> revealed;

    void install (PresetActions& a)
    {
        a.setMessageHandler ([this] (const juce::String& t) { messages.add (t); });
        a.setWarningHandler ([this] (const juce::String& t) { messages.add (t); });
        a.setErrorHandler ([this] (const juce::String& e) { errors.add (e); });
        a.setDiscardAsker ([] (const juce::String&, std::function<void (bool)> now) { now (true); });
        a.setFileSource ([this] (const PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
            requests.push_back (r);
            if (answer != juce::File())
                done (answer);
        });
        a.setMenuRunner ([this] (juce::PopupMenu menu, juce::Component&, std::function<void (int)> done) {
            menus.push_back (std::move (menu));
            menuCallbacks.push_back (std::move (done));
        });
        a.setFileRevealer ([this] (const juce::File& f) { revealed.push_back (f); });
    }
};

template <class RigT>
struct Flow
{
    RigT rig;
    Heard heard;

    Flow()
    {
        heard.install (rig.editor->getBar().getActions());
        heard.install (rig.editor->getBrowserPage().getActions());
        rig.tick();
    }
    presets::PresetManager& pm() { return rig.presets(); }
    const presets::Schema& schema() { return pm().getSchema(); }
    presets::PresetBar& bar() { return rig.editor->getBar(); }
    ui::BrowserPage& page() { return rig.editor->getBrowserPage(); }
    ui::EditorFrame& frame() { return rig.editor->getFrame(); }
    juce::File file() { return userFile (rig); }
    ui::SaveWindow* window() { return dynamic_cast<ui::SaveWindow*> (frame().getDialog()); }
    /** Presses Save: of the top bar, or of the Browser. */
    void pressSave (bool inBrowser = false)
    {
        if (inBrowser)
            page().getSaveButton().onClick();
        else
            bar().getSaveButton().onClick();
    }
    ui::SaveWindow& asked (m::SaveAsk ask)
    {
        auto* w = window();
        REQUIRE (w != nullptr);
        REQUIRE (w->ask() == ask);
        return *w;
    }
    /** A changed factory program stored as `name`: User A1, or the next free slot. */
    void saveNew (const juce::String& name, float knob)
    {
        pm().showFactoryBankFirstProgram();
        turnKnob (rig, knob);
        pressSave();
        auto& w = asked (m::SaveAsk::NewProgram);
        w.setNameText (name);
        w.commit();
        REQUIRE (window() == nullptr);
        REQUIRE (pm().currentName() == name);
        heard.messages.clear();
        rig.tick();
    }
    juce::String cellTitle (int slot)
    {
        page().selectSlot (slot);
        return page().getGrid().getTitle();
    }
    void pollFor (int polls)
    {
        for (int i = 0; i < polls; ++i)
            bar().poll();
        rig.tick();
    }
    void fillUser()
    {
        auto b = presets::makeInitBank (schema());
        for (size_t i = 0; i < b.programs.size(); ++i)
            b.programs[i] = programNamed (schema(), "Mine " + juce::String (i + 1), 0.1f + 0.01f * static_cast<float> (i));
        ub::writeBank (schema(), file(), b);
        pm().refreshUserBank();
    }
};

inline std::vector<juce::String> itemTexts (const juce::PopupMenu& menu)
{
    std::vector<juce::String> texts;
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        if (! it.getItem().isSeparator)
            texts.push_back (it.getItem().text);
    return texts;
}

// ---- R40, R42 --------------------------------------------------------------------------------------------------------
template <class RigT>
void saveOfANewProgram()
{
    Flow<RigT> f;
    auto& pm = f.pm();
    const bool inBrowser = GENERATE (false, true);
    bool fromFactory = false;
    SECTION ("a factory program")
    {
        turnKnob (f.rig, 0.31f);
        fromFactory = true;
    }
    SECTION ("after New blank program")
    {
        pm.initialise();
        turnKnob (f.rig, 0.31f);
    }
    SECTION ("from a program file")
    {
        const auto file = f.rig.temp.dir.getChildFile (juce::String ("Some") + RigT::kProgramExtension);
        REQUIRE (f.rig.temp.dir.createDirectory());
        turnKnob (f.rig, 0.31f);
        REQUIRE (pm.saveProgramFile (file, "Some").isEmpty());
        REQUIRE (pm.loadProgramFile (file).isEmpty());
        REQUIRE (pm.isDetached());
    }
    const auto sound = ub::soundOf (f.rig);

    f.pressSave (inBrowser);
    auto& w = f.asked (m::SaveAsk::NewProgram);
    CHECK_FALSE (f.file().exists()); // it only asks
    CHECK (f.heard.messages.isEmpty());
    CHECK (w.targetText() == "Goes into User A1, the first free slot.");
    CHECK (w.factoryLineShown() == fromFactory);
    CHECK_FALSE (w.getChoiceGroup().isVisible());
    CHECK_FALSE (w.getProgramList().isVisible());
    w.setNameText ("First");
    w.commit();
    CHECK (f.window() == nullptr);
    CHECK (f.heard.errors.isEmpty());
    CHECK (f.heard.messages == juce::StringArray { juce::String ("Saved \"First\" into User A1.") + (fromFactory ? " The factory program is unchanged." : "") });
    const auto b = bankIn (f.schema(), f.file());
    CHECK (b.programs[0].meta.name == "First");
    CHECK (ub::sameSound (f.schema(), b.programs[0].values, sound));
    for (size_t i = 1; i < b.programs.size(); ++i)
        CHECK (presets::isEmptyProgram (f.schema(), b.programs[i]));

    // R42: the program is in its slot, unchanged, and the Browser shows it there.
    f.rig.tick();
    CHECK (pm.isUserBankShown());
    CHECK (pm.linkedIndex() == 0);
    CHECK_FALSE (pm.isDetached());
    CHECK_FALSE (pm.isModified());
    CHECK (f.page().bankButtonText() == "User");
    CHECK (f.page().selectedSlot() == 0);
    CHECK (f.page().getGrid().current() == 0);
    CHECK (f.page().currentLineText() == "Current program: User A1 \"First\".");

    // The next new program lands in the next slot of the same file.
    f.saveNew ("Second", 0.62f);
    CHECK (f.page().selectedSlot() == 1);
    CHECK (f.page().getGrid().current() == 1);
    const auto both = bankIn (f.schema(), f.file());
    CHECK (both.programs[0].meta.name == "First");
    CHECK (ub::sameSound (f.schema(), both.programs[0].values, sound));
    CHECK (both.programs[1].meta.name == "Second");

    // R42: Save after an edit opens nothing and stores there.
    turnKnob (f.rig, 0.77f);
    const auto edited = ub::soundOf (f.rig);
    f.rig.tick();
    CHECK (f.page().currentLineText() == "Current program: User A2 \"Second\" *, changed. Save stores it there.");
    f.page().selectSlot (20); // the user has looked elsewhere meanwhile
    f.pressSave (inBrowser);
    f.rig.tick();
    CHECK (f.page().selectedSlot() == 1); // the Browser shows where it went
    CHECK (f.window() == nullptr);
    CHECK (f.heard.messages == juce::StringArray { "Saved \"Second\" into User A2." });
    CHECK (ub::sameSound (f.schema(), bankIn (f.schema(), f.file()).programs[1].values, edited));

    // "Save as new..." asks for a name also here, and the original stays.
    f.page().getSaveAsButton().onClick();
    auto& as = f.asked (m::SaveAsk::NewProgram);
    CHECK (as.targetText() == "Goes into User A3, the first free slot.");
    as.commit();
    CHECK (ub::sameSound (f.schema(), bankIn (f.schema(), f.file()).programs[1].values, edited));
    CHECK_FALSE (pm.isUserSlotEmpty (2));
    CHECK (pm.linkedIndex() == 2);
}

// ---- R41 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void saveOverAnotherVersion()
{
    Flow<RigT> f;
    auto& pm = f.pm();
    f.saveNew ("Ours", 0.31f);
    turnKnob (f.rig, 0.66f);
    const auto edited = ub::soundOf (f.rig);

    const auto theirs = programNamed (f.schema(), "Theirs", 0.12f);
    writeSlot (f.schema(), f.file(), 0, theirs);
    const auto bytes = bytesOf (f.file());
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK (bytesOf (f.file()) == bytes);
    CHECK (f.heard.messages.isEmpty());
    CHECK (pm.isModified());
    CHECK (w.targetText() == "User A1 holds \"Theirs\" now.");
    CHECK (w.nameText() == "Ours");
    CHECK_FALSE (w.replaces());
    CHECK (w.getKeepButton().getToggleState());
    CHECK_FALSE (w.getReplaceButton().getToggleState());
    CHECK (w.getKeepButton().getButtonText() == "Keep both: save this one into User A2 (free)");
    CHECK (w.getReplaceButton().getButtonText() == "Replace the one in User A1");

    SECTION ("Keep both, as chosen")
    {
        w.commit();
        const auto b = bankIn (f.schema(), f.file());
        CHECK (b.programs[0].meta.name == "Theirs");
        CHECK (ub::sameSound (f.schema(), b.programs[0].values, theirs.values));
        CHECK (ub::sameSound (f.schema(), b.programs[1].values, edited));
        CHECK (pm.linkedIndex() == 1);
        CHECK (f.heard.messages == juce::StringArray { "Saved \"Ours\" into User A2." });
    }
    SECTION ("Replace")
    {
        w.chooseReplace (true);
        w.commit();
        const auto b = bankIn (f.schema(), f.file());
        CHECK (b.programs[0].meta.name == "Ours");
        CHECK (ub::sameSound (f.schema(), b.programs[0].values, edited));
        CHECK (presets::isEmptyProgram (f.schema(), b.programs[1]));
        CHECK (f.heard.messages == juce::StringArray { "Saved \"Ours\" into User A1, replacing \"Theirs\"." });
        CHECK_FALSE (pm.isModified());
    }
    SECTION ("Replace, and the slot has changed again: nothing is written, and the window asks about what is there")
    {
        const bool seen = GENERATE (false, true); // the editor has shown the third program, or not yet
        w.chooseReplace (true);
        w.setNameText ("Ours, louder");
        writeSlot (f.schema(), f.file(), 0, programNamed (f.schema(), "Third", 0.93f));
        const auto now = bytesOf (f.file());
        if (seen)
        {
            f.pollFor (16);
            pm.changes().dispatchPendingMessages();
            REQUIRE (pm.userSlotMeta (0).name == "Third");
            CHECK (w.targetText() == "User A1 holds \"Theirs\" now."); // the question is the one that was asked
        }
        w.commit();
        CHECK (bytesOf (f.file()) == now);
        CHECK (f.heard.messages.isEmpty());
        CHECK (f.heard.errors.isEmpty());
        auto& again = f.asked (m::SaveAsk::OtherVersion);
        CHECK (again.targetText() == "User A1 holds \"Third\" now.");
        CHECK_FALSE (again.replaces()); // "Keep both" is chosen again
        CHECK (again.nameText() == "Ours, louder");
        again.chooseReplace (true);
        again.commit();
        CHECK (bankIn (f.schema(), f.file()).programs[0].meta.name == "Ours, louder");
    }
    SECTION ("the same name, another sound: the line says so")
    {
        w.cancel();
        writeSlot (f.schema(), f.file(), 0, programNamed (f.schema(), "Ours", 0.12f));
        f.pressSave();
        CHECK (f.asked (m::SaveAsk::OtherVersion).targetText() == "User A1 holds another version now: \"Ours\".");
    }
    SECTION ("Cancel writes nothing")
    {
        w.cancel();
        CHECK (bytesOf (f.file()) == bytes);
        CHECK (f.heard.messages.isEmpty());
        CHECK (pm.isModified());
    }
}

/** The slot is empty in the file by now: written at once, no window. */
template <class RigT>
void saveOverAnEmptiedSlot()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    turnKnob (f.rig, 0.66f);
    const auto edited = ub::soundOf (f.rig);
    ub::writeBank (f.schema(), f.file(), presets::makeInitBank (f.schema()));
    f.pressSave();
    CHECK (f.window() == nullptr);
    CHECK (f.heard.messages == juce::StringArray { "Saved \"Ours\" into User A1." });
    CHECK (ub::sameSound (f.schema(), bankIn (f.schema(), f.file()).programs[0].values, edited));
}

/** A song saved with a changed program, opened after the slot was stored into again. */
template <class RigT>
void saveInARestoredSession()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    turnKnob (f.rig, 0.66f);
    juce::MemoryBlock session;
    f.rig.proc.getStateInformation (session);
    writeSlot (f.schema(), f.file(), 0, programNamed (f.schema(), "Theirs", 0.12f));
    const auto bytes = bytesOf (f.file());

    f.rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    for (int i = 0; i < 5 && f.pm().bankStatus() == presets::BankStatus::Pending; ++i)
        f.pm().pollRequests();
    f.rig.tick();
    REQUIRE (f.pm().isModified());
    REQUIRE (f.pm().linkedIndex() == 0);
    f.pressSave();
    CHECK (bytesOf (f.file()) == bytes);
    CHECK (f.heard.messages.isEmpty());
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK (w.targetText() == "User A1 holds \"Theirs\" now.");
    CHECK_FALSE (w.replaces());
    w.cancel();
}

// ---- R48 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void saveWhenUserIsFull()
{
    Flow<RigT> f;
    f.fillUser();
    turnKnob (f.rig, 0.95f);
    const auto sound = ub::soundOf (f.rig);
    const auto before = bankIn (f.schema(), f.file());
    const auto bytes = bytesOf (f.file());

    f.pressSave();
    auto& w = f.asked (m::SaveAsk::Full);
    CHECK (w.targetText() == "User is full (64 programs). Choose one to replace:");
    CHECK (w.chosenProgram() == -1);
    CHECK_FALSE (w.canSave());
    CHECK (w.getSaveButton().getButtonText() == "Replace");
    CHECK_FALSE (w.getSaveButton().isEnabled());
    w.commit(); // Return in the name field
    CHECK (f.window() == &w);
    CHECK (bytesOf (f.file()) == bytes);
    REQUIRE (w.getProgramList().getNumItems() == 64);
    CHECK (w.getProgramList().getItemText (9) == "B2  Mine 10");
    w.chooseProgram (9);
    CHECK (w.getSaveButton().isEnabled());
    w.setNameText ("New one");

    SECTION ("the one chosen is replaced, the other 63 stay")
    {
        w.commit();
        CHECK (f.heard.messages == juce::StringArray { "Saved \"New one\" into User B2, replacing \"Mine 10\"." });
        const auto after = bankIn (f.schema(), f.file());
        for (size_t i = 0; i < after.programs.size(); ++i)
        {
            INFO ("slot " << i);
            CHECK (after.programs[i].meta.name == (i == 9 ? juce::String ("New one") : before.programs[i].meta.name));
            CHECK (ub::sameSound (f.schema(), after.programs[i].values, i == 9 ? sound : before.programs[i].values));
        }
        CHECK (f.pm().linkedIndex() == 9);
    }
    SECTION ("the slot chosen holds another program by now: nothing is written, the list is made again, nothing chosen")
    {
        writeSlot (f.schema(), f.file(), 9, programNamed (f.schema(), "Theirs", 0.5f));
        f.pollFor (16);
        const auto now = bytesOf (f.file());
        REQUIRE (f.window() != nullptr);
        f.window()->commit();
        CHECK (bytesOf (f.file()) == now);
        CHECK (f.heard.messages.isEmpty());
        auto& again = f.asked (m::SaveAsk::Full);
        CHECK (again.chosenProgram() == -1);
        CHECK_FALSE (again.canSave());
        CHECK (again.nameText() == "New one");
        CHECK (again.getProgramList().getItemText (9) == "B2  Theirs");
    }
}

// ---- R45 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void userThatCannotBeRead()
{
    Flow<RigT> f;
    REQUIRE (f.file().getParentDirectory().createDirectory());
    REQUIRE (f.file().replaceWithText ("{ \"hello\": 1 }"));
    const auto bytes = bytesOf (f.file());
    turnKnob (f.rig, 0.4f);

    SECTION ("Save says so, writes nothing and offers the file")
    {
        const bool inBrowser = GENERATE (false, true);
        f.pressSave (inBrowser);
        auto& w = f.asked (m::SaveAsk::Unreadable);
        CHECK (w.unreadableMessage() == "Your User bank cannot be read, so nothing can be saved into it. The file is left as it is.");
        CHECK (w.reasonMessage().isNotEmpty());
        CHECK_FALSE (w.canSave());
        CHECK_FALSE (w.getSaveButton().isVisible());
        CHECK_FALSE (w.getNameField().isVisible());
        CHECK (w.getCancelButton().getButtonText() == "Close");
        w.commit();
        CHECK (f.window() == &w);
        REQUIRE (w.getShowFileButton().isVisible());
        w.getShowFileButton().onClick();
        CHECK (f.heard.revealed == std::vector<juce::File> { f.file() });
        w.getCancelButton().onClick();
        CHECK (f.window() == nullptr);
        CHECK (bytesOf (f.file()) == bytes);
        CHECK (f.heard.messages.isEmpty());
        CHECK (f.pm().isModified());
    }
    SECTION ("the file can be read again while the window is open: it asks for the name")
    {
        f.pressSave();
        auto& w = f.asked (m::SaveAsk::Unreadable);
        writeSlot (f.schema(), f.rig.temp.dir.getChildFile ("new"), 0, programNamed (f.schema(), "Kept", 0.3f));
        REQUIRE (f.rig.temp.dir.getChildFile ("new").moveFileTo (f.file()));
        f.pollFor (16);
        f.pm().changes().dispatchPendingMessages();
        CHECK (w.ask() == m::SaveAsk::NewProgram);
        CHECK (w.targetText() == "Goes into User A2, the first free slot.");
        CHECK (w.canSave());
    }
    SECTION ("the chooser names it so, and it has no cells")
    {
        f.page().showBankMenu();
        REQUIRE (f.heard.menus.size() == 1);
        CHECK (itemTexts (f.heard.menus[0]) == std::vector<juce::String> { "Factory", "User (cannot be read)", "Open bank file..." });
        f.heard.menuCallbacks[0] (2);
        f.rig.tick();
        CHECK (f.page().bankButtonText() == "User (cannot be read)");
        CHECK (f.page().getGrid().numSlots() == 0);
        CHECK (f.page().isUserUnreadable());
        f.page().chooseBank (1);
        f.rig.tick();
        CHECK (f.page().bankButtonText() == "Factory");
        CHECK (f.page().getGrid().numSlots() == 64);
        CHECK (bytesOf (f.file()) == bytes);
    }
}

// ---- R38, R39 --------------------------------------------------------------------------------------------------------
template <class RigT>
void userInTheChooser()
{
    Flow<RigT> f;
    const auto other = ub::bankFileNamed (f.rig, "Other");
    ub::writeBank (f.schema(), other, presets::makeInitBank (f.schema()));
    std::vector<juce::String> expected { "Factory", "User", "Open bank file..." };
    SECTION ("the factory bank shown, no file of User's") {}
    SECTION ("a bank file shown")
    {
        REQUIRE (f.pm().loadBankFile (other).isEmpty());
        expected.insert (expected.begin() + 2, f.pm().bankName());
    }
    f.page().showBankMenu();
    REQUIRE (f.heard.menus.size() == 1);
    CHECK (itemTexts (f.heard.menus[0]) == expected);
    f.heard.menuCallbacks[0] (2);
    f.rig.tick();
    CHECK (f.pm().isUserBankShown());
    CHECK (f.page().bankButtonText() == "User");
    CHECK (f.page().getGrid().numSlots() == 64);
    for (const int slot : { 0, 17, 63 })
        CHECK (f.cellTitle (slot) == "Programs, selected " + f.pm().positionName (slot) + ", empty");
    CHECK (f.page().categoryGroupsShown().empty());
    CHECK (f.page().getChips().numChips() == 0);
    CHECK_FALSE (f.file().exists()); // looking creates nothing

    f.saveNew ("First", 0.3f);
    CHECK (f.cellTitle (0) == "Programs, selected A1 First");
    CHECK (f.cellTitle (1) == "Programs, selected A2, empty");
    CHECK (f.page().categoryGroupsShown().size() == 1); // the empty slots have none
}

// ---- R44 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void storesOfAnotherInstance()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    const auto epoch = f.pm().programEpoch();
    const auto sound = ub::soundOf (f.rig);
    writeSlot (f.schema(), f.file(), 1, programNamed (f.schema(), "Theirs", 0.12f));
    REQUIRE (f.cellTitle (1) == "Programs, selected A2, empty");

    SECTION ("the open editor shows it within about two seconds")
    {
        f.pollFor (16); // at 8 polls a second
    }
    SECTION ("the program menu shows it at once")
    {
        f.bar().getNameButton().onClick();
        REQUIRE (f.heard.menus.size() == 1);
        juce::StringArray all;
        for (juce::PopupMenu::MenuItemIterator it (f.heard.menus[0], true); it.next();)
            all.add (it.getItem().text);
        CHECK (all.joinIntoString ("|").contains ("Theirs"));
    }
    SECTION ("the bank menu") { f.page().showBankMenu(); }
    SECTION ("the More... menu") { f.page().getMoreButton().onClick(); }
    SECTION ("the Browser opening")
    {
        f.rig.editor->selectPage (0, 0);
        f.rig.editor->selectPage (RigT::kBrowserPage, 0);
    }
    f.rig.tick();
    f.page().selectSlot (0);
    CHECK (f.cellTitle (1) == "Programs, selected A2 Theirs");
    CHECK (f.pm().programEpoch() == epoch);
    CHECK (ub::soundOf (f.rig) == sound);
    CHECK_FALSE (f.pm().isModified());
}

// ---- R50 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void menuOfTheSaveWindow()
{
    Flow<RigT> f;
    const std::vector<juce::String> firstGroup { "Save what you hear", "As a program file...", "Lower part only, as a tone file...", "Upper part only, as a tone file..." };
    SECTION ("a new program") {}
    SECTION ("User is full") { f.fillUser(); }
    SECTION ("User cannot be read")
    {
        REQUIRE (f.file().getParentDirectory().createDirectory());
        REQUIRE (f.file().replaceWithText ("no bank"));
    }
    turnKnob (f.rig, 0.4f);
    f.pressSave();
    REQUIRE (f.window() != nullptr);
    f.window()->getMoreButton().onClick();
    REQUIRE (f.heard.menus.size() == 1);
    CHECK (itemTexts (f.heard.menus[0]) == firstGroup);
    f.heard.answer = f.rig.temp.dir.getChildFile (juce::String ("Out") + RigT::kProgramExtension);
    REQUIRE (f.rig.temp.dir.createDirectory());
    f.heard.menuCallbacks[0] (PresetActions::kSaveProgram);
    CHECK (f.window() == nullptr);
    CHECK (f.heard.answer.existsAsFile());
    REQUIRE (f.heard.messages.size() == 1);
    CHECK (f.heard.messages[0].startsWith ("Saved a copy of \""));
    // The whole menu has every group.
    f.bar().getMoreButton().onClick();
    REQUIRE (f.heard.menus.size() == 2);
    const auto all = itemTexts (f.heard.menus[1]);
    REQUIRE (all.size() > firstGroup.size());
    CHECK (std::equal (firstGroup.begin(), firstGroup.end(), all.begin()));
}

// ---- The messages (R13, R26) -------------------------------------------------------------------------------------------
template <class RigT>
void whatASaveShows()
{
    RigT rig; // with the editor's own handlers: the help row
    auto& bar = rig.editor->getBar();
    auto& page = rig.editor->getBrowserPage();
    auto& frame = rig.editor->getFrame();
    juce::StringArray announced;
    frame.setAnnouncer ([&announced] (const juce::String& t) { announced.add (t); });
    turnKnob (rig, 0.4f);
    bar.getSaveButton().onClick();
    auto* w = dynamic_cast<ui::SaveWindow*> (frame.getDialog());
    REQUIRE (w != nullptr);
    CHECK (bar.getSaveButton().getButtonText() == "Save");
    w->setNameText ("First");
    w->commit();
    const juce::String sentence ("Saved \"First\" into User A1. The factory program is unchanged.");
    CHECK (frame.getHelpLine().getText() == sentence);
    CHECK (frame.getHelpLine().getLabel() == "SAVED");
    CHECK (announced == juce::StringArray { sentence }); // told at once, without hovering anything
    CHECK (frame.messageMilliseconds() == 8000);
    frame.hoverHelp (&page.getInitButton());
    CHECK (frame.getHelpLine().getText() == sentence); // a hover does not end it
    frame.getMessageTimer().timerCallback();
    CHECK (frame.getHelpLine().getText() != sentence);

    // Both Save buttons read "Saved" for two seconds (16 polls); their accessible name stays.
    for (int i = 0; i < 16; ++i)
    {
        INFO ("poll " << i);
        CHECK (bar.getSaveButton().getButtonText() == "Saved");
        CHECK (page.getSaveButton().getButtonText() == "Saved");
        CHECK (bar.getSaveButton().getTitle() == "Save");
        CHECK (page.getSaveButton().getTitle() == "Save");
        bar.poll();
    }
    CHECK (bar.getSaveButton().getButtonText() == "Save");
    CHECK (page.getSaveButton().getButtonText() == "Save");
}
} // namespace vs::tsupport::userflow
