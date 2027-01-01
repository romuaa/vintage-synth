// Second independent review of B-2 step 2 (the editor's save flow): the rules R25 to R30 of docs/ui/save-design.md,
// checked from the note and the code, not from the author's tests. Cases marked EXPECTED TO FAIL describe a finding.

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "../support/FailingSave.h"
#include "common/ui/PaintFonts.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <atomic>
#include <thread>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;
namespace m = vs::ui::model;

namespace
{
constexpr int kBrowserPage = 6;

struct Said
{
    juce::StringArray messages, errors;
    juce::File answer;
    std::vector<std::function<void (const juce::File&)>> pendingFiles;
    void install (presets::PresetActions& a)
    {
        a.setMessageHandler ([this] (const juce::String& t) { messages.add (t); });
        a.setWarningHandler ([this] (const juce::String& t) { messages.add (t); });
        a.setErrorHandler ([this] (const juce::String& e) { errors.add (e); });
        a.setDiscardAsker ([] (const juce::String&, std::function<void (bool)> now) { now (true); });
        a.setFileSource ([this] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) {
            if (answer != juce::File())
                done (answer);
            else
                pendingFiles.push_back (std::move (done));
        });
    }
};

struct Rig2 : EditorRig
{
    TempDir temp;
    Rig2()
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
    juce::File makeUserBank (const juce::String& name, const juce::String& fileName)
    {
        const auto file = banks().getChildFile (fileName);
        REQUIRE (vs::tsupport::adoptAsUserBank (pm(), file, name).isEmpty());
        REQUIRE (pm().selectProgram (0));
        return file;
    }
    ui::SaveWindow* window() { return dynamic_cast<ui::SaveWindow*> (frame().getDialog()); }
    ui::SaveWindow& openWindow()
    {
        bar().getActions().saveAs (bar().getSaveButton());
        auto* w = window();
        REQUIRE (w != nullptr);
        return *w;
    }
};

struct Flush : juce::ModalComponentManager
{
    static void run()
    {
        // No cast: the singleton is a ModalComponentManager, not this type (a downcast to it is undefined behaviour,
        // rejected by UBSan's vptr check). &Flush::handleAsyncUpdate names the protected member through this class, which
        // the language allows here; its type is void (ModalComponentManager::*)(), called on the real object.
        auto* manager = juce::ModalComponentManager::getInstance();
        (manager->*(&Flush::handleAsyncUpdate))();
    }
};

void dismissAllModals()
{
    auto* mcm = juce::ModalComponentManager::getInstance();
    while (mcm->getNumModalComponents() > 0)
    {
        mcm->getModalComponent (0)->exitModalState (0);
        Flush::run();
    }
}

float cutoffInSlot (const juce::File& bankFile, int slot)
{
    PresetRig other;
    REQUIRE (other.presets().loadBankFile (bankFile).isEmpty());
    REQUIRE (other.presets().selectProgram (slot));
    return other.get ("lower.vcf.cutoff");
}

float cutoffInProgramFile (const juce::File& f)
{
    PresetRig other;
    REQUIRE (other.presets().loadProgramFile (f).isEmpty());
    return other.get ("lower.vcf.cutoff");
}

bool near (float a, float b, float tol = 0.01f) { return std::abs (a - b) < tol; }
} // namespace

