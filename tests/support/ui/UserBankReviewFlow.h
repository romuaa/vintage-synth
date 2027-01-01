// Independent review of the User bank in the editor (F-12 the User bank that always exists, step 1, editor half), as
// scripts both plugins run: tests/ui/UserBankReviewTests.cpp and tests/bside/ui/UserBankReviewTests.cpp. They use the rig and
// the helpers of UserBankFlow.h. What another instance does is a file written here, without the manager of the rig, and, where
// a test says "during the click", from the manager's test hook right before it captures the sound.
#pragma once

#include "UserBankFlow.h"

namespace vs::tsupport::userreview
{
using userflow::Flow;
using userflow::itemTexts;
using userflow::PresetActions;
namespace ub = vs::tsupport::userbank;
namespace m = vs::ui::model;

/** Runs `what` once, in the middle of the next save: after the editor's checks, before the manager reads the file. */
template <class RigT>
void duringTheNextSave (Flow<RigT>& f, std::function<void()> what)
{
    auto fired = std::make_shared<bool> (false);
    f.pm().setBeforeCaptureHookForTest ([fired, run = std::move (what)] {
        if (! std::exchange (*fired, true))
            run();
    });
}

inline std::vector<juce::Component*> tabOrderOf (juce::Component& container)
{
    std::vector<juce::Component*> order;
    auto traverser = container.createKeyboardFocusTraverser(); // what Tab uses
    REQUIRE (traverser != nullptr);
    for (auto* c = traverser->getDefaultComponent (&container); c != nullptr && std::find (order.begin(), order.end(), c) == order.end();
         c = traverser->getNextComponent (c))
        order.push_back (c);
    return order;
}

// ---- R41: nothing is overwritten that the user did not agree to replace ----

/** Save in place: the slot is stored into between the editor's look at it and the store. */
template <class RigT>
void slotTakenDuringSaveInPlace()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    ub::turnKnob (f.rig, 0.66f);
    const auto theirs = ub::programNamed (f.schema(), "Theirs", 0.12f);
    duringTheNextSave (f, [&] { ub::writeSlot (f.schema(), f.file(), 0, theirs); });
    f.pressSave();
    f.pm().setBeforeCaptureHookForTest ({});
    CHECK (f.heard.messages.isEmpty());
    CHECK (f.heard.errors.isEmpty());
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK (w.targetText() == "User A1 holds \"Theirs\" now.");
    CHECK_FALSE (w.replaces());
    const auto b = ub::bankIn (f.schema(), f.file());
    CHECK (b.programs[0].meta.name == "Theirs");
    CHECK (ub::sameSound (f.schema(), b.programs[0].values, theirs.values));
    w.chooseReplace (true); // the question names what the other instance stored: this answer is about it
    w.commit();
    CHECK (ub::bankIn (f.schema(), f.file()).programs[0].meta.name == "Ours");
}

/** A new program: the slot the window named is taken before Save, seen by the editor or not. */
template <class RigT>
void freeSlotTakenWhileTheWindowIsOpen()
{
    Flow<RigT> f;
    ub::turnKnob (f.rig, 0.66f);
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::NewProgram);
    w.setNameText ("Ours");
    const auto theirs = ub::programNamed (f.schema(), "Theirs", 0.12f);
    const int when = GENERATE (0, 1, 2);
    INFO ("when " << when);
    if (when < 2)
        ub::writeSlot (f.schema(), f.file(), 0, theirs);
    else
        duringTheNextSave (f, [&] { ub::writeSlot (f.schema(), f.file(), 0, theirs); });
    if (when == 1)
    {
        f.pollFor (16);
        CHECK (w.targetText() == "Goes into User A2, the first free slot.");
        CHECK (w.nameText() == "Ours"); // what was typed stays
    }
    w.commit();
    f.pm().setBeforeCaptureHookForTest ({});
    CHECK (f.heard.messages == juce::StringArray { "Saved \"Ours\" into User A2. The factory program is unchanged." });
    const auto b = ub::bankIn (f.schema(), f.file());
    CHECK (b.programs[0].meta.name == "Theirs");
    CHECK (b.programs[1].meta.name == "Ours");
    CHECK (f.pm().linkedIndex() == 1);
}

