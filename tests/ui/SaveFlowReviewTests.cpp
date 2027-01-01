// Cases found by the independent review of B-2 step 2 (the editor's save flow) and the rules R25 to R30 of
// docs/ui/save-design.md that came out of it: the program replaced under an open window, confirmations that fit,
// the screen reader, a missing bank, failed saves, lifetimes. Written from the design note.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "EditorRig.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "../support/FailingSave.h"
#include "../support/ui/SaveWindowStates.h"
#include "common/ui/PaintFonts.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <cmath>
#include <thread>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;
namespace m = vs::ui::model;

namespace
{
constexpr int kBrowserPage = 6;

struct Heard
{
    juce::StringArray messages, errors, questions;
    std::vector<m::MessageKind> kinds; // the kind of each message, in order (the warning handler's: Note)
    std::vector<presets::PresetActions::FileRequest> requests;
    std::vector<std::function<void (const juce::File&)>> pendingFiles; // file dialogs left open
    std::vector<std::function<void (int)>> menus;
    juce::File answer;
    std::optional<bool> discardAnswer { true };           // the question is answered at once (true: Discard); empty: it is kept open
    std::vector<std::function<void (bool)>> pendingQuestions;
    void install (presets::PresetActions& a, bool withAsker = true)
    {
        a.setMessageHandler (presets::PresetActions::MessageHandler ([this] (const juce::String& t, m::MessageKind k) {
            messages.add (t);
            kinds.push_back (k);
        }));
        a.setErrorHandler ([this] (const juce::String& e) { errors.add (e); });
        a.setWarningHandler ([this] (const juce::String& t) { // R26: a message of its own
            messages.add (t);
            kinds.push_back (m::MessageKind::Note);
        });
        if (withAsker)
            a.setDiscardAsker ([this] (const juce::String& q, std::function<void (bool)> answerNow) {
                questions.add (q);
                if (discardAnswer.has_value())
                    answerNow (*discardAnswer);
                else
                    pendingQuestions.push_back (std::move (answerNow));
            });
        a.setFileSource ([this] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
            requests.push_back (r);
            if (answer != juce::File())
                done (answer);
            else
                pendingFiles.push_back (std::move (done));
        });
        a.setMenuRunner ([this] (juce::PopupMenu, juce::Component&, std::function<void (int)> done) { menus.push_back (std::move (done)); });
    }
};

struct ReviewRig : EditorRig
{
    TempDir temp;
    ReviewRig()
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        show();
    }
    void show()
    {
        editor->setVisible (true);
        editor->selectPage (kBrowserPage, 0);
        tick();
    }
    presets::PresetManager& pm() { return proc.getPresets(); }
    ui::EditorFrame& frame() { return editor->getFrame(); }
    presets::PresetBar& bar() { return editor->getBar(); }
    ui::BrowserPage& page() { return editor->getBrowserPage(); }
    juce::File banks() { return pm().getLocations().banks(); }
    juce::File makeUserBank (const juce::String& name = "My Bank", const juce::String& fileName = "mine.vsbank")
    {
        const auto file = banks().getChildFile (fileName);
        REQUIRE (vs::tsupport::adoptAsUserBank (pm(), file, name).isEmpty());
        REQUIRE (pm().selectProgram (0));
        return file;
    }
    ui::SaveWindow& openWindow()
    {
        bar().getActions().saveAs (bar().getSaveButton());
        auto* w = dynamic_cast<ui::SaveWindow*> (frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    }
};

/** Runs the callbacks of dismissed modal components now (what the message loop does next). JUCE keeps
    handleAsyncUpdate protected; run() reaches it through a member pointer formed in this class (see there). */
struct ModalFlush : juce::ModalComponentManager
{
    static void run()
    {
        // No cast: the singleton is a ModalComponentManager, not this type (a downcast to it is undefined behaviour,
        // rejected by UBSan's vptr check). &ModalFlush::handleAsyncUpdate names the protected member through this
        // class, which the language allows here; its type is void (ModalComponentManager::*)(), called on the real
        // object.
        auto* manager = juce::ModalComponentManager::getInstance();
        (manager->*(&ModalFlush::handleAsyncUpdate))();
    }
};

/** What the message timer does when its time is up (its own callback, run now): no wall clock in a test. */
void messageTimeUp (ui::EditorFrame& frame)
{
    REQUIRE (frame.getMessageTimer().isTimerRunning());
    frame.getMessageTimer().timerCallback();
}

bool nearly (float a, float b) { return std::abs (a - b) < 1.0e-4f; }

float storedCutoff (const juce::File& bankFile, int slot)
{
    PresetRig other;
    REQUIRE (other.presets().loadBankFile (bankFile).isEmpty());
    REQUIRE (other.presets().selectProgram (slot));
    return other.get ("lower.vcf.cutoff");
}
} // namespace

// -------------------------------------------------------------------------------------------------
// Stale state: the program changes while the Save window is open
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R25: a host program change while the Save window is open closes it, writes nothing and says so", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    const auto file = rig.makeUserBank();
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.41f);
    const auto editedName = pm.currentName();
    const auto before = storedCutoff (file, 5);

    auto& w = rig.openWindow();
    REQUIRE (w.ask() == m::SaveAsk::NewProgram);
    REQUIRE (w.nameText() == editedName);

    rig.proc.setCurrentProgram (7); // the host (or a MIDI program change) while the window is open
    rig.tick();
    REQUIRE (pm.currentIndex() == 7);
    CHECK_FALSE (rig.frame().isDialogOpen());
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0] == "The program changed; nothing was saved.");
    CHECK (heard.errors.isEmpty());
    CHECK (nearly (storedCutoff (file, 5), before));
    w.commit(); // a stale click on the closed window writes nothing either
    CHECK_FALSE (pm.userBankFile().exists());
    CHECK (nearly (storedCutoff (file, 5), before));
    CHECK (heard.messages.size() == 1);
}

TEST_CASE ("R25: a host restore on its own thread while the window is open: nothing is stored (nobody told the window)", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    const auto file = rig.makeUserBank();
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.41f);
    const auto before = storedCutoff (file, 5);
    auto& w = rig.openWindow();
    // A host restores the session on its own thread: the manager's change message is only sent from the message thread,
    // so the window is not told; the commit must still find the program replaced.
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    rig.set ("lower.vcf.cutoff", 0.2f);
    std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
    host.join();
    REQUIRE (rig.frame().isDialogOpen()); // nobody told the window
    w.commit();
    CHECK (nearly (storedCutoff (file, 5), before));
    CHECK_FALSE (pm.userBankFile().exists());
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0] == "The program changed; nothing was saved.");
}

TEST_CASE ("R25: the commit itself checks the program again: no file dialog opens and no folder is made (nobody told the window)", "[ui][save][stale]")
{
    // The window's own check at Save is the only guard before the file dialog: without it the dialog would open (and its
    // folder be made, R27), and only the check when the dialog returns would catch the replaced program.
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (5));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    rig.set ("lower.vcf.cutoff", 0.41f);
    auto& w = rig.openWindow();
    std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
    host.join();
    REQUIRE (rig.frame().isDialogOpen()); // nobody told the window
    w.saveToFile (presets::PresetActions::kSaveProgram);
    CHECK (heard.requests.empty());                          // no file dialog
    CHECK_FALSE (pm.getLocations().programs().exists());     // and no folder for it
    CHECK_FALSE (rig.frame().isDialogOpen());
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0] == m::kProgramChanged);
    CHECK (heard.kinds[0] == m::MessageKind::NotSaved);
    CHECK (heard.errors.isEmpty());
}

TEST_CASE ("R25: a session restore and a Browser selection close the window; a parameter edit does not and the sound saved is the one at Save", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    const auto file = rig.makeUserBank();
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.41f);

    SECTION ("a parameter edit while the window is open: it stays, and Save stores the sound as it is then")
    {
        auto& w = rig.openWindow();
        rig.set ("lower.vcf.cutoff", 0.83f);
        rig.tick();
        REQUIRE (rig.frame().isDialogOpen());
        w.commit();
        CHECK (heard.errors.isEmpty());
        REQUIRE (heard.messages.size() == 1);
        CHECK (heard.messages[0].startsWith ("Saved \""));
        CHECK (std::abs (storedCutoff (pm.userBankFile(), 0) - 0.83f) < 0.01f);
    }
    SECTION ("a session restore while the window is open")
    {
        juce::MemoryBlock session;
        rig.proc.getStateInformation (session);
        rig.openWindow();
        rig.set ("lower.vcf.cutoff", 0.2f);
        rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
        rig.tick();
        CHECK_FALSE (rig.frame().isDialogOpen());
        REQUIRE (heard.messages.size() == 1);
        CHECK (heard.messages[0] == "The program changed; nothing was saved.");
    }
    SECTION ("choosing a program in the Browser while the window is open")
    {
        rig.openWindow();
        REQUIRE (pm.selectProgram (9));
        CHECK_FALSE (rig.frame().isDialogOpen());
        REQUIRE (heard.messages.size() == 1);
        CHECK (heard.messages[0] == "The program changed; nothing was saved.");
    }
    SECTION ("Init while the window is open")
    {
        rig.openWindow();
        pm.initialise();
        CHECK_FALSE (rig.frame().isDialogOpen());
    }
}

TEST_CASE ("R25: a file dialog of a save that is still open when the program is replaced writes nothing when it returns", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    auto& pm = rig.pm();
    rig.set ("lower.vcf.cutoff", 0.41f);

    SECTION ("a program file")
    {
        auto& w = rig.openWindow();
        w.saveToFile (presets::PresetActions::kSaveProgram);
        REQUIRE (heard.pendingFiles.size() == 1);
        REQUIRE (pm.selectProgram (3));
        const auto target = pm.getLocations().programs().getChildFile ("Late.vsprog");
        heard.pendingFiles[0] (target);
        CHECK_FALSE (target.existsAsFile());
        REQUIRE (heard.messages.size() == 1);
        CHECK (heard.messages[0] == "The program changed; nothing was saved.");
    }
    SECTION ("a new bank")
    {
        rig.bar().getActions().handleMoreChoice (presets::PresetActions::kIntoNewBank);
        REQUIRE (heard.pendingFiles.size() == 1);
        REQUIRE (pm.selectProgram (3));
        const auto target = rig.banks().getChildFile ("Late.vsbank");
        heard.pendingFiles[0] (target);
        CHECK_FALSE (target.existsAsFile());
        CHECK (pm.isFactoryBank());
    }
    SECTION ("a bank file: after the file dialog, and after the slot menu")
    {
        rig.makeUserBank ("Other", "other.vsbank");
        rig.set ("lower.vcf.cutoff", 0.41f);
        rig.bar().getActions().handleMoreChoice (presets::PresetActions::kIntoBankFile);
        REQUIRE (heard.pendingFiles.size() == 1);
        REQUIRE (pm.selectProgram (3));
        heard.pendingFiles[0] (rig.banks().getChildFile ("other.vsbank"));
        CHECK (heard.menus.empty()); // no slot menu: the program was replaced
        REQUIRE (heard.messages.size() == 1);
    }
}