// -------------------------------------------------------------------------------------------------
// R25: the events the author's tests do not cover
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review 2, R25: a program file, a bank file and a MIDI program change close the window; a tone file does not", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    Said said;
    said.install (rig.bar().getActions());
    auto& pm = rig.pm();

    // The files to load, made before the program under test is chosen.
    rig.set ("lower.vcf.cutoff", 0.66f);
    const auto tone = pm.getLocations().tones().getChildFile ("T.vstone");
    REQUIRE (tone.getParentDirectory().createDirectory());
    REQUIRE (pm.saveToneFile (tone, 0, "T").isEmpty());
    const auto prog = pm.getLocations().programs().getChildFile ("P.vsprog");
    REQUIRE (prog.getParentDirectory().createDirectory());
    REQUIRE (pm.saveProgramFile (prog, "P").isEmpty());
    const auto other = rig.makeUserBank ("Other", "other.vsbank");
    const auto mine = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.21f);

    SECTION ("a program file")
    {
        rig.openWindow();
        REQUIRE (pm.loadProgramFile (prog).isEmpty());
        rig.tick();
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (said.messages.contains (m::kProgramChanged));
    }
    SECTION ("a bank file")
    {
        rig.openWindow();
        REQUIRE (pm.loadBankFile (other).isEmpty());
        rig.tick();
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (said.messages.contains (m::kProgramChanged));
    }
    SECTION ("a MIDI program change (requested off the message thread, applied by pollRequests)")
    {
        rig.openWindow();
        std::thread audio ([&] { pm.requestProgram (7); });
        audio.join();
        pm.pollRequests();
        rig.tick();
        REQUIRE (pm.currentIndex() == 7);
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (said.messages.contains (m::kProgramChanged));
    }
    SECTION ("a tone file is an edit (R4): the window stays and Save stores the sound with the tone")
    {
        auto& w = rig.openWindow();
        REQUIRE (pm.loadToneFile (tone, 0).isEmpty());
        rig.tick();
        REQUIRE (rig.frame().isDialogOpen());
        w.commit();
        CHECK (said.errors.isEmpty());
        CHECK (near (cutoffInSlot (mine, 5), 0.66f));
    }
}

TEST_CASE ("Review 2, R25 in state (d): the window reopened after a failed save (R29) closes when the program is replaced", "[ui][save][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    Said said;
    said.install (rig.bar().getActions());
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.2f);
    vs::tsupport::ReadOnlyFileScope readOnly (file);
    REQUIRE (readOnly.stopsWrites());
    auto& w = rig.openWindow();
    w.chooseSlot (9);
    w.setNameText ("Typed Name");
    w.commit();
    readOnly.release();
    REQUIRE (said.errors.size() == 1);
    auto* again = rig.window();
    REQUIRE (again != nullptr);
    // Nothing commits again by itself: no error, reopen, error loop.
    rig.tick();
    rig.tick();
    CHECK (said.errors.size() == 1);
    // The host changes the program: the reopened window is a window like any other (R25).
    rig.proc.setCurrentProgram (7);
    rig.tick();
    CHECK_FALSE (rig.frame().isDialogOpen());
    CHECK (said.messages.contains (m::kProgramChanged));
    CHECK_FALSE (near (cutoffInSlot (file, 9), 0.2f, 1.0e-4f));
}

TEST_CASE ("Review 2, R25 against R29: a session restored while the file is written does not reopen the window for the new program", "[ui][save][stale]")
{
    // EXPECTED TO FAIL on ca4a15a: storeInBank's "restored meanwhile" error goes through PresetActions::failed, whose
    // onFailed reopens the Save window. The new window takes the epoch of the restored program, so its Save then stores
    // the restored session's sound into the slot under the name typed for the old program: R25 is bypassed.
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    Said said;
    said.install (rig.bar().getActions());
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.11f); // the session's sound
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.77f); // the sound being saved

    bool fired = false;
    pm.setAfterWriteHookForTest ([&] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
    });
    auto& w = rig.openWindow();
    w.chooseSlot (9);
    w.setNameText ("Typed Name");
    w.commit();
    pm.setAfterWriteHookForTest ({});
    REQUIRE (fired);
    CHECK (said.errors.size() == 1);
    CHECK (near (cutoffInSlot (file, 9), 0.77f)); // the file holds the sound of the old program, as the error says
    auto* again = rig.window();
    CHECK (again == nullptr); // the program the window was opened for is gone
    if (again != nullptr)
    {
        INFO ("reopened: place " << (again->place().has_value() ? static_cast<int> (*again->place()) : -1) << ", slot " << again->slot() << ", name "
                                  << again->nameText());
        // What the user then gets by pressing Save in the reopened window.
        for (int i = 0; i < 5 && pm.bankStatus() == presets::BankStatus::Pending; ++i)
            pm.pollRequests();
        rig.tick();
        if ((again = rig.window()) != nullptr)
        {
            // The slot of the window was not kept when "your bank" is not offered (place 1 = BankFile, 2 = NewBank).
            CHECK (again->place() == m::SavePlace::YourBank);
            const auto reopenedTarget = rig.banks().getChildFile ("Reopened.vsbank");
            said.answer = reopenedTarget;
            again->commit();
            bool restoredSoundUnderOldName = near (cutoffInSlot (file, 9), 0.11f);
            if (reopenedTarget.existsAsFile())
                restoredSoundUnderOldName = restoredSoundUnderOldName || near (cutoffInSlot (reopenedTarget, 0), 0.11f);
            INFO ("errors: " << said.errors.joinIntoString (" | ") << "\nmessages: " << said.messages.joinIntoString (" | "));
            CHECK_FALSE (restoredSoundUnderOldName);
        }
    }
}