/** R48: User becomes full under the open window, or during the click. */
template <class RigT>
void userFillsUpWhileTheWindowIsOpen()
{
    Flow<RigT> f;
    ub::turnKnob (f.rig, 0.95f);
    f.pressSave();
    f.asked (m::SaveAsk::NewProgram).setNameText ("Ours");
    auto full = presets::makeInitBank (f.schema());
    for (size_t i = 0; i < full.programs.size(); ++i)
        full.programs[i] = ub::programNamed (f.schema(), "Mine " + juce::String (i + 1), 0.1f + 0.01f * static_cast<float> (i));
    const bool seen = GENERATE (false, true);
    INFO ("seen " << seen);
    if (seen)
    {
        ub::writeBank (f.schema(), f.file(), full);
        f.pollFor (16);
    }
    else
    {
        duringTheNextSave (f, [&] { ub::writeBank (f.schema(), f.file(), full); });
        f.window()->commit();
        f.pm().setBeforeCaptureHookForTest ({});
    }
    CHECK (f.heard.messages.isEmpty());
    CHECK (f.heard.errors.isEmpty());
    const auto bytes = ub::bytesOf (f.file());
    auto& w = f.asked (m::SaveAsk::Full);
    CHECK (w.chosenProgram() == -1);
    CHECK_FALSE (w.canSave());
    CHECK (w.nameText() == "Ours");
    w.commit();
    CHECK (ub::bytesOf (f.file()) == bytes);
    const int slot = GENERATE (0, 31, 63); // the list's place is the slot, at both ends too
    w.chooseProgram (slot);
    w.commit();
    const auto after = ub::bankIn (f.schema(), f.file());
    for (size_t i = 0; i < after.programs.size(); ++i)
        CHECK (after.programs[i].meta.name == (i == static_cast<size_t> (slot) ? juce::String ("Ours") : full.programs[i].meta.name));
}

/** "Keep both" with no free slot: the question of R48, never the slot of the first question. */
template <class RigT>
void keepBothWhenUserIsFull()
{
    Flow<RigT> f;
    f.fillUser();
    REQUIRE (f.pm().showUser().isEmpty());
    REQUIRE (f.pm().selectProgram (4));
    ub::turnKnob (f.rig, 0.95f);
    ub::writeSlot (f.schema(), f.file(), 4, ub::programNamed (f.schema(), "Theirs", 0.5f));
    const auto bytes = ub::bytesOf (f.file());
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK (w.getKeepButton().getButtonText() == juce::String (m::kKeepBothFull));
    w.setNameText ("Both");
    w.commit();
    CHECK (ub::bytesOf (f.file()) == bytes);
    auto& again = f.asked (m::SaveAsk::Full);
    CHECK (again.nameText() == "Both");
    CHECK (again.chosenProgram() == -1);
    CHECK (again.getProgramList().getItemText (4) == "A5  Theirs");
}

/** R25 in the two states that replace: the host changes the program with "Replace" chosen. */
template <class RigT>
void programChangedWithReplaceChosen()
{
    Flow<RigT> f;
    f.fillUser();
    const bool other = GENERATE (false, true);
    INFO ("another version " << other);
    if (other)
    {
        REQUIRE (f.pm().showUser().isEmpty());
        REQUIRE (f.pm().selectProgram (4));
        ub::writeSlot (f.schema(), f.file(), 4, ub::programNamed (f.schema(), "Theirs", 0.5f));
    }
    ub::turnKnob (f.rig, 0.95f);
    f.pressSave();
    auto& w = f.asked (other ? m::SaveAsk::OtherVersion : m::SaveAsk::Full);
    if (other)
        w.chooseReplace (true);
    else
        w.chooseProgram (9);
    REQUIRE (w.canSave());
    const auto bytes = ub::bytesOf (f.file());
    f.rig.proc.setCurrentProgram (7);
    f.pm().pollRequests();
    CHECK (f.window() == nullptr);
    w.commit(); // a late click on the closed window
    CHECK (ub::bytesOf (f.file()) == bytes);
    CHECK (f.heard.messages == juce::StringArray { m::kProgramChanged });
}