TEST_CASE ("Review: the editor closes with the Save window, a file dialog or the default question open; nothing runs later", "[ui][save][lifetime]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    rig.set ("lower.vcf.cutoff", 0.55f);

    SECTION ("the Save window open")
    {
        rig.openWindow();
        rig.editor.reset();
        CHECK (pm.isModified());
        rig.open();
        rig.show();
        auto& w = rig.openWindow(); // the reopened editor works
        CHECK (w.ask() == m::SaveAsk::NewProgram);
        w.cancel();
    }
    SECTION ("a file dialog of the window open (its answer arrives after the editor closed)")
    {
        Heard heard;
        heard.install (rig.bar().getActions());
        auto& w = rig.openWindow();
        w.saveToFile (presets::PresetActions::kSaveProgram);
        REQUIRE (heard.pendingFiles.size() == 1);
        rig.editor.reset();
        heard.pendingFiles[0] (pm.getLocations().programs().getChildFile ("Late.vsprog"));
        CHECK_FALSE (pm.getLocations().programs().getChildFile ("Late.vsprog").exists());
        CHECK (heard.messages.isEmpty());
        CHECK (pm.isModified());
        CHECK_FALSE (pm.isDetached());
    }
    SECTION ("the default question (an asynchronous alert window) open")
    {
        const auto name = pm.currentName();
        rig.page().getActions().newBlankProgram();
        auto* mcm = juce::ModalComponentManager::getInstance();
        REQUIRE (mcm->getNumModalComponents() == 1);
        rig.editor.reset(); // ~PresetActions dismisses it as Cancel
        ModalFlush::run();
        CHECK (mcm->getNumModalComponents() == 0);
        CHECK (pm.currentName() == name);
        CHECK (pm.isModified());
    }
}

TEST_CASE ("Review: the default question (not the tests' asker): texts, buttons, Return and Esc are Cancel, Discard starts blank (R24)", "[ui][save][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (4));
    rig.set ("lower.vcf.cutoff", 0.66f);
    const auto name = pm.currentName();
    auto* mcm = juce::ModalComponentManager::getInstance();
    const auto ask = [&] () -> juce::AlertWindow& {
        rig.page().getActions().newBlankProgram();
        REQUIRE (mcm->getNumModalComponents() == 1);
        auto* aw = dynamic_cast<juce::AlertWindow*> (mcm->getModalComponent (0));
        REQUIRE (aw != nullptr);
        return *aw;
    };

    auto& first = ask();
    CHECK (first.getName() == "Unsaved changes");
    REQUIRE (first.getNumButtons() == 2);
    CHECK (first.getButton ("Discard changes") != nullptr);
    CHECK (first.getButton ("Cancel") != nullptr);
    // Return and Esc are Cancel's keys (AlertWindow::keyPressed clicks the button that registered the key).
    const juce::KeyPress returnKey (juce::KeyPress::returnKey), escapeKey (juce::KeyPress::escapeKey);
    CHECK (first.getButton ("Cancel")->isRegisteredForShortcut (returnKey));
    CHECK (first.getButton ("Cancel")->isRegisteredForShortcut (escapeKey));
    CHECK_FALSE (first.getButton ("Discard changes")->isRegisteredForShortcut (returnKey));
    first.getButton ("Cancel")->onClick();
    ModalFlush::run();
    CHECK (mcm->getNumModalComponents() == 0);
    CHECK (pm.currentName() == name);
    CHECK (pm.isModified());

    auto& third = ask();
    third.getButton ("Discard changes")->onClick();
    ModalFlush::run();
    CHECK (mcm->getNumModalComponents() == 0);
    CHECK (pm.currentName() == "Init");
}

// -------------------------------------------------------------------------------------------------
// Failing writes: error only, nothing changes
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R29: a save that cannot be written reports an error, confirms nothing, changes nothing and opens the window again with the user's choices", "[ui][save][errors]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    Heard heard;
    heard.install (rig.bar().getActions());

    struct State
    {
        presets::BankStatus status;
        juce::String bank, name;
        int index;
        bool detached, modified;
        bool operator== (const State& o) const
        {
            return status == o.status && bank == o.bank && name == o.name && index == o.index && detached == o.detached && modified == o.modified;
        }
    };
    const auto state = [&] { return State { pm.bankStatus(), pm.bankName(), pm.currentName(), pm.currentIndex(), pm.isDetached(), pm.isModified() }; };
    const auto reopened = [&] () -> ui::SaveWindow& {
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    };

    SECTION ("a new program, User's file read-only")
    {
        int slot = -1;
        REQUIRE (pm.storeInUser (slot, "First").isEmpty());
        rig.makeUserBank();
        REQUIRE (pm.selectProgram (3));
        rig.set ("lower.vcf.cutoff", 0.2f);
        const auto before = state();
        const auto bytes = readText (pm.userBankFile());
        vs::tsupport::ReadOnlyFileScope readOnly (pm.userBankFile());
        REQUIRE (readOnly.stopsWrites());
        auto& w = rig.openWindow();
        w.setNameText ("Typed Name");
        w.commit();
        readOnly.release();
        CHECK (heard.errors.size() == 1);
        CHECK (heard.messages.isEmpty());
        CHECK (state() == before);
        CHECK (readText (pm.userBankFile()) == bytes);
        auto& again = reopened();
        CHECK (again.ask() == m::SaveAsk::NewProgram);
        CHECK (again.nameText() == "Typed Name");
        again.cancel();
        CHECK_FALSE (rig.frame().isDialogOpen());
    }
    SECTION ("over another version, the bank file read-only: the question and the choice come back")
    {
        const auto file = rig.makeUserBank();
        REQUIRE (pm.selectProgram (3));
        rig.set ("lower.vcf.cutoff", 0.2f);
        {
            PresetRig other;
            REQUIRE (other.presets().loadBankFile (file).isEmpty());
            REQUIRE (other.presets().selectProgram (3));
            REQUIRE (other.presets().storeInBank (3, "Theirs").isEmpty());
        }
        rig.bar().getActions().save (rig.bar().getSaveButton());
        auto& w = reopened();
        REQUIRE (w.ask() == m::SaveAsk::OtherVersion);
        const auto before = state();
        const auto bytes = readText (file);
        vs::tsupport::ReadOnlyFileScope readOnly (file);
        REQUIRE (readOnly.stopsWrites());
        w.chooseReplace (true);
        w.setNameText ("Typed Name");
        w.commit();
        readOnly.release();
        CHECK (heard.errors.size() == 1);
        CHECK (heard.messages.isEmpty());
        CHECK (state() == before);
        CHECK (readText (file) == bytes);
        auto& again = reopened();
        CHECK (again.ask() == m::SaveAsk::OtherVersion);
        CHECK (again.replaces());
        CHECK (again.nameText() == "Typed Name");
        again.commit(); // now it can be written
        CHECK (heard.messages == juce::StringArray { "Saved \"Typed Name\" into A4 of \"My Bank\", replacing \"Theirs\"." });
    }
    SECTION ("a tone file of More... whose name is taken by a folder: the window and the name come back")
    {
        rig.set ("lower.vcf.cutoff", 0.2f);
        const auto before = state();
        heard.answer = rig.pm().getLocations().tones().getChildFile ("Tone X.vstone");
        REQUIRE (heard.answer.createDirectory());
        auto& w = rig.openWindow();
        w.setNameText ("Tone X");
        w.saveToFile (presets::PresetActions::kSaveTone + 1);
        REQUIRE (heard.requests.size() == 1);
        CHECK (heard.requests[0].suggestedName == "Tone X Upper");
        CHECK (heard.errors.size() == 1);
        CHECK (heard.messages.isEmpty());
        CHECK (state() == before);
        CHECK (reopened().nameText() == "Tone X");
    }
    SECTION ("the two bank saves of the More... menu have no window to open again: the error, and nothing changed")
    {
        rig.set ("lower.vcf.cutoff", 0.2f);
        const auto before = state();
        heard.answer = rig.banks().getChildFile ("My bank.vsbank");
        REQUIRE (heard.answer.createDirectory()); // the name is taken by a folder
        rig.bar().getActions().handleMoreChoice (presets::PresetActions::kIntoNewBank);
        CHECK (heard.errors.size() == 1);
        heard.answer = rig.banks().getChildFile ("Not a bank.vsbank");
        REQUIRE (heard.answer.replaceWithText ("{ \"hello\": 1 }"));
        rig.bar().getActions().handleMoreChoice (presets::PresetActions::kIntoBankFile);
        CHECK (heard.menus.empty()); // no slot menu for a file that is no bank
        CHECK (heard.errors.size() == 2);
        CHECK (heard.messages.isEmpty());
        CHECK (state() == before);
        CHECK_FALSE (rig.frame().isDialogOpen());
    }
}

// -------------------------------------------------------------------------------------------------
// The name field
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review: the name field: only spaces keeps the suggested name; a long name is stored as the manager cleans it and confirmed so", "[ui][save][name]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    Heard heard;
    heard.install (rig.bar().getActions());
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (2));
    const auto original = pm.currentName();
    rig.set ("lower.vcf.cutoff", 0.3f);

    auto& w = rig.openWindow();
    w.setNameText ("    ");
    w.commit();
    REQUIRE (heard.messages.size() == 1);
    CHECK (pm.isUserBankShown());
    CHECK (pm.programName (0) == original);

    rig.set ("lower.vcf.cutoff", 0.31f);
    auto& w2 = rig.openWindow();
    w2.setNameText (juce::String::repeatedString ("Long", 80));
    w2.commit();
    REQUIRE (heard.messages.size() == 2);
    INFO (heard.messages[1]);
    CHECK (heard.messages[1].contains ("\"" + juce::String (m::shortName (pm.programName (1).toStdString())) + "\"")); // R26: cut in the middle
    CHECK (pm.linkedIndex() == 1);
    CHECK (pm.programName (1).length() < 320);
    CHECK (heard.errors.isEmpty());
}