TEST_CASE ("Review 2, R25 probe: a host restore between the actions' epoch check and the manager's capture", "[.race]")
{
    // A probe, not a gate (it depends on scheduling): counts how often a program file is confirmed with the restored
    // session's sound under the old program's name. PresetActions::programReplaced reads the epoch on the message thread
    // before PresetManager::saveProgramFile takes `writer` for captureForSave; a restore that takes `writer` in between
    // is not seen by either check (restoresSeen is read after it).
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    Said said;
    auto& actions = rig.page().getActions();
    said.install (actions);
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.11f);
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);

    const auto dir = pm.getLocations().programs();
    REQUIRE (dir.createDirectory());
    int hits = 0, caught = 0, errors = 0, clean = 0;
    juce::Random random (12345);
    for (int i = 0; i < 1500; ++i)
    {
        REQUIRE (pm.selectProgram (5));
        rig.set ("lower.vcf.cutoff", 0.77f);
        said.messages.clear();
        said.errors.clear();
        said.answer = dir.getChildFile ("Race " + juce::String (i) + ".vsprog");
        presets::PresetActions::SaveGuard guard;
        guard.epoch = pm.programEpoch();
        std::atomic<bool> go { false };
        // The host thread restores as soon as it runs; the message thread starts its save after a random delay, so
        // that over the loop the restore lands before the check, between the check and the capture, and after it.
        const int spin = random.nextInt (400000);
        std::thread host ([&] {
            while (! go.load())
                ;
            rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
        });
        go = true;
        for (volatile int k = 0; k < spin;)
            k = k + 1; // a statement, not the for-increment: GCC 11 warns (-Wvolatile) about the latter
        actions.saveProgramFile ("Typed", guard);
        host.join();
        if (! said.errors.isEmpty())
        {
            if (errors++ == 0)
                WARN ("first error: " << said.errors[0]);
        }
        else if (said.messages.contains (m::kProgramChanged))
            ++caught;
        else if (said.answer.existsAsFile() && near (cutoffInProgramFile (said.answer), 0.11f))
            ++hits;
        else
            ++clean;
    }
    WARN ("restored sound confirmed under the old name: " << hits << ", program changed: " << caught << ", errors: " << errors
                                                           << ", saved before the restore: " << clean);
    CHECK (hits == 0);
}

// -------------------------------------------------------------------------------------------------
// The default error window
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review 2: the default error window does not outlive the editor nor block the next one", "[ui][save][default]")
{
    // EXPECTED TO FAIL on ca4a15a: PresetActions::report opens an AlertWindow that deletes itself when dismissed, and
    // nothing dismisses it when the editor closes (the question is dismissed in ~PresetActions). It stays modal, so the
    // editor opened next is blocked by it.
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    auto* mcm = juce::ModalComponentManager::getInstance();
    REQUIRE (mcm->getNumModalComponents() == 0);
    rig.page().getActions().report ("The file could not be written.");
    REQUIRE (mcm->getNumModalComponents() == 1);
    rig.editor.reset();
    Flush::run();
    CHECK (mcm->getNumModalComponents() == 0);
    rig.open();
    rig.show();
    CHECK_FALSE (rig.frame().isCurrentlyBlockedByAnotherModalComponent());
    CHECK_FALSE (rig.bar().getSaveButton().isCurrentlyBlockedByAnotherModalComponent());
    dismissAllModals();
}