// ---- R45 for a bank file ----
template <class RigT>
void bankFileThatCannotBeRead()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Theirs", 0.5f));
    REQUIRE (f.pm().loadBankFile (file).isEmpty());
    ub::turnKnob (f.rig, 0.95f);
    REQUIRE (file.replaceWithText ("damaged"));
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::Unreadable);
    CHECK (w.unreadableMessage() == juce::String (m::bankFileUnreadable (f.pm().bankName().toStdString())));
    CHECK (w.reasonMessage().isNotEmpty());
    w.getShowFileButton().onClick();
    CHECK (f.heard.revealed == std::vector<juce::File> { file });
    w.commit();
    w.cancel();
    CHECK (file.loadFileAsString() == "damaged");
    CHECK_FALSE (f.file().exists());
}

// ---- Keyboard: every state of the window (docs/ui/user-bank-design.md, "Keyboard, focus, screen reader") ----
template <class RigT>
void keysOfEveryState()
{
    Flow<RigT> f;
    SECTION ("another version")
    {
        f.saveNew ("Ours", 0.31f);
        ub::turnKnob (f.rig, 0.66f);
        ub::writeSlot (f.schema(), f.file(), 0, ub::programNamed (f.schema(), "Theirs", 0.12f));
        f.pressSave();
        auto& w = f.asked (m::SaveAsk::OtherVersion);
        juce::Component &keep = w.getKeepButton(), &replace = w.getReplaceButton();
        CHECK (tabOrderOf (w)
               == std::vector<juce::Component*> { &w.getNameField(), &keep, &replace, &w.getMoreButton(), &w.getCancelButton(), &w.getSaveButton(), &w.getCloseButton() });
        // The arrow keys move through the radio group, and the choice with them.
        for (const int key : { juce::KeyPress::downKey, juce::KeyPress::rightKey })
        {
            CHECK (keep.keyPressed (juce::KeyPress (key)));
            CHECK (w.replaces());
            CHECK (replace.keyPressed (juce::KeyPress (key == juce::KeyPress::downKey ? juce::KeyPress::upKey : juce::KeyPress::leftKey)));
            CHECK_FALSE (w.replaces());
        }
        w.cancel();
    }
    SECTION ("User is full")
    {
        f.fillUser();
        ub::turnKnob (f.rig, 0.66f);
        f.pressSave();
        auto& w = f.asked (m::SaveAsk::Full);
        CHECK (tabOrderOf (w)
               == std::vector<juce::Component*> { &w.getNameField(), &w.getProgramList(), &w.getMoreButton(), &w.getCancelButton(), &w.getCloseButton() });
        w.chooseProgram (2);
        CHECK (tabOrderOf (w)
               == std::vector<juce::Component*> { &w.getNameField(), &w.getProgramList(), &w.getMoreButton(), &w.getCancelButton(), &w.getSaveButton(), &w.getCloseButton() });
        w.cancel();
    }
    SECTION ("User cannot be read")
    {
        REQUIRE (f.file().getParentDirectory().createDirectory());
        REQUIRE (f.file().replaceWithText ("damaged"));
        ub::turnKnob (f.rig, 0.66f);
        f.pressSave();
        auto& w = f.asked (m::SaveAsk::Unreadable);
        CHECK (tabOrderOf (w) == std::vector<juce::Component*> { &w.getMoreButton(), &w.getShowFileButton(), &w.getCancelButton(), &w.getCloseButton() });
        CHECK (w.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
        CHECK (f.window() == nullptr);
    }
}

// ---- R44: how often the file is looked at; R45: no "Keep both" into a User bank that cannot be read ----

/** The poll looks at User's file every 2 s (16 polls), not at every poll. */
template <class RigT>
void pollLooksEveryTwoSeconds()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    const auto stored = [&] (int slot, const char* name) { ub::writeSlot (f.schema(), f.file(), slot, ub::programNamed (f.schema(), name, 0.5f)); };
    const auto pollsUntilSeen = [&] (int slot) {
        for (int n = 1; n <= 40; ++n)
        {
            f.bar().poll();
            if (f.pm().userSlotProgram (slot).has_value() && ! f.pm().isUserSlotEmpty (slot))
                return n;
        }
        return 99;
    };
    stored (1, "Theirs");
    CHECK (pollsUntilSeen (1) <= 16); // wherever the count stood
    stored (2, "Theirs too");
    CHECK (pollsUntilSeen (2) == 16); // right after a look: exactly one period
}