// -------------------------------------------------------------------------------------------------
// Texts the user sees, measured
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R26: every confirmation of the design's table fits the whole help row at 100 % with names of 24 characters; longer names are cut in the middle", "[ui][save][layout]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto* theme = dynamic_cast<ui::Theme*> (&rig.editor->getLookAndFeel());
    REQUIRE (theme != nullptr);
    const ui::PaintFonts fonts (*theme);
    const float row = static_cast<float> (rig.frame().getHelpLine().getWidth()) - 2.0f * 12.0f - 52.0f; // HelpLine::paint: gutters and the word SAVED
    const std::string name24 = "Abcdefghijklmnopqrstuvwx";   // 24 characters
    const std::string bank24 = "Copper Fanfare Remix v22";    // 24 characters of ordinary text
    const std::string file24 = bank24 + ".vsbank";
    const std::string folder = "Desktop folder";
    REQUIRE (name24.size() == 24);
    REQUIRE (bank24.size() == 24);
    // One entry per row of the table "Confirmation texts"; the warning of R19 is a message of its own.
    const std::vector<std::pair<const char*, std::string>> rows {
        { "a new program in User", m::savedIntoUser (bank24, "H8", true) },
        { "in place", m::savedInPlace (bank24, { "H8", true, {} }) },
        { "in place in a bank file", m::savedInPlace (bank24, { "H8", false, bank24 }) },
        { "replacing in User", m::savedReplacing (bank24, { "H8", true, {} }, bank24) },
        { "replacing in a bank file", m::savedReplacing (bank24, { "H8", false, bank24 }, bank24) },
        { "new bank file", m::savedIntoNewBank (bank24, "H8", bank24, "Banks folder", bank24) },
        { "new bank file outside Banks", m::savedIntoNewBank (bank24, "H8", bank24, folder, bank24) },
        { "into a bank file", m::savedIntoBankFile (bank24, { "H8", false, bank24 }, file24) },
        { "program file", m::savedProgramFile (bank24, bank24 + ".vsprog", "Exitium/Vintage Synth/Programs") },
        { "tone file", m::savedToneFile ("Upper", bank24 + " Upper.vstone", "Tones folder") },
        { "bank file", m::savedBankFile (bank24, 64, file24, "Exitium/Vintage Synth/Banks", "") },
        { "bank file, program changed", m::savedBankFile (bank24, 64, file24, "Exitium/Vintage Synth/Banks", bank24) },
        { "the warning of R19", m::banksWarning (true) },
        { "the program changed", m::kProgramChanged },
        { "the bank changed", m::kBankChanged },
        { "the bank file changed", m::kBankFileChanged },
    };
    for (const auto& [label, text] : rows)
    {
        const auto width = ui::PreparedText::widthOf (juce::String::fromUTF8 (text.c_str()), fonts.text);
        INFO (label << ": " << text << "\n  width " << width << " px, row " << row << " px");
        CHECK (width <= row);
    }
    CHECK (name24.size() == m::shortName (name24).size());
    // Longer names are cut in the middle, inside the sentence; what is left is 24 characters.
    const std::string longName = "A bank with a rather long name for the note";
    const auto cut = m::shortName (longName);
    CHECK (cut.size() == 24);
    CHECK (cut.substr (0, 5) == "A ban");
    CHECK (cut.substr (cut.size() - 4) == "note");
    CHECK (cut.find ("...") != std::string::npos);
    CHECK (m::savedInPlace (longName, { "A1", false, "Short" }) == "Saved \"" + cut + "\" into A1 of \"Short\".");
    CHECK (m::shortFile ("Another long long long bank name.vsbank").size() == 24 + 7);
    CHECK (m::shortFile ("Another long long long bank name.vsbank").find (".vsbank") == 24);
}

TEST_CASE ("Review: the program that would be replaced is told to a screen reader too, with its whole name (R14, 9.2.5)", "[ui][save][a11y]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    const juce::String longName ("A program with quite a long name of its own");
    auto choices = vs::tsupport::saveChoicesFor (m::SaveAsk::OtherVersion, rig.pm());
    choices.question.held->meta.name = longName;
    rig.bar().getActions().reopenSaveWindow (choices);
    auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
    REQUIRE (w != nullptr);
    CHECK (w->getChoiceGroup().getTitle() == "User B3 holds \"" + longName + "\" now.");
    CHECK (w->getChoiceGroup().createAccessibilityHandler()->getRole() == juce::AccessibilityRole::group);
    CHECK (w->getNameField().getDescription().contains ("User B3 holds "));
    CHECK (w->getReplaceButton().getTitle() == "Replace the one in User B3");
    CHECK (w->getKeepButton().getTitle() == "Keep both: save this one into User A1 (free)");
    for (juce::Component* b : { static_cast<juce::Component*> (&w->getKeepButton()), static_cast<juce::Component*> (&w->getReplaceButton()) })
        CHECK (b->createAccessibilityHandler()->getRole() == juce::AccessibilityRole::radioButton);
    juce::Component& keepRadio = w->getKeepButton(); // the handler is public in Component only
    juce::Component& replaceRadio = w->getReplaceButton();
    CHECK (keepRadio.createAccessibilityHandler()->getCurrentState().isChecked());
    CHECK_FALSE (replaceRadio.createAccessibilityHandler()->getCurrentState().isChecked());
    w->getReplaceButton().setToggleState (true, juce::sendNotificationSync); // what a press of it does
    CHECK (w->replaces());
    w->cancel();
}

// -------------------------------------------------------------------------------------------------
// A session whose bank is missing
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R28: with the session's bank missing or pending, the save as a bank file names the bank shown \"Factory\": title, suggested name, confirmation and the copy", "[ui][save][missing]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "Mine.vsbank");
    REQUIRE (pm.storeInBank (0, "Only In Mine").isEmpty());
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (file.deleteFile());
    rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    Heard heard;
    heard.install (rig.page().getActions());
    heard.answer = rig.banks().getChildFile ("Factory copy.vsbank");

    const auto copyAndCheck = [&] {
        heard.requests.clear();
        heard.messages.clear();
        rig.page().getActions().handleMoreChoice (presets::PresetActions::kSaveBank);
        REQUIRE (heard.requests.size() == 1);
        CHECK (heard.requests[0].suggestedName == "Factory copy");
        CHECK (heard.requests[0].title == "Save \"Factory\" as a bank file (64 programs)");
        REQUIRE (heard.messages.size() == 1);
        CHECK (heard.messages[0].startsWith ("Saved \"Factory\" (64 programs) as Factory copy.vsbank"));
        PresetRig other;
        REQUIRE (other.presets().loadBankFile (heard.answer).isEmpty());
        CHECK (other.presets().bankName() == "Factory copy");
        CHECK (other.presets().programName (0) != "Only In Mine");
        CHECK (heard.answer.deleteFile());
    };

    SECTION ("pending: the session names a bank that is not looked up yet")
    {
        REQUIRE (pm.bankStatus() == presets::BankStatus::Pending);
        CHECK (pm.bankName() == "Mine"); // what the chooser shows ("Mine (loading)") does not change (R22)
        copyAndCheck();
    }
    SECTION ("missing: the lookup found no file")
    {
        for (int i = 0; i < 5; ++i)
        {
            pm.pollRequests();
            rig.tick();
        }
        REQUIRE (pm.bankStatus() == presets::BankStatus::Missing);
        CHECK (rig.page().bankButtonText() == "bank not found: Mine");
        CHECK (rig.page().noteText() == m::kFactoryNote);
        copyAndCheck();
    }
}

// -------------------------------------------------------------------------------------------------
// Layout
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review: the Browser's panel and the Save window: no child overlaps another or leaves its parent", "[ui][save][layout]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    const auto checkChildren = [] (juce::Component& parent, const char* what) {
        std::vector<juce::Component*> kids;
        for (auto* c : parent.getChildren())
            if (c->isVisible() && ! c->getBounds().isEmpty())
                kids.push_back (c);
        for (size_t i = 0; i < kids.size(); ++i)
        {
            INFO (what << ": " << kids[i]->getTitle() << " " << kids[i]->getBounds().toString());
            CHECK (parent.getLocalBounds().contains (kids[i]->getBounds()));
            for (size_t j = i + 1; j < kids.size(); ++j)
            {
                INFO ("and " << kids[j]->getTitle() << " " << kids[j]->getBounds().toString());
                CHECK_FALSE (kids[i]->getBounds().intersects (kids[j]->getBounds()));
            }
        }
    };
    std::vector<juce::Component*> panels;
    for (auto* c : rig.page().getChildren())
        if (c->getTitle() == "Selected program" || c->getTitle() == "What you hear")
            panels.push_back (c);
    REQUIRE (panels.size() == 2);
    const auto checkPage = [&] (const char* what) {
        rig.tick();
        for (auto* panel : panels)
            checkChildren (*panel, what);
        checkChildren (rig.page(), what);
    };
    checkPage ("Browser, factory");
    rig.makeUserBank();
    checkPage ("Browser, a bank file");
    REQUIRE (rig.pm().showUser().isEmpty());
    checkPage ("Browser, User");

    rig.set ("lower.vcf.cutoff", 0.4f);
    for (const auto ask : vs::tsupport::kSaveAsks)
    {
        INFO (vs::tsupport::nameOf (ask));
        rig.bar().getActions().reopenSaveWindow (vs::tsupport::saveChoicesFor (ask, rig.pm()));
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        CHECK (rig.frame().getLocalBounds().withTrimmedBottom (24).contains (w->getBounds()));
        checkChildren (*w, "Save window");
        checkChildren (w->getChoiceGroup(), "Save window, the choices");
        w->cancel();
    }
}