// -------------------------------------------------------------------------------------------------
// R26
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review 2, R26: a newer save's confirmation is never followed by an older save's warning", "[ui][save][queue]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig; // the editor's own handlers
    auto& pm = rig.pm();
    auto& frame = rig.frame();
    auto& line = frame.getHelpLine();
    auto& actions = rig.bar().getActions();
    juce::File next;
    actions.setFileSource ([&] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { done (next); });
    actions.setDiscardAsker ([] (const juce::String&, std::function<void (bool)> now) { now (true); });

    next = rig.temp.dir.getChildFile ("Elsewhere").getChildFile ("Outside.vsbank");
    REQUIRE (next.getParentDirectory().createDirectory());
    actions.saveIntoNewBank ("First");
    REQUIRE (line.getText().startsWith ("Saved \""));
    REQUIRE (frame.queuedMessageCount() == 1); // R19's warning behind it
    // A second save at once, into the Banks folder: its confirmation, and nothing of the first after it.
    rig.set ("lower.vcf.cutoff", 0.3f);
    next = rig.banks().getChildFile ("Inside.vsbank");
    actions.saveIntoNewBank ("Second");
    CHECK (line.getText().contains ("\"Second\""));
    CHECK (frame.queuedMessageCount() == 0);
    // Hovering during the first, then the second message
    rig.set ("lower.vcf.cutoff", 0.4f);
    next = rig.temp.dir.getChildFile ("Elsewhere").getChildFile ("Outside2.vsbank");
    actions.saveIntoNewBank ("Third");
    REQUIRE (frame.queuedMessageCount() == 1);
    frame.hoverHelp (&rig.page().getSaveButton());
    CHECK (line.isMessage());
    CHECK (line.getText() == juce::String (m::kOutsideBanks));
    frame.hoverHelp (&rig.page().getInitButton());
    CHECK_FALSE (line.isMessage());
    CHECK (frame.queuedMessageCount() == 0);
    // The editor closes with a warning queued: nothing is left to run.
    rig.set ("lower.vcf.cutoff", 0.5f);
    next = rig.temp.dir.getChildFile ("Elsewhere").getChildFile ("Outside3.vsbank");
    actions.saveIntoNewBank ("Fourth");
    REQUIRE (frame.queuedMessageCount() == 1);
    rig.editor.reset();
    juce::Timer::callPendingTimersSynchronously();
    CHECK (pm.isFactoryBank() == false);
}