/** The program came from a bank file whose slot holds another version, and User cannot be read: only "Replace" is possible. */
template <class RigT>
void keepBothWithoutAUserBank()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Ours", 0.5f));
    REQUIRE (f.pm().loadBankFile (file).isEmpty());
    ub::turnKnob (f.rig, 0.95f);
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Theirs", 0.12f));
    REQUIRE (f.file().replaceWithText ("damaged"));
    f.pollFor (16); // the manager knows by now
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK_FALSE (w.getKeepButton().isEnabled());
    CHECK_FALSE (w.replaces()); // never chosen for the user
    CHECK_FALSE (w.canSave());
    w.commit();
    CHECK (ub::bankIn (f.schema(), file).programs[0].meta.name == "Theirs");
    w.chooseReplace (true);
    REQUIRE (w.canSave());
    w.commit();
    CHECK (ub::bankIn (f.schema(), file).programs[0].meta.name == "Ours");
    CHECK (f.file().loadFileAsString() == "damaged");
}

// ---- Lifetime: answers that come after the editor is gone ----
template <class RigT>
void answersAfterTheEditorIsGone()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 2, ub::programNamed (f.schema(), "Lead", 0.2f));
    std::vector<std::function<void (const juce::File&)>> files;
    f.bar().getActions().setFileSource ([&files] (const PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { files.push_back (std::move (done)); });
    ub::turnKnob (f.rig, 0.66f);
    f.bar().getMoreButton().onClick();
    f.page().showBankMenu();
    f.bar().getNameButton().onClick();
    for (const int choice : { PresetActions::kIntoBankFile, PresetActions::kIntoBankFile, PresetActions::kSaveBank })
        f.bar().getActions().handleMoreChoice (choice);
    REQUIRE (files.size() == 3);
    files[0] (file); // the menu of its slots
    REQUIRE (f.heard.menuCallbacks.size() == 4);
    f.pressSave();
    REQUIRE (f.window() != nullptr);
    const auto bytes = ub::bytesOf (file);
    f.rig.editor.reset();
    for (auto& done : f.heard.menuCallbacks)
        done (3);
    for (size_t i = 1; i < files.size(); ++i)
        files[i] (file);
    CHECK (ub::bytesOf (file) == bytes);
    CHECK_FALSE (f.file().exists());
}

// ---- Defects the review found (each failed on 150c8ab; fixed since) ----

/** R45, R29: the file is damaged between the window's opening and Save, before a poll has seen it. The store refuses and the
    window opens again with the question of before, which can never be answered. */
template <class RigT>
void userBecomesUnreadableDuringTheSave()
{
    Flow<RigT> f;
    ub::turnKnob (f.rig, 0.4f);
    f.pressSave();
    f.asked (m::SaveAsk::NewProgram);
    REQUIRE (f.file().getParentDirectory().createDirectory());
    REQUIRE (f.file().replaceWithText ("damaged"));
    f.window()->commit();
    CHECK (f.file().loadFileAsString() == "damaged");
    f.pollFor (32);
    auto* w = f.window();
    REQUIRE (w != nullptr);
    INFO ("line '" << w->targetText() << "', can save " << w->canSave());
    CHECK (w->ask() == m::SaveAsk::Unreadable);
    CHECK_FALSE (w->canSave());
}