// -------------------------------------------------------------------------------------------------
// Pictures at 150 % (the author's shots are 100 % only)
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review shots: the Browser and the Save window at 150 %, a long confirmation in the help line", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    for (int percent : { 100, 150 })
    {
        ReviewRig rig;
        rig.editor->setSizePercent (percent);
        const auto write = [&] (const juce::String& name) {
            rig.tick();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile ("review_" + juce::String (percent) + "_" + name + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        };
        auto& pm = rig.pm();
        REQUIRE (pm.selectProgram (2));
        rig.set ("lower.vcf.cutoff", 0.4f);
        write ("01_browser_factory_changed");
        rig.makeUserBank ("A bank with a rather long name for the note", "long.vsbank");
        REQUIRE (pm.selectProgram (3));
        rig.set ("lower.vcf.cutoff", 0.45f);
        write ("02_browser_your_bank_long_name");
        int n = 3;
        for (const auto ask : vs::tsupport::kSaveAsks)
        {
            rig.bar().getActions().reopenSaveWindow (vs::tsupport::saveChoicesFor (ask, pm));
            write ("0" + juce::String (n++) + "_save_window_" + juce::String (vs::tsupport::nameOf (ask)).replaceCharacter (' ', '_'));
            rig.frame().closeDialog();
        }
        auto& actions = rig.bar().getActions();
        actions.setFileSource ([&rig] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
            done (rig.temp.dir.getChildFile ("Elsewhere").getChildFile (r.suggestedName + r.extension));
        });
        actions.saveIntoNewBank ({});
        write ("07_help_line_after_new_bank_outside_banks");
        rig.editor->selectPage (kBrowserPage, 1);
        rig.set ("key.mode", 0.0f); // Whole: the banner takes the right of the help row
        rig.set ("lower.vcf.cutoff", 0.47f); // changed: the copy's confirmation adds its sentence
        actions.saveBankCopy();
        write ("08_help_line_bank_copy_with_banner");
    }
}

// -------------------------------------------------------------------------------------------------
// R25: the discard question
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R25: a discard question open when the program is replaced is dismissed as Cancel; nothing is discarded and the next question opens", "[ui][save][stale][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.page().getActions());
    heard.discardAnswer.reset();
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.6f);
    rig.page().getInitButton().onClick();
    REQUIRE (heard.pendingQuestions.size() == 1);

    SECTION ("a host program change")
    {
        rig.proc.setCurrentProgram (7);
        rig.tick();
        REQUIRE (pm.currentIndex() == 7);
    }
    SECTION ("a choice in the Browser")
    {
        REQUIRE (pm.selectProgram (9));
    }
    SECTION ("a session restore")
    {
        juce::MemoryBlock session;
        rig.proc.getStateInformation (session);
        rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
        rig.tick();
    }
    CHECK_FALSE (rig.page().getActions().isAsking());
    const auto name = pm.currentName();
    heard.pendingQuestions[0] (true); // a late "Discard changes" of the question that is gone
    CHECK (pm.currentName() == name);
    CHECK (heard.messages.isEmpty()); // the question says nothing when it is dismissed
    rig.set ("lower.vcf.cutoff", 0.7f);
    rig.page().getInitButton().onClick();
    CHECK (heard.questions.size() == 2); // a new question can be asked
}

TEST_CASE ("R25: an edit of a parameter does not dismiss the question; the file dialog after Discard belongs to the program asked about", "[ui][save][stale][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.page().getActions());
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank();
    pm.setBank ({}, juce::File());
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.6f);

    SECTION ("an edit while the question is open")
    {
        heard.discardAnswer.reset();
        rig.page().getInitButton().onClick();
        rig.set ("lower.vcf.cutoff", 0.9f);
        REQUIRE (rig.page().getActions().isAsking());
        heard.pendingQuestions[0] (true);
        CHECK (pm.currentName() == "Init");
    }
    SECTION ("the program is replaced while the bank file dialog is open")
    {
        heard.answer = juce::File(); // the file dialog stays open
        rig.page().getActions().handleMoreChoice (presets::PresetActions::kOpenBank); // answered Discard at once
        REQUIRE (heard.requests.size() == 1);
        REQUIRE (heard.pendingFiles.size() == 1);
        REQUIRE (pm.selectProgram (3));
        heard.pendingFiles[0] (file);
        CHECK (pm.isFactoryBank()); // not loaded
        CHECK (heard.errors.isEmpty());
        REQUIRE (heard.messages.size() == 1); // and the help row says so
        CHECK (heard.messages[0] == "The program changed; no bank was loaded.");
        CHECK (heard.kinds[0] == m::MessageKind::Note);
    }
    SECTION ("the same dialog without a replaced program loads")
    {
        rig.page().getActions().handleMoreChoice (presets::PresetActions::kOpenBank);
        heard.pendingFiles.back() (file);
        CHECK (pm.bankStatus() == presets::BankStatus::User);
    }
}

TEST_CASE ("R24: one question at a time in an editor: the bar and the Browser share it", "[ui][save][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.page().getActions());
    heard.install (rig.bar().getActions());
    heard.discardAnswer.reset();
    rig.set ("lower.vcf.cutoff", 0.37f);
    rig.bar().getInitButton().onClick();
    REQUIRE (heard.questions.size() == 1);
    CHECK (rig.page().getActions().isAsking());
    rig.page().getInitButton().onClick(); // the Browser asks while the bar's question is open: nothing new
    rig.page().getActions().handleMoreChoice (presets::PresetActions::kOpenBank);
    rig.bar().getActions().handleMoreChoice (presets::PresetActions::kOpenBank);
    CHECK (heard.questions.size() == 1);
    heard.pendingQuestions[0] (false);
    CHECK_FALSE (rig.page().getActions().isAsking());
    rig.page().getInitButton().onClick();
    CHECK (heard.questions.size() == 2);
}

TEST_CASE ("R24: the default question: one window at a time in an editor, centred over the editor, Cancel on Return and Esc", "[ui][save][discard][default]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
#if JUCE_MAC
    // The editor on a real window of its own (the test rig's editor has none), so that there is something to centre over.
    // Also below 100 %: the editor picks 75 % on a small screen (a CI runner's), and then the frame is scaled and the
    // question window gets a desktop scale of its own, so its bounds are not in screen coordinates. The first run
    // keeps the size the editor chose for this screen (0): a size larger than the screen is not forced on it.
    if (const int sizePercent = GENERATE (0, 75); sizePercent != 0)
        rig.editor->setSizePercent (sizePercent);
    rig.editor->setTopLeftPosition (120, 120);
    rig.editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    REQUIRE (rig.frame().getPeer() != nullptr);
#endif
    auto* mcm = juce::ModalComponentManager::getInstance();
    rig.set ("lower.vcf.cutoff", 0.37f);
    rig.bar().getInitButton().onClick();
    REQUIRE (mcm->getNumModalComponents() == 1);
    rig.page().getInitButton().onClick();
    rig.page().getActions().handleMoreChoice (presets::PresetActions::kOpenBank);
    CHECK (mcm->getNumModalComponents() == 1);
    auto* window = dynamic_cast<juce::AlertWindow*> (mcm->getModalComponent (0));
    REQUIRE (window != nullptr);
    // Centred over the editor's frame (its associated component), as far as the screen allows. Both in screen
    // coordinates: the window's own bounds are in its scaled desktop coordinates.
    const auto frameCentre = rig.frame().localPointToGlobal (rig.frame().getLocalBounds().getCentre());
    const auto windowOnScreen = window->getScreenBounds();
    const auto windowCentre = windowOnScreen.getCentre();
    // JUCE keeps the window inside the user area of the frame's display, reduced by 12 of the window's own
    // units: 24 screen units cover every editor size up to 200 %.
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (rig.frame().getScreenBounds());
    // Checked where the editor sits on a real window: always on macOS (above); elsewhere only if the rig has one.
    const bool canCentre = rig.frame().getPeer() != nullptr && display != nullptr
                           && display->userBounds.toNearestInt().reduced (24).contains (windowOnScreen.withCentre (frameCentre));
#if JUCE_MAC
    CHECK (canCentre);
#endif
    if (canCentre)
    {
        CHECK (std::abs (windowCentre.x - frameCentre.x) <= 2);
        CHECK (std::abs (windowCentre.y - frameCentre.y) <= 2);
    }
    window->getButton (m::kCancel)->onClick();
    ModalFlush::run();
    CHECK (mcm->getNumModalComponents() == 0);
    CHECK_FALSE (rig.bar().getActions().isAsking());
#if JUCE_MAC
    rig.editor->removeFromDesktop();
#endif
}