TEST_CASE ("Review 2 shots: the help line with R25's message and R19's warning", "[.uishots]")
{
    // The picture shows the label drawn before every message: NOT SAVED, NOTE, NOT SAVED ("Message labels").
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const auto dirName = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dirName.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File dir (dirName);
    REQUIRE (dir.createDirectory());
    Rig2 rig;
    auto& frame = rig.frame();
    auto& line = frame.getHelpLine();
    int n = 0;
    const std::vector<std::pair<juce::String, m::MessageKind>> shown { { m::kProgramChanged, m::MessageKind::NotSaved },
                                                                        { m::kOutsideBanks, m::MessageKind::Note },
                                                                        { m::kBankChanged, m::MessageKind::NotSaved } };
    for (const auto& [text, kind] : shown)
    {
        frame.showMessage (text, 8000, kind);
        const auto img = line.createComponentSnapshot (line.getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out (dir.getChildFile ("helpline-" + juce::String (++n) + ".png"));
        out.setPosition (0);
        out.truncate();
        REQUIRE (juce::PNGImageFormat().writeImageToStream (img, out));
    }
}

TEST_CASE ("Review 2, R26: the whole sentence fits at 100 % with wide 24-character names and a long folder name", "[ui][save][layout]")
{
    // Adapted to "R26, made exact" (docs/ui/save-design.md, 2026-12-08): a message is measured before it is shown and,
    // when wider than the help row, built again with shorter names, then without its folder part. So the text checked
    // is the one the editor shows (fitMessage with the frame's own measurement), not the sentence at 24 characters a
    // name; and the end of every sentence must still be there.
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    auto* theme = dynamic_cast<ui::Theme*> (&rig.editor->getLookAndFeel());
    REQUIRE (theme != nullptr);
    const ui::PaintFonts fonts (*theme);
    const float row = static_cast<float> (rig.frame().getHelpLine().getWidth()) - 2.0f * 12.0f - 52.0f;
    const auto fits = [&] (const std::string& t) { return rig.frame().messageFits (juce::String::fromUTF8 (t.c_str()), m::MessageKind::Saved); };
    // Names as users type them: capitals, and the widest letters. Longer ones are shortened to 24 by the model.
    for (const std::string& name : { std::string ("WARM BRASS ENSEMBLE MKII"), std::string ("MMMMMMMMMMMMMMMMMMMMMMMM"),
                                    std::string ("WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW") })
    {
        using Build = std::function<std::string (size_t, bool)>;
        struct Row
        {
            const char* label;
            Build build;
            std::string end; // the sentence's own end, never cut
        };
        const std::vector<Row> rows {
            { "into your bank, in place", [&] (size_t l, bool) { return m::savedInPlace (name, "H8", name, l); }, " into H8 of your bank \"" },
            { "into another slot", [&] (size_t l, bool) { return m::savedIntoYourBank (name, "H8", name, name, l); }, ". Current program: H8." },
            { "new bank outside Banks", [&] (size_t l, bool f) { return m::savedIntoNewBank (name, "H8", name, name + " folder", name, l, f); }, "\" is unchanged." },
            { "new bank from the factory bank", [&] (size_t l, bool f) { return m::savedIntoNewBank (name, "H8", name, "Banks folder", "", l, f); },
              "; the factory bank is unchanged." },
            { "bank file of yours", [&] (size_t l, bool f) { return m::savedIntoBankFile (name, "H8", name, name + ".vsbank", l, f); }, "The grid now shows \"" },
            { "program file elsewhere", [&] (size_t l, bool f) { return m::savedProgramFile (name, name + ".vsprog", name + " folder", l, f); },
              ". Current program: that file, in no slot." },
            { "tone file elsewhere", [&] (size_t l, bool f) { return m::savedToneFile ("Upper", name + " Upper.vstone", name + " folder", l, f); },
              ". Nothing else changed." },
            { "bank copy, changed, elsewhere", [&] (size_t l, bool f) { return m::savedBankCopy (name, name + ".vsbank", name + " folder", name, l, f); },
              "\" are not in the copy." },
        };
        for (const auto& r : rows)
        {
            const auto text = m::fitMessage (r.build, fits);
            const auto width = ui::PreparedText::widthOf (juce::String::fromUTF8 (text.c_str()), fonts.text);
            INFO (r.label << ": " << text << "\n  width " << width << " px, row " << row << " px");
            CHECK (width <= row);
            CHECK (text.find (r.end) != std::string::npos);
            CHECK (text.back() == '.');
            CHECK (juce::CharPointer_UTF8::isValidString (text.c_str(), static_cast<int> (text.size())));
        }
    }
}

TEST_CASE ("Review 2, R26: shortName with short strings, multi-byte characters and names of exactly the limit", "[ui][save][texts]")
{
    CHECK (m::shortName ("") == "");
    CHECK (m::shortName ("A") == "A");
    const std::string exact (24, 'x');
    CHECK (m::shortName (exact) == exact);
    const std::string over (25, 'x');
    CHECK (m::shortName (over).size() == 24);
    // 30 two-byte characters: cut by characters, never inside one.
    std::string umlauts;
    for (int i = 0; i < 30; ++i)
        umlauts += "\xc3\xa4";
    const auto cut = m::shortName (umlauts);
    CHECK (juce::String::fromUTF8 (cut.c_str()).length() == 24);
    CHECK (juce::CharPointer_UTF8::isValidString (cut.c_str(), static_cast<int> (cut.size())));
    // 24 characters of three bytes each (72 bytes) are the limit, not over it.
    std::string wide;
    for (int i = 0; i < 24; ++i)
        wide += "\xe6\xbc\xa2";
    CHECK (m::shortName (wide) == wide);
    // A file whose stem is exactly the limit keeps its whole name; a dot-only name is not cut at the dot.
    CHECK (m::shortFile (exact + ".vsbank") == exact + ".vsbank");
    CHECK (m::shortFile (".vsbank") == ".vsbank");
    CHECK (m::shortFile (std::string (30, 'y')).size() == 24);
}

// -------------------------------------------------------------------------------------------------
// R27
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review 2, R27: no folder on open, Browser use or load; a folder that cannot be made is no error", "[ui][save][folders]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    Said said;
    said.install (rig.page().getActions());
    auto& pm = rig.pm();
    const auto& loc = pm.getLocations();
    const auto none = [&] { return ! loc.banks().exists() && ! loc.programs().exists() && ! loc.tones().exists(); };
    CHECK (none());
    rig.page().getActions().loadBankFile();
    rig.page().getActions().loadProgramFile();
    CHECK (said.pendingFiles.size() == 2); // the dialogs are left open (a real dialog that is cancelled calls nothing)
    rig.tick();
    CHECK (none());

    // A save that suggests a folder makes it before its dialog opens (the author's R27 test passes without this).
    rig.set ("lower.vcf.cutoff", 0.35f);
    rig.page().getActions().saveProgramFile ("Y");
    CHECK (loc.programs().isDirectory());
    rig.page().getActions().saveIntoNewBank ("Z");
    CHECK (loc.banks().isDirectory());
    CHECK_FALSE (loc.tones().exists());

    // The user area cannot be made (its root is a file): the save goes on to its dialog; nothing is said before the user chose.
    REQUIRE (rig.temp.dir.createDirectory());
    const auto blocker = rig.temp.dir.getChildFile ("blocker");
    REQUIRE (blocker.replaceWithText ("x"));
    pm.setLocations ({ blocker });
    rig.set ("lower.vcf.cutoff", 0.4f);
    const auto before = said.pendingFiles.size();
    rig.page().getActions().saveProgramFile ("X");
    INFO ("errors: " << said.errors.joinIntoString (" | "));
    CHECK (said.errors.isEmpty());
    CHECK (said.pendingFiles.size() == before + 1);
    CHECK_FALSE (pm.getLocations().programs().exists());
}