/** The bank chooser: User was chosen and cannot be read while a bank file is shown. The way back to the bank file, whose
    program is still the current one. */
template <class RigT>
void backFromAnUnreadableUser()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Theirs", 0.5f));
    REQUIRE (f.pm().loadBankFile (file).isEmpty());
    REQUIRE (f.file().replaceWithText ("damaged"));
    f.page().chooseBank (2);
    f.rig.tick();
    REQUIRE (f.page().isUserUnreadable());
    REQUIRE (f.pm().bankFile() == file); // still the bank of the current program
    f.page().showBankMenu();
    REQUIRE (f.heard.menus.size() == 1);
    bool offered = false;
    for (juce::PopupMenu::MenuItemIterator it (f.heard.menus[0]); it.next();)
        if (it.getItem().text == f.pm().bankName())
            offered = it.getItem().isEnabled;
    CHECK (offered);
}

/** R45: User is shown and its file is damaged then: the Browser says so; the top bar's menu does too. */
template <class RigT>
void topBarOfAnUnreadableUser()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    REQUIRE (f.file().replaceWithText ("damaged"));
    f.pollFor (16);
    REQUIRE (f.page().isUserUnreadable());
    REQUIRE (f.page().bankButtonText() == "User (cannot be read)");
    INFO (f.bar().describe());
    CHECK (f.bar().describe().startsWith ("User (cannot be read)"));
    f.bar().getNameButton().onClick();
    REQUIRE (f.heard.menus.size() == 1);
    const auto items = itemTexts (f.heard.menus[0]);
    REQUIRE_FALSE (items.empty());
    CHECK (items[0] == "User (cannot be read)");
}

/** R41, R43: "Save this program into a bank file...": the menu of slots named a program, and the slot holds another version of it
    under the same name when the answer comes. */
template <class RigT>
void bankFileSlotOfTheSameName()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 2, ub::programNamed (f.schema(), "Lead", 0.2f));
    ub::turnKnob (f.rig, 0.95f);
    f.heard.answer = file;
    f.bar().getActions().handleMoreChoice (PresetActions::kIntoBankFile);
    REQUIRE (f.heard.menuCallbacks.size() == 1);
    ub::writeSlot (f.schema(), file, 2, ub::programNamed (f.schema(), "Lead", 0.7f)); // another instance: Save, one click
    const auto bytes = ub::bytesOf (file);
    f.heard.menuCallbacks[0] (2 + 1);
    INFO (f.heard.messages.joinIntoString (" | "));
    CHECK (ub::bytesOf (file) == bytes);
}

/** R41: "Replace" was refused because the slot changed, and what it holds now is the program's own version again. */
template <class RigT>
void ownVersionBackAfterARefusal()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    const auto own = ub::bankIn (f.schema(), f.file()).programs[0];
    ub::turnKnob (f.rig, 0.66f);
    ub::writeSlot (f.schema(), f.file(), 0, ub::programNamed (f.schema(), "Theirs", 0.12f));
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    w.chooseReplace (true);
    ub::writeSlot (f.schema(), f.file(), 0, own);
    w.commit();
    REQUIRE (f.window() != nullptr);
    INFO (f.window()->targetText());
    CHECK_FALSE (f.window()->targetText().contains ("another version")); // it is the version this program came from
}

/** The list asked about B2; it is empty in the file by now, so nothing was replaced. */
template <class RigT>
void nothingReplacedButSaidSo()
{
    Flow<RigT> f;
    f.fillUser();
    ub::turnKnob (f.rig, 0.95f);
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::Full);
    w.chooseProgram (9);
    w.setNameText ("Ours");
    ub::writeSlot (f.schema(), f.file(), 9, presets::makeInitProgram (f.schema()));
    w.commit();
    REQUIRE (f.heard.messages.size() == 1);
    CHECK_FALSE (f.heard.messages[0].contains ("replacing"));
}