// -------------------------------------------------------------------------------------------------
// R26: messages
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R26: a confirmation and then its warning, each for its own time (the real timer); a hover leaves the confirmation and never drops the warning", "[ui][save][confirm][queue]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& frame = rig.frame();
    auto& line = frame.getHelpLine();

    SECTION ("each message has its own time (the timer's own callback ends each; no wall clock)")
    {
        frame.showMessage ("Saved it.", 8000, m::MessageKind::Saved);
        CHECK (frame.messageMilliseconds() == 8000);
        CHECK (line.getLabel() == "SAVED");
        frame.queueMessage ("The warning.", 6000, m::MessageKind::Note); // a duration of its own, unlike the first
        CHECK (frame.queuedMessageCount() == 1);
        CHECK (line.getText() == "Saved it.");
        CHECK (frame.messageMilliseconds() == 8000); // queuing does not restart or shorten the one shown
        messageTimeUp (frame);
        CHECK (line.isMessage());
        CHECK (line.getText() == "The warning.");
        CHECK (line.getLabel() == "NOTE");
        CHECK (frame.queuedMessageCount() == 0);
        CHECK (frame.messageMilliseconds() == 6000); // its own full time, from the moment it is shown
        messageTimeUp (frame);
        CHECK_FALSE (frame.isShowingMessage()); // back to the hint
        CHECK (line.getLabel() == "HELP");
        CHECK (frame.messageMilliseconds() == 0);
    }
    SECTION ("through the editor's own wiring the warning of R19 gets the full 8 s of its own after its confirmation")
    {
        auto& actions = rig.bar().getActions();
        actions.setFileSource ([&rig] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
            done (rig.temp.dir.getChildFile ("Elsewhere").getChildFile (r.suggestedName + r.extension));
        });
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.saveIntoNewBank ({});
        REQUIRE (line.getText().startsWith ("Saved \""));
        CHECK (line.getLabel() == "SAVED");
        CHECK (frame.messageMilliseconds() == ui::SaveWindow::kMessageMs);
        REQUIRE (frame.queuedMessageCount() == 1);
        messageTimeUp (frame);
        CHECK (line.getText() == juce::String (m::kOutsideBanks));
        CHECK (line.getLabel() == "NOTE");
        CHECK (frame.messageMilliseconds() == ui::SaveWindow::kMessageMs);
        messageTimeUp (frame);
        CHECK_FALSE (frame.isShowingMessage());
    }
    SECTION ("a new confirmation drops what was queued behind the old one")
    {
        frame.showMessage ("First.", 8000);
        frame.queueMessage ("Old warning.", 8000);
        frame.showMessage ("Second.", 8000);
        CHECK (frame.queuedMessageCount() == 0);
    }
    SECTION ("hovering a control: the confirmation stays its whole time, and the warning follows it")
    {
        frame.showMessage ("Saved it.", 8000, m::MessageKind::Saved);
        frame.queueMessage ("The warning.", 6000);
        frame.hoverHelp (&rig.page().getSaveButton());
        CHECK (line.getText() == "Saved it.");
        CHECK (frame.messageMilliseconds() == 8000);
        messageTimeUp (frame);
        CHECK (line.getText() == "The warning.");
        CHECK (frame.messageMilliseconds() == 6000);
    }
    SECTION ("hovering a control: a note ends, the message queued behind it is not dropped")
    {
        frame.showMessage ("A note.", 8000);
        frame.queueMessage ("The warning.", 8000);
        frame.hoverHelp (&rig.page().getSaveButton());
        CHECK (line.isMessage());
        CHECK (line.getText() == "The warning.");
        CHECK (frame.queuedMessageCount() == 0);
        frame.hoverHelp (&rig.page().getInitButton()); // another hover ends the warning too
        CHECK_FALSE (line.isMessage());
        CHECK (line.getText().startsWith ("New blank program: "));
    }
    SECTION ("a note with nothing queued is ended by a hover as before")
    {
        frame.showMessage ("A note.", 8000);
        frame.hoverHelp (&rig.page().getSaveButton());
        CHECK_FALSE (line.isMessage());
    }
}

TEST_CASE ("R26: a confirmation has the whole help row: the Upper-in-Whole banner is not drawn while it shows", "[ui][save][confirm][layout]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& line = rig.frame().getHelpLine();
    line.setSize (1360, 24);
    line.setBanner ("Upper is not heard in this mode");
    const auto sample = [&] {
        const auto image = line.createComponentSnapshot (line.getLocalBounds(), true, 1.0f);
        return image.getPixelAt (line.getWidth() - 200, line.getHeight() / 2);
    };
    const auto withBanner = sample();
    line.showMessage ("Saved something.", "SAVED");
    const auto during = sample();
    line.showHint ("A hint");
    CHECK (sample() == withBanner); // the banner is back
    CHECK (during != withBanner);   // the pill's colour is not there during the message
}

// -------------------------------------------------------------------------------------------------
// R27, R30
// -------------------------------------------------------------------------------------------------

TEST_CASE ("R27: with an empty user area the first new bank lands in Banks without a warning; opening the editor and loading make no folder", "[ui][save][folders]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    const auto root = rig.temp.dir;
    const auto empty = [&] { return root.findChildFiles (juce::File::findFilesAndDirectories, false).isEmpty(); };
    REQUIRE (empty());
    rig.editor.reset();
    rig.open();
    rig.show();
    CHECK (empty()); // opening the editor makes nothing
    // Loading: the dialogs of the load flows are cancelled (never answered) and nothing is made.
    Heard heard;
    heard.install (rig.bar().getActions());
    rig.bar().getActions().loadProgramFile();
    rig.bar().getActions().loadBankFile();
    rig.bar().getActions().loadToneFile (0);
    CHECK (heard.requests.size() == 3);
    CHECK (empty());

    // The first bank: the dialog is about to open, the folder exists and the suggested file is in it.
    bool folderExisted = false;
    rig.bar().getActions().setFileSource ([&] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
        folderExisted = r.folder.isDirectory();
        done (r.folder.getChildFile (r.suggestedName + r.extension));
    });
    rig.set ("lower.vcf.cutoff", 0.3f);
    heard.messages.clear();
    rig.bar().getActions().saveIntoNewBank ("First One");
    CHECK (folderExisted);
    CHECK ((root.getChildFile ("Banks").getChildFile ("My bank.vsbank")).existsAsFile());
    REQUIRE (heard.messages.size() == 1); // no warning of R19
    CHECK (heard.messages[0] == "Saved \"First One\" into A1 of the new bank \"My bank\" (Banks folder). The grid now shows it; the factory bank is unchanged.");
    CHECK (heard.errors.isEmpty());
    CHECK (pm.bankStatus() == presets::BankStatus::User);
}

TEST_CASE ("R30: a name changed in the program file dialog wins over the Name field", "[ui][save][name]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    rig.pm().initialise(); // in no slot: the program takes the file's name (R6)
    rig.set ("lower.vcf.cutoff", 0.3f);
    auto& w = rig.openWindow();
    w.setNameText ("Alpha");
    heard.answer = rig.pm().getLocations().programs().getChildFile ("Beta.vsprog");
    w.saveToFile (presets::PresetActions::kSaveProgram);
    REQUIRE (heard.requests.size() == 1);
    CHECK (heard.requests[0].suggestedName == "Alpha"); // the Name field is the suggested file name
    CHECK (rig.pm().currentName() == "Beta");
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0].startsWith ("Saved a copy of \"Beta\" as Beta.vsprog"));
    PresetRig other;
    REQUIRE (other.presets().loadProgramFile (heard.answer).isEmpty());
    CHECK (other.presets().currentName() == "Beta");
}

// -------------------------------------------------------------------------------------------------
// Screen reader
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Screen reader: every text of the Save window is a text element; the list names the program chosen", "[ui][save][a11y]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    rig.set ("lower.vcf.cutoff", 0.45f);
    const auto requireText = [] (ui::SaveWindow& w, const juce::String& text) {
        juce::Component* found = nullptr;
        for (auto* c : w.getChildren())
            if (c->isVisible() && c->getTitle() == text)
                found = c;
        INFO (text);
        REQUIRE (found != nullptr);
        const auto handler = found->createAccessibilityHandler();
        REQUIRE (handler != nullptr);
        CHECK (handler->getRole() == juce::AccessibilityRole::staticText);
    };
    const auto windowFor = [&rig] (m::SaveAsk ask) -> ui::SaveWindow& {
        rig.bar().getActions().reopenSaveWindow (vs::tsupport::saveChoicesFor (ask, rig.pm()));
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        return *w;
    };
    {
        auto& w = windowFor (m::SaveAsk::NewProgram);
        requireText (w, "Goes into User A1, the first free slot.");
        requireText (w, m::kFactoryStays);
        w.cancel();
    }
    {
        auto& w = windowFor (m::SaveAsk::Full);
        requireText (w, "User is full (64 programs). Choose one to replace:");
        CHECK (w.getProgramList().getTitle() == "Program to replace");
        w.chooseProgram (11);
        CHECK (w.getProgramList().getText() == "B4  Old Pad");
        w.cancel();
    }
    {
        auto& w = windowFor (m::SaveAsk::Unreadable);
        requireText (w, m::kUserUnreadable);
        requireText (w, "User.vsbank: not a bank file.");
        w.cancel();
    }
    // Not a factory program: no line about it.
    rig.makeUserBank();
    auto& w = rig.openWindow();
    for (auto* c : w.getChildren())
        CHECK_FALSE ((c->getTitle() == m::kFactoryStays && c->isVisible()));
    w.cancel();
}

// -------------------------------------------------------------------------------------------------
// Texts, pinned to the design note
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Texts: names in sentences are in double quotes; the extra texts of the design note", "[ui][save][texts]")
{
    CHECK (m::kQuestionTitle == std::string ("Unsaved changes"));
    CHECK (m::kDiscard == std::string ("Discard changes"));
    CHECK (m::discardQuestion ("Copper Fanfare") == "Discard your unsaved changes to \"Copper Fanfare\"?");
    CHECK (m::kBankChanged == std::string ("The bank changed; nothing was saved."));
    CHECK (m::kBankFileChanged == std::string ("The bank file changed; nothing was saved."));
    CHECK (m::kProgramChanged == std::string ("The program changed; nothing was saved."));
    CHECK (m::slotMenuHeader ("Copper Fanfare") == "Save \"Copper Fanfare\" into which slot? It replaces the program named.");
    CHECK (m::bankFileNote ("My Bank", "mine.vsbank") == "Bank file \"My Bank\" (mine.vsbank). Save stores its programs back into it.");
    CHECK (m::bankFileNote ("My Bank", "") == "Bank file \"My Bank\" (outside the Banks folder). Save stores its programs back into it.");
    CHECK (m::savedIntoNewBank ("A", "A1", "B", "Banks folder", "Old")
           == "Saved \"A\" into A1 of the new bank \"B\" (Banks folder). The grid now shows it; \"Old\" is unchanged.");
    // A long bank name and a long file name are cut in the middle in the note (it has two lines of 324 px).
    const auto note = m::bankFileNote ("A bank with a rather long name for the note", "A bank with a rather long name for the note.bsbank");
    CHECK (note.size() < 130);
    CHECK (note.find ("...") != std::string::npos);
    CHECK (note.find (".bsbank") != std::string::npos);
}

// -------------------------------------------------------------------------------------------------
// The Browser's own flows reach the frame; the default handlers
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Browser: its own confirmation reaches the frame's help line through connectSaveFlow and ends after 8 s through the real timer", "[ui][save][confirm][wiring]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig; // no handler is installed by the test: the editor's own wiring
    rig.makeUserBank();
    REQUIRE (rig.pm().selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.42f);
    const auto name = rig.pm().currentName();
    rig.page().getSaveButton().onClick(); // in place
    auto& frame = rig.frame();
    CHECK (frame.isShowingMessage());
    CHECK (frame.getHelpLine().getText() == "Saved \"" + name + "\" into A4 of \"My Bank\".");
    CHECK (frame.messageMilliseconds() == 8000);
    CHECK (frame.getHelpLine().getLabel() == "SAVED");
    // The message timer runs and ends the message when its time is up (its own callback, run here).
    rig.set ("lower.vcf.cutoff", 0.43f);
    rig.page().getSaveButton().onClick();
    REQUIRE (frame.isShowingMessage());
    messageTimeUp (frame);
    CHECK_FALSE (frame.isShowingMessage());
    // The bar's Save reaches it too, and a bank outside Banks: the confirmation, then the warning behind it.
    rig.bar().getActions().setFileSource ([&] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
        done (rig.temp.dir.getChildFile ("Elsewhere").getChildFile (r.suggestedName + r.extension));
    });
    rig.bar().getActions().saveIntoNewBank ({});
    CHECK (frame.getHelpLine().getText().startsWith ("Saved \""));
    CHECK (frame.queuedMessageCount() == 1);
}