// -------------------------------------------------------------------------------------------------
// R28 and R30
// -------------------------------------------------------------------------------------------------

TEST_CASE ("Review 2, R28: naming a missing bank \"Factory\" changes neither the session nor the bank chooser", "[ui][save][missing]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Gone", "gone.vsbank");
    REQUIRE (pm.selectProgram (4));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (file.deleteFile());
    rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    for (int i = 0; i < 5 && pm.bankStatus() == presets::BankStatus::Pending; ++i)
        pm.pollRequests();
    REQUIRE (pm.bankStatus() == presets::BankStatus::Missing);
    rig.tick();
    CHECK (pm.gridBankName() == "Factory");
    CHECK (pm.bankName() == "Gone");
    INFO ("bank button: " << rig.page().bankButtonText());
    CHECK (rig.page().bankButtonText().contains ("Gone")); // the chooser still names the session's bank
    // The session stores the missing bank's name, not "Factory": a second instance restored from it still looks for it.
    juce::MemoryBlock again;
    rig.proc.getStateInformation (again);
    PresetRig other;
    other.proc.setStateInformation (again.getData(), static_cast<int> (again.getSize()));
    CHECK (other.presets().bankName() == "Gone");
}

TEST_CASE ("Review 2, R30: a program file stores the file's name, also from the editor's window", "[ui][save][name]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig2 rig;
    Said said;
    said.install (rig.bar().getActions());
    auto& pm = rig.pm();
    pm.initialise(); // in no slot: the program takes the file's name (R6)
    rig.set ("lower.vcf.cutoff", 0.4f);
    auto& w = rig.openWindow();
    REQUIRE (w.choosePlace (m::SavePlace::ProgramFile));
    w.setNameText ("Typed In Window");
    said.answer = pm.getLocations().programs().getChildFile ("Chosen In Dialog.vsprog");
    w.commit();
    REQUIRE (said.answer.existsAsFile());
    PresetRig other;
    REQUIRE (other.presets().loadProgramFile (said.answer).isEmpty());
    CHECK (other.presets().currentName() == "Chosen In Dialog");
    CHECK (pm.currentName() == "Chosen In Dialog");
}