/** R44 against B-21: another instance stores while the file dialog of "Save "User" as a bank file..." is open. */
template <class RigT>
void bankFileDialogDuringARefresh()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    std::function<void (const juce::File&)> pending;
    f.bar().getActions().setFileSource ([&pending] (const PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { pending = std::move (done); });
    f.bar().getActions().handleMoreChoice (PresetActions::kSaveBank);
    REQUIRE (pending != nullptr);
    ub::writeSlot (f.schema(), f.file(), 1, ub::programNamed (f.schema(), "Theirs", 0.12f));
    f.pollFor (16);
    const auto out = ub::bankFileNamed (f.rig, "Road Set");
    pending (out);
    INFO (f.heard.messages.joinIntoString (" | "));
    CHECK (out.existsAsFile());
}

// ---- Added with the fixes ----

/** R45: "Keep both" is not offered when User became unreadable and nothing has looked at it since. */
template <class RigT>
void keepBothWhenNobodyLookedAtUser()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Ours", 0.5f));
    REQUIRE (f.pm().loadBankFile (file).isEmpty());
    ub::turnKnob (f.rig, 0.95f);
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Theirs", 0.12f));
    REQUIRE (f.file().replaceWithText ("damaged"));
    REQUIRE (f.pm().userBankState() != presets::UserBankState::Unreadable); // the manager does not know yet
    f.pressSave();
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK_FALSE (w.getKeepButton().isEnabled());
    CHECK (w.getKeepButton().getButtonText() == juce::String (m::kKeepBothUnreadable));
    CHECK_FALSE (w.canSave());
}

/** The bank file's entry, chosen while the Browser shows a User bank that cannot be read: its cells again, nothing loaded. */
template <class RigT>
void chooseTheBankFileAgain()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 0, ub::programNamed (f.schema(), "Theirs", 0.5f));
    REQUIRE (f.pm().loadBankFile (file).isEmpty());
    REQUIRE (f.file().replaceWithText ("damaged"));
    f.rig.tick();
    const auto entry = [&f] {
        f.page().showBankMenu();
        for (juce::PopupMenu::MenuItemIterator it (f.heard.menus.back()); it.next();)
            if (it.getItem().itemID == 5)
                return it.getItem().isEnabled;
        return false;
    };
    CHECK_FALSE (entry()); // its cells are shown: nothing to go back to
    f.page().chooseBank (2);
    f.rig.tick();
    REQUIRE (f.page().getGrid().numSlots() == 0);
    const auto epoch = f.pm().programEpoch();
    REQUIRE (entry());
    f.heard.menuCallbacks.back() (5);
    f.rig.tick();
    CHECK_FALSE (f.page().isUserUnreadable());
    CHECK (f.page().bankButtonText() == f.pm().bankName());
    CHECK (f.page().getGrid().numSlots() == 64);
    CHECK (f.cellTitle (0) == "Programs, selected A1 Theirs");
    CHECK (f.pm().programEpoch() == epoch);
    CHECK_FALSE (entry());
}

/** The slot menu of "Save this program into a bank file...": an empty slot reads "(empty)" (R39) and is written only while it
    is empty (R43); a refusal says that the bank file changed. */