TEST_CASE ("Defaults: an error with no handler installed opens an alert window; the default question and message paths are the editor's", "[ui][save][default]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto* mcm = juce::ModalComponentManager::getInstance();
    REQUIRE (mcm->getNumModalComponents() == 0);
    rig.page().getActions().report ("Something went wrong.");
    REQUIRE (mcm->getNumModalComponents() == 1);
    auto* alert = dynamic_cast<juce::AlertWindow*> (mcm->getModalComponent (0));
    REQUIRE (alert != nullptr);
    CHECK (alert->getName() == "Presets");
    alert->exitModalState (0);
    ModalFlush::run();
    CHECK (mcm->getNumModalComponents() == 0);
    rig.page().getActions().report ({}); // an empty error says nothing
    CHECK (mcm->getNumModalComponents() == 0);
}

// -------------------------------------------------------------------------------------------------
// The Current program line while the session's bank is pending
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Current program line: a session's bank that is still pending reads as that bank (the line of a linked program)", "[ui][save][browser][pending]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& pm = rig.pm();
    rig.makeUserBank ("Mine", "Mine.vsbank");
    REQUIRE (pm.selectProgram (5));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (pm.bankStatus() == presets::BankStatus::Pending);
    rig.tick();
    CHECK (rig.page().currentLineText() == "Current program: A6 \"" + pm.currentName() + "\" of \"Mine\".");
    CHECK (rig.page().bankButtonText() == "Mine (loading)");
    // Found: the same line, now a loaded bank.
    for (int i = 0; i < 5 && pm.bankStatus() == presets::BankStatus::Pending; ++i)
        pm.pollRequests();
    rig.tick();
    CHECK (pm.bankStatus() == presets::BankStatus::User);
    CHECK (rig.page().currentLineText() == "Current program: A6 \"" + pm.currentName() + "\" of \"Mine\".");
}

TEST_CASE ("R25: Discard answered after a host restored another program on its own thread (no change message yet) discards nothing", "[ui][save][discard][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.page().getActions());
    heard.discardAnswer.reset();
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (4));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    rig.set ("lower.vcf.cutoff", 0.37f);
    rig.page().getInitButton().onClick();
    REQUIRE (heard.pendingQuestions.size() == 1);
    const auto epoch = pm.programEpoch();
    std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
    host.join();
    REQUIRE (pm.programEpoch() != epoch); // no message-thread turn has run: the question is still open
    const auto name = pm.currentName();
    heard.pendingQuestions[0] (true);
    CHECK (name != "Init");
    CHECK (pm.currentName() == name); // not turned into "Init"
}

// -------------------------------------------------------------------------------------------------
// After the second review (docs/ui/save-design.md, "Added on 2026-12-08"): R25 and R26 made exact, message labels,
// a bank load after the program changed, errors, the place rows
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Message labels: SAVED only before a confirmation, NOT SAVED before the nothing-was-saved texts, NOTE before the others", "[ui][save][labels]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig; // the editor's own handlers: what the help row shows
    auto& pm = rig.pm();
    auto& line = rig.frame().getHelpLine();
    auto& actions = rig.bar().getActions();
    std::vector<std::function<void (int)>> menus;
    actions.setMenuRunner ([&menus] (juce::PopupMenu, juce::Component&, std::function<void (int)> done) { menus.push_back (std::move (done)); });
    juce::File answer;
    std::vector<std::function<void (const juce::File&)>> pending;
    actions.setFileSource ([&] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) {
        if (answer != juce::File())
            done (answer);
        else
            pending.push_back (std::move (done));
    });
    actions.setDiscardAsker ([] (const juce::String&, std::function<void (bool)> now) { now (true); });
    const auto file = rig.makeUserBank();
    REQUIRE (pm.selectProgram (3));

    SECTION ("a confirmation: SAVED")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.save (rig.bar().getSaveButton());
        CHECK (line.getText().startsWith ("Saved \""));
        CHECK (line.getLabel() == "SAVED");
    }
    SECTION ("the program changed while the window was open: NOT SAVED")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        rig.openWindow();
        REQUIRE (pm.selectProgram (7));
        CHECK (line.getText() == m::kProgramChanged);
        CHECK (line.getLabel() == "NOT SAVED");
    }
    SECTION ("the bank changed while the More... menu was open: NOT SAVED, in the help row (not an error window)")
    {
        const auto generation = pm.bankGeneration();
        REQUIRE (pm.renameProgram (20, "Elsewhere").isEmpty());
        actions.handleMoreChoice (presets::PresetActions::kSaveBank, generation);
        CHECK (line.getText() == m::kBankChanged);
        CHECK (line.getLabel() == "NOT SAVED");
        CHECK (juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0);
    }
    SECTION ("the bank file changed while its slot menu was open: NOT SAVED")
    {
        pm.setBank ({}, juce::File());
        rig.set ("lower.vcf.cutoff", 0.3f);
        answer = file;
        actions.saveIntoBankFile ("Mine");
        REQUIRE (menus.size() == 1);
        {
            PresetRig other;
            REQUIRE (other.presets().loadBankFile (file).isEmpty());
            REQUIRE (other.presets().storeInBank (5, "Someone Else").isEmpty());
        }
        menus[0] (5 + 1);
        CHECK (line.getText() == m::kBankFileChanged);
        CHECK (line.getLabel() == "NOT SAVED");
    }
    SECTION ("the warning of R19: NOTE")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        answer = rig.temp.dir.getChildFile ("Elsewhere").getChildFile ("Out.vsbank");
        actions.saveIntoNewBank ("Out");
        CHECK (line.getLabel() == "SAVED");
        messageTimeUp (rig.frame());
        CHECK (line.getText() == juce::String (m::kOutsideBanks));
        CHECK (line.getLabel() == "NOTE");
    }
    SECTION ("a bank file dialog that returns after the program changed: nothing is loaded, NOTE")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.loadBankFile();
        REQUIRE (pending.size() == 1);
        REQUIRE (pm.selectProgram (8));
        const auto generation = pm.bankGeneration();
        pending[0] (rig.banks().getChildFile ("mine.vsbank"));
        CHECK (pm.bankGeneration() == generation); // nothing loaded
        CHECK (pm.currentIndex() == 8);
        CHECK (line.getText() == m::kNoBankLoaded);
        CHECK (line.getLabel() == "NOTE");
    }
}

TEST_CASE ("R25 made exact: a restore between the window's check and the manager's capture stores nothing; no window opens again", "[ui][save][stale][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.11f);
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.77f);
    const auto before = readText (file);

    // The host restores on its own thread after every check of the editor, right before the manager captures the sound.
    bool fired = false;
    pm.setBeforeCaptureHookForTest ([&] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
    });
    auto& w = rig.openWindow();
    w.setNameText ("Typed Name");
    w.commit();
    pm.setBeforeCaptureHookForTest ({});
    REQUIRE (fired);
    CHECK (readText (file) == before);            // nothing written
    CHECK_FALSE (pm.userBankFile().exists());
    CHECK (heard.errors.isEmpty());               // not an error: R25's message
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0] == m::kProgramChanged);
    CHECK (heard.kinds[0] == m::MessageKind::NotSaved);
    CHECK_FALSE (rig.frame().isDialogOpen());     // and no window for the restored program
}

TEST_CASE ("R25 made exact: a window opened again belongs to the program and the question of the first one", "[ui][save][errors][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    auto& actions = rig.bar().getActions();
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.3f);
    actions.saveAs (rig.bar().getSaveButton()); // the opener the window opens again at
    rig.frame().closeDialog();
    presets::PresetActions::SaveChoices choices;
    choices = vs::tsupport::saveChoicesFor (m::SaveAsk::OtherVersion, pm);
    choices.replace = true;
    choices.name = "Typed";

    SECTION ("the program was replaced: no window, R25's message")
    {
        choices.epoch = pm.programEpoch();
        REQUIRE (pm.selectProgram (4));
        heard.messages.clear();
        heard.kinds.clear();
        actions.reopenSaveWindow (choices);
        CHECK_FALSE (rig.frame().isDialogOpen());
        REQUIRE (heard.messages.size() == 1);
        CHECK (heard.messages[0] == m::kProgramChanged);
        CHECK (heard.kinds[0] == m::MessageKind::NotSaved);
    }
    SECTION ("the same program: the window opens with the choices and the epoch of the first window")
    {
        const auto epoch = pm.programEpoch();
        choices.epoch = epoch;
        actions.reopenSaveWindow (choices);
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        CHECK (w->openedForEpoch() == epoch);
        CHECK (w->ask() == m::SaveAsk::OtherVersion);
        CHECK (w->question().slot == 10);
        CHECK (w->replaces());
        CHECK (w->nameText() == "Typed");
        CHECK (w->targetText() == "User B3 holds \"Old Pad\" now."); // the program the question was about, not read again
        w->cancel();
    }
    SECTION ("the slot does not hold the program of the question: Replace writes nothing and asks about what is there")
    {
        choices.question.slot = 3;
        choices.question.place = { "A4", false, "Mine" };
        const auto before = readText (file);
        actions.reopenSaveWindow (choices);
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        w->commit();
        CHECK (readText (file) == before);
        CHECK (heard.errors.isEmpty());
        CHECK_FALSE (heard.messages.joinIntoString (" ").contains ("Saved"));
        w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        CHECK_FALSE (w->replaces());
        CHECK (w->nameText() == "Typed");
        w->cancel();
    }
}