template <class RigT>
void emptySlotOfABankFile()
{
    Flow<RigT> f;
    const auto file = ub::bankFileNamed (f.rig, "Live");
    ub::writeSlot (f.schema(), file, 2, ub::programNamed (f.schema(), "Lead", 0.2f));
    ub::turnKnob (f.rig, 0.95f);
    const auto name = f.pm().currentName();
    f.heard.answer = file;
    f.bar().getActions().handleMoreChoice (PresetActions::kIntoBankFile);
    REQUIRE (f.heard.menus.size() == 1);
    const auto items = itemTexts (f.heard.menus[0]);
    REQUIRE (items.size() == 65); // the header first
    CHECK (items[2] == "A2  (empty)");
    CHECK (items[3] == "A3  Lead");
    CHECK (items[64] == f.pm().positionName (63) + "  (empty)");
    SECTION ("still empty")
    {
        f.heard.menuCallbacks[0] (1 + 1);
        const auto b = ub::bankIn (f.schema(), file);
        CHECK (b.programs[1].meta.name == name);
        CHECK (b.programs[2].meta.name == "Lead");
    }
    SECTION ("taken meanwhile")
    {
        ub::writeSlot (f.schema(), file, 1, ub::programNamed (f.schema(), "Theirs", 0.7f));
        const auto bytes = ub::bytesOf (file);
        f.heard.menuCallbacks[0] (1 + 1);
        CHECK (ub::bytesOf (file) == bytes);
        CHECK (f.heard.messages == juce::StringArray { m::kBankFileChanged });
        CHECK (f.heard.errors.isEmpty());
        CHECK (f.pm().isFactoryBank());
    }
    SECTION ("the program named is still there: replaced")
    {
        f.heard.menuCallbacks[0] (2 + 1);
        CHECK (ub::bankIn (f.schema(), file).programs[2].meta.name == name);
    }
}

/** The bank saved as a bank file is the one the menu named, as it is when the file is written (R15, R44). */
template <class RigT>
void bankFileOfTheBankNamed()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    std::function<void (const juce::File&)> pending;
    f.bar().getActions().setFileSource ([&pending] (const PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { pending = std::move (done); });
    f.bar().getMoreButton().onClick();
    REQUIRE (f.heard.menuCallbacks.size() == 1);
    ub::writeSlot (f.schema(), f.file(), 1, ub::programNamed (f.schema(), "Second", 0.12f));
    f.pollFor (16); // while the menu is open
    f.heard.menuCallbacks[0] (PresetActions::kSaveBank);
    REQUIRE (pending != nullptr);
    const auto out = ub::bankFileNamed (f.rig, "Road Set");
    SECTION ("stored into again, not seen by the editor")
    {
        ub::writeSlot (f.schema(), f.file(), 2, ub::programNamed (f.schema(), "Third", 0.5f));
        pending (out);
        REQUIRE (out.existsAsFile());
        const auto b = ub::bankIn (f.schema(), out);
        CHECK (b.programs[0].meta.name == "Ours");
        CHECK (b.programs[1].meta.name == "Second");
        CHECK (b.programs[2].meta.name == "Third");
    }
    SECTION ("another bank is shown by then")
    {
        f.pm().showFactoryBankFirstProgram();
        pending (out);
        CHECK_FALSE (out.exists());
        CHECK (f.heard.messages == juce::StringArray { m::kBankChanged });
    }
    SECTION ("User's own file chosen: refused")
    {
        const auto bytes = ub::bytesOf (f.file());
        pending (f.file());
        CHECK (ub::bytesOf (f.file()) == bytes);
        CHECK (f.heard.errors.size() == 1);
    }
}

/** After a refused "Replace" the slot holds the program's own version again: the line names it, and "Replace" stores there. */
template <class RigT>
void replaceTheOwnVersionAfterARefusal()
{
    Flow<RigT> f;
    f.saveNew ("Ours", 0.31f);
    const auto own = ub::bankIn (f.schema(), f.file()).programs[0];
    ub::turnKnob (f.rig, 0.66f);
    const auto edited = ub::soundOf (f.rig);
    ub::writeSlot (f.schema(), f.file(), 0, ub::programNamed (f.schema(), "Theirs", 0.12f));
    f.pressSave();
    f.asked (m::SaveAsk::OtherVersion).chooseReplace (true);
    ub::writeSlot (f.schema(), f.file(), 0, own);
    f.window()->commit();
    auto& w = f.asked (m::SaveAsk::OtherVersion);
    CHECK (w.targetText() == "User A1 holds \"Ours\" now.");
    w.chooseReplace (true);
    w.commit();
    CHECK (f.window() == nullptr);
    CHECK (ub::sameSound (f.schema(), ub::bankIn (f.schema(), f.file()).programs[0].values, edited));
}
} // namespace vs::tsupport::userreview