TEST_CASE ("R26 made exact: the editor measures a confirmation and shortens its names, then drops the folder, until it fits", "[ui][save][layout][confirm]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig; // the editor's own handlers
    auto& pm = rig.pm();
    auto& frame = rig.frame();
    auto& line = frame.getHelpLine();
    auto* theme = dynamic_cast<ui::Theme*> (&rig.editor->getLookAndFeel());
    REQUIRE (theme != nullptr);
    const ui::PaintFonts fonts (*theme);
    const auto row = [&] { return static_cast<float> (line.getWidth()) - 2.0f * 12.0f - 52.0f; }; // HelpLine: gutters, the label SAVED
    const auto width = [&] { return ui::PreparedText::widthOf (line.getText(), fonts.text); };
    const juce::String wide (std::string (24, 'W').c_str());
    rig.makeUserBank (wide, "wide.vsbank");
    REQUIRE (pm.storeInBank (6, wide).isEmpty());
    REQUIRE (pm.selectProgram (3));
    REQUIRE (pm.storeInBank (3, wide).isEmpty());
    auto& actions = rig.bar().getActions();
    actions.setFileSource ([&] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
        done (rig.temp.dir.getChildFile (juce::String (std::string (40, 'W').c_str())).getChildFile (wide + r.extension));
    });

    const auto ws = wide.toStdString();
    const auto folder = std::string (40, 'W') + " folder";
    SECTION ("over another version in a bank file: three wide names fit as they are")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        {
            PresetRig other;
            REQUIRE (other.presets().loadBankFile (pm.bankFile()).isEmpty());
            REQUIRE (other.presets().selectProgram (3));
            other.set ("lower.vcf.cutoff", 0.8f);
            REQUIRE (other.presets().storeInBank (3, wide).isEmpty());
        }
        actions.save (rig.bar().getSaveButton());
        auto* w = dynamic_cast<ui::SaveWindow*> (frame.getDialog());
        REQUIRE (w != nullptr);
        w->chooseReplace (true);
        w->commit();
        INFO (line.getText() << "\n  width " << width() << " px, row " << row() << " px");
        CHECK (line.getLabel() == "SAVED");
        CHECK (width() <= row());
        CHECK (line.getText() == juce::String (m::savedReplacing (ws, { "A4", false, ws }, ws).c_str())); // nothing shortened that fits
    }
    SECTION ("a new bank outside Banks, made from a bank file: four wide names and a wide folder")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.saveIntoNewBank (wide);
        INFO (line.getText() << "\n  width " << width() << " px, row " << row() << " px");
        CHECK (line.getLabel() == "SAVED");
        CHECK (width() <= row());
        CHECK (line.getText().endsWith ("\" is unchanged."));
        CHECK (line.getText().contains ("..."));
        // Without the measurement the sentence would not fit: the test can fail.
        const auto whole = m::savedIntoNewBank (ws, "A1", ws, folder, ws);
        CHECK (ui::PreparedText::widthOf (juce::String (whole.c_str()), fonts.text) > row());
    }
    SECTION ("a bank copy, changed, in a folder with a wide name: the end of the sentence stays")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.saveBankCopy();
        INFO (line.getText() << "\n  width " << width() << " px, row " << row() << " px");
        CHECK (line.getLabel() == "SAVED");
        CHECK (width() <= row());
        CHECK (line.getText().endsWith ("\" are not in it."));
        CHECK (line.getText().contains ("..."));
        const auto whole = m::savedBankFile (ws, 64, ws + ".vsbank", std::string (40, 'W'), ws);
        CHECK (ui::PreparedText::widthOf (juce::String (whole.c_str()), fonts.text) > row());
    }
    SECTION ("a narrower help row: the names at their shortest with the folder are too wide, so the folder is dropped")
    {
        // The row is made as wide as halfway between the sentence at the names' floor with its folder and without it:
        // only dropping the folder makes it fit, and the names stay at the floor.
        const auto withFolder = juce::String (m::savedIntoNewBank (ws, "A1", ws, folder, ws, m::kFitNameFloor, true).c_str());
        const auto without = juce::String (m::savedIntoNewBank (ws, "A1", ws, folder, ws, m::kFitNameFloor, false).c_str());
        const float wideW = ui::PreparedText::widthOf (withFolder, fonts.text), narrowW = ui::PreparedText::widthOf (without, fonts.text);
        REQUIRE (narrowW < wideW);
        const float around = static_cast<float> (line.getWidth()) - line.messageTextWidth ("SAVED"); // gutters and label
        line.setSize (static_cast<int> (std::ceil ((wideW + narrowW) / 2.0f + around)), line.getHeight());
        REQUIRE_FALSE (frame.messageFits (withFolder, m::MessageKind::Saved));
        REQUIRE (frame.messageFits (without, m::MessageKind::Saved));
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.saveIntoNewBank (wide);
        INFO (line.getText());
        CHECK (line.getLabel() == "SAVED");
        CHECK (line.getText() == without);   // the floor's names, no folder
        CHECK_FALSE (line.getText().contains (" folder)"));
        CHECK (line.getText().endsWith ("\" is unchanged."));
    }
}

TEST_CASE ("R27: the folder a save suggests is made when its dialog opens, also when the user then picks a file elsewhere", "[ui][save][folders]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    auto& actions = rig.page().getActions();
    heard.install (actions);
    auto& pm = rig.pm();
    const auto elsewhere = rig.temp.dir.getChildFile ("Elsewhere");
    REQUIRE (elsewhere.createDirectory());
    std::vector<bool> folderAtDialog;
    std::vector<juce::String> folderNames;
    actions.setFileSource ([&] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
        folderAtDialog.push_back (r.folder.isDirectory());
        folderNames.push_back (r.folder.getFileName());
        done (elsewhere.getChildFile (r.suggestedName + r.extension)); // the user goes to another folder
    });
    rig.set ("lower.vcf.cutoff", 0.3f);
    actions.saveProgramFile ("Prog");
    rig.set ("lower.vcf.cutoff", 0.31f);
    actions.saveToneFile (1, "Tone");
    rig.set ("lower.vcf.cutoff", 0.32f);
    actions.saveBankCopy();
    rig.set ("lower.vcf.cutoff", 0.33f);
    actions.saveIntoNewBank ("New");
    INFO ("errors: " << heard.errors.joinIntoString (" | "));
    CHECK (heard.errors.isEmpty());
    REQUIRE (folderAtDialog.size() == 4);
    CHECK (folderNames == std::vector<juce::String> { "Programs", "Tones", "Banks", "Banks" });
    for (size_t i = 0; i < folderAtDialog.size(); ++i)
    {
        INFO (folderNames[i]);
        CHECK (folderAtDialog[i]);
    }
    CHECK (pm.getLocations().programs().isDirectory());
    CHECK (pm.getLocations().tones().isDirectory());
    CHECK (pm.getLocations().banks().isDirectory());
    CHECK (elsewhere.getChildFile ("Prog.vsprog").existsAsFile());
}

TEST_CASE ("R27: the first bank of an empty user area lands in Banks: SAVED and no warning behind it (the editor's own help row)", "[ui][save][folders]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig; // the editor's own handlers
    auto& frame = rig.frame();
    auto& line = frame.getHelpLine();
    REQUIRE (rig.temp.dir.findChildFiles (juce::File::findFilesAndDirectories, false).isEmpty());
    auto& actions = rig.page().getActions();
    actions.setFileSource ([] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
        done (r.folder.getChildFile (r.suggestedName + r.extension)); // the suggested place, as the dialog offers it
    });
    rig.set ("lower.vcf.cutoff", 0.3f);
    actions.saveIntoNewBank ("First");
    CHECK (rig.banks().getChildFile ("My bank.vsbank").existsAsFile());
    CHECK (line.getLabel() == "SAVED");
    CHECK (line.getText().contains ("(Banks folder)"));
    CHECK (frame.queuedMessageCount() == 0);
    messageTimeUp (frame);
    CHECK_FALSE (frame.isShowingMessage()); // no warning followed
}

TEST_CASE ("R26: shortening never splits a character: multi-byte names, accents and the confirmations", "[ui][save][texts]")
{
    const auto valid = [] (const std::string& t) { return juce::CharPointer_UTF8::isValidString (t.c_str(), static_cast<int> (t.size())); };
    const auto chars = [] (const std::string& t) { return juce::String::fromUTF8 (t.c_str()).length(); };
    std::string umlauts, kanji, emoji, accented;
    for (int i = 0; i < 30; ++i)
    {
        umlauts += "\xc3\xa4";         // two bytes
        kanji += "\xe6\xbc\xa2";       // three bytes
        emoji += "\xf0\x9f\x8e\xb9";   // four bytes
        accented += "e\xcc\x81";       // a letter and a combining accent (U+0301): one character to the eye
    }
    for (const auto* name : { &umlauts, &kanji, &emoji })
    {
        const auto cut = m::shortName (*name);
        CHECK (valid (cut));
        CHECK (chars (cut) == 24);
        CHECK (cut.find ("...") != std::string::npos);
        CHECK (valid (m::shortName (*name, 10)));
        CHECK (chars (m::shortName (*name, 10)) == 10);
        const auto file = m::shortFile (*name + ".vsbank");
        CHECK (valid (file));
        CHECK (file.size() > 7);
        CHECK (file.substr (file.size() - 7) == ".vsbank");
        CHECK (valid (m::shortFolder (*name + " folder")));
    }
    // An accent stays with its letter: no piece starts with a combining mark, and the pieces count letters, not marks.
    const auto cut = m::shortName (accented);
    CHECK (valid (cut));
    const auto dots = cut.find ("...");
    REQUIRE (dots != std::string::npos);
    CHECK (cut.substr (dots + 3, 1) == "e");                // the end piece starts with the letter
    CHECK (cut.substr (dots - 2, 2) == "\xcc\x81");          // the front piece ends with the letter's accent
    CHECK (chars (cut) == 22 + 3 + 20); // 11 letters with their accents (22 code points), "...", 10 letters with theirs (20)
    CHECK (m::shortName (accented.substr (0, 24 * 3)) == accented.substr (0, 24 * 3)); // 24 accented letters are the limit, not over it
    // The confirmations: every name shortened, the text valid UTF-8, at any limit fitMessage tries.
    for (size_t limit = m::kMinShownName; limit <= m::kMaxShownName; ++limit)
        for (const auto* name : { &umlauts, &kanji, &emoji, &accented })
        {
            CHECK (valid (m::savedReplacing (*name, { "A1", false, *name }, *name, limit)));
            CHECK (valid (m::savedBankFile (*name, 64, *name + ".vsbank", *name, *name, limit, true)));
            CHECK (valid (m::savedIntoNewBank (*name, "A1", *name, *name + " folder", *name, limit, false)));
        }
}

TEST_CASE ("Save window: the choice of a bank file shortens a long bank name in the middle; its screen reader name keeps it whole", "[ui][save][window][layout]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto* theme = dynamic_cast<ui::Theme*> (&rig.editor->getLookAndFeel());
    REQUIRE (theme != nullptr);
    const ui::PaintFonts fonts (*theme);
    const std::string longName ("A bank with a rather long name for the note");
    for (const auto& name : { longName, std::string ("Short"), std::string (60, 'W') })
    {
        auto choices = vs::tsupport::saveChoicesFor (m::SaveAsk::OtherVersion, rig.pm());
        choices.question.place = { "B3", false, name };
        choices.question.held->meta.name = juce::String (std::string (60, 'W'));
        rig.bar().getActions().reopenSaveWindow (choices);
        auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (w != nullptr);
        auto& radio = w->getReplaceButton();
        INFO (radio.getButtonText() << " | " << w->targetText());
        CHECK (radio.getButtonText() == juce::String (m::replaceTheOne ({ "B3", false, name }))); // it fits at 24 characters
        CHECK (ui::PreparedText::widthOf (radio.getButtonText(), fonts.textBold) <= static_cast<float> (radio.getWidth() - 26)); // the label's room
        CHECK (radio.getTitle() == "Replace the one in B3 of \"" + juce::String (name) + "\"");
        // The question above it: shortened until it fits, to its end.
        CHECK (ui::PreparedText::widthOf (w->targetText(), fonts.text) <= static_cast<float> (ui::SaveWindow::kWidth - 40));
        CHECK (w->targetText().endsWith ("\" now."));
        w->cancel();
    }
}

TEST_CASE ("R25 against R29: a session restored while the file is written: the error says it was written, no window opens again, and nothing claims it was not saved", "[ui][save][errors][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.77f);
    bool fired = false;
    pm.setAfterWriteHookForTest ([&] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
    });
    auto& w = rig.openWindow();
    w.commit();
    pm.setAfterWriteHookForTest ({});
    REQUIRE (fired);
    REQUIRE (heard.errors.size() == 1);
    CHECK (presets::PresetManager::isRestoredMeanwhile (heard.errors[0]));
    CHECK (std::abs (storedCutoff (pm.userBankFile(), 0) - 0.77f) < 0.01f); // it was written, with the sound it was saved for
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK_FALSE (heard.messages.contains (m::kProgramChanged)); // "nothing was saved" would not be true
}

// -------------------------------------------------------------------------------------------------
// After the third review (docs/ui/save-design.md, "Added on 2026-12-08 after the third review")
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Save in place reads its program first: a host restore during the click is R25's message, never a factory error", "[ui][save][stale][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    auto& actions = rig.bar().getActions();
    heard.install (actions);
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.11f);
    juce::MemoryBlock session; // the same bank, program 2 (a restore leaves the bank pending until it is found)
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.77f);
    const auto before = readText (file);
    bool fired = false;
    const auto restoreOnce = [&] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
    };

    SECTION ("right after the click read its program: before Save decides whether it saves in place")
    {
        actions.setAfterClickReadHookForTest (restoreOnce);
        actions.save (rig.bar().getSaveButton());
        actions.setAfterClickReadHookForTest ({});
    }
    SECTION ("right after the manager captured the sound: before it looks at the bank")
    {
        pm.setAfterCaptureHookForTest (restoreOnce);
        actions.save (rig.bar().getSaveButton());
        pm.setAfterCaptureHookForTest ({});
    }
    REQUIRE (fired);
    INFO ("errors: " << heard.errors.joinIntoString (" | ") << "\nmessages: " << heard.messages.joinIntoString (" | "));
    CHECK (heard.errors.isEmpty()); // no factory error, no other error
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0] == m::kProgramChanged);
    CHECK (heard.kinds[0] == m::MessageKind::NotSaved);
    CHECK_FALSE (rig.frame().isDialogOpen()); // no Save window for the restored program either
    CHECK (readText (file) == before);       // nothing written
}

TEST_CASE ("R25 made exact: every file save, also from the Save window, names the program it expects; a restore right before the capture writes nothing", "[ui][save][stale][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    auto& pm = rig.pm();
    const auto ext = pm.getSchema().instrument();
    const auto otherBank = rig.makeUserBank ("Other", "other.vsbank");
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.77f);
    const auto mineBefore = readText (file);
    const auto otherBefore = readText (otherBank);

    using A = presets::PresetActions;
    const int choice = GENERATE (A::kSaveProgram, A::kSaveTone, A::kIntoNewBank, A::kIntoBankFile);
    juce::File target;
    if (choice == A::kSaveProgram)
        target = rig.temp.dir.getChildFile ("Typed" + ext.programExtension);
    else if (choice == A::kSaveTone)
        target = rig.temp.dir.getChildFile ("Typed" + ext.toneExtension);
    else
        target = choice == A::kIntoNewBank ? rig.banks().getChildFile ("new" + ext.bankExtension) : otherBank;
    INFO ("choice " << choice << ", file " << target.getFullPathName());
    heard.answer = target;
    bool fired = false;
    pm.setBeforeCaptureHookForTest ([&] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
    });
    if (choice == A::kSaveProgram || choice == A::kSaveTone)
        rig.openWindow().saveToFile (choice); // every check of the editor passes: nothing has changed yet
    else
        rig.bar().getActions().handleMoreChoice (choice);
    if (choice == A::kIntoBankFile)
    {
        REQUIRE (heard.menus.size() == 1);
        heard.menus[0] (7 + 1); // slot A8 of the other bank
    }
    pm.setBeforeCaptureHookForTest ({});
    REQUIRE (fired); // the restore came between the editor's checks and the manager's capture
    CHECK (heard.errors.isEmpty());
    REQUIRE (heard.messages.size() == 1);
    CHECK (heard.messages[0] == m::kProgramChanged);
    CHECK (heard.kinds[0] == m::MessageKind::NotSaved);
    CHECK_FALSE (rig.frame().isDialogOpen());
    if (choice == A::kIntoBankFile)
        CHECK (readText (otherBank) == otherBefore);
    else
        CHECK_FALSE (target.existsAsFile()); // nothing written
    CHECK (readText (file) == mineBefore);
}

TEST_CASE ("NOT SAVED stays its whole time: a hover does not end it, the hovered control's help follows; it is announced", "[ui][save][labels][a11y]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    auto& frame = rig.frame();
    auto& line = frame.getHelpLine();
    juce::StringArray announced;
    frame.setAnnouncer ([&announced] (const juce::String& t) { announced.add (t); });

    SECTION ("hovering two controls leaves it and does not restart its time; then the help of the control hovered last")
    {
        frame.showMessage (m::kProgramChanged, 8000, m::MessageKind::NotSaved);
        frame.hoverHelp (&rig.page().getSaveButton());
        CHECK (line.isMessage());
        CHECK (line.getLabel() == "NOT SAVED");
        CHECK (line.getText() == m::kProgramChanged);
        CHECK (frame.messageMilliseconds() == 8000);
        frame.hoverHelp (&rig.page().getInitButton()); // another control, the last one hovered
        CHECK (line.getText() == m::kProgramChanged);
        messageTimeUp (frame);
        CHECK_FALSE (line.isMessage());
        CHECK (line.getText().startsWith ("New blank program: ")); // the help of the control under the pointer
    }
    SECTION ("a warning queued behind it follows it, also after a hover")
    {
        frame.showMessage (m::kProgramChanged, 8000, m::MessageKind::NotSaved);
        frame.queueMessage ("The warning.", 6000, m::MessageKind::Note);
        frame.hoverHelp (&rig.page().getSaveButton());
        CHECK (line.getText() == m::kProgramChanged);
        CHECK (frame.queuedMessageCount() == 1);
        messageTimeUp (frame);
        CHECK (line.getText() == "The warning.");
        CHECK (frame.messageMilliseconds() == 6000);
    }
    SECTION ("NOT SAVED behind a confirmation: each stays its time and is announced when it appears")
    {
        frame.showMessage ("Saved it.", 8000, m::MessageKind::Saved);
        frame.queueMessage (m::kBankChanged, 8000, m::MessageKind::NotSaved);
        CHECK (announced == juce::StringArray { "Saved it." }); // queued: not shown yet, not announced yet
        frame.hoverHelp (&rig.page().getSaveButton());
        CHECK (line.getText() == "Saved it.");
        messageTimeUp (frame);
        CHECK (line.getText() == m::kBankChanged);
        frame.hoverHelp (&rig.page().getInitButton());
        CHECK (line.getText() == m::kBankChanged);
        CHECK (announced == juce::StringArray { "Saved it.", "NOT SAVED: " + juce::String (m::kBankChanged) });
    }
    SECTION ("a NOTE is still ended by a hover and is not announced")
    {
        frame.showMessage ("A note.", 8000, m::MessageKind::Note);
        frame.hoverHelp (&rig.page().getInitButton());
        CHECK_FALSE (line.isMessage());
        CHECK (announced.isEmpty());
    }
    SECTION ("announced when it appears, through the editor's own wiring")
    {
        auto& actions = rig.bar().getActions();
        presets::PresetActions::SaveChoices choices;
        choices.epoch = rig.pm().programEpoch();
        REQUIRE (rig.pm().selectProgram (4)); // the program changed: R25's message instead of a window
        actions.reopenSaveWindow (choices);
        CHECK (line.getLabel() == "NOT SAVED");
        REQUIRE (announced.size() == 1);
        CHECK (announced[0] == "NOT SAVED: " + juce::String (m::kProgramChanged));
    }
}

TEST_CASE ("R25: a Save window the frame closed (no commit, no cancel) says nothing when the program changes later", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ReviewRig rig;
    Heard heard;
    heard.install (rig.bar().getActions());
    REQUIRE (rig.pm().selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.3f);
    rig.openWindow();
    rig.frame().closeDialog(); // kept alive by the frame until the next dialog opens
    REQUIRE (rig.pm().selectProgram (4));
    CHECK (heard.messages.isEmpty()); // no "The program changed; nothing was saved." for a window that is gone
    CHECK_FALSE (rig.frame().getHelpLine().isMessage());
}
