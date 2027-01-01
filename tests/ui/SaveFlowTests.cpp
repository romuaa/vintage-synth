// The save flow of the editor (docs/architecture.md 6b.6, docs/ui/save-design.md R11 to R14, R18, R19): the JUCE-free
// model of the Save window (what it offers and starts with in each state, never the factory bank), the Browser's
// Current program line (six texts), every confirmation through the message handler and the help line (8 s, ended by
// the next hover), failures that go to the error handler only, the Load menu, the window's keyboard and
// accessibility (roles, names, Tab order inside it, Esc from every control, focus back to the opener) and its paint.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "EditorRig.h"
#include "EditorWalk.h"
#include "../support/ui/NullGraphicsContext.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "common/presets/PresetFiles.h"
#include "common/presets/PresetFormat.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <thread>
#include <utility>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;
namespace m = vs::ui::model;

namespace
{
constexpr int kBrowserPage = 6;

m::SaveState factoryState()
{
    m::SaveState s;
    s.userBank = false;
    s.linked = true;
    s.currentSlot = 2;
    s.bankName = "Factory";
    s.programName = "Copper Fanfare";
    for (int i = 0; i < 64; ++i)
    {
        s.positions.push_back (std::string (1, static_cast<char> ('A' + i / 8)) + std::to_string (i % 8 + 1));
        s.slotNames.push_back ("Program " + std::to_string (i + 1));
    }
    return s;
}

m::SaveState userState (bool linked)
{
    auto s = factoryState();
    s.userBank = true;
    s.linked = linked;
    s.currentSlot = 10;
    s.bankName = "My Bank";
    s.programName = "Glass Pad";
    return s;
}

std::vector<m::SavePlace> placesOf (const std::vector<m::PlaceRow>& rows, bool enabledOnly)
{
    std::vector<m::SavePlace> v;
    for (const auto& r : rows)
        if (r.enabled || ! enabledOnly)
            v.push_back (r.place);
    return v;
}

/** Everything the flows say: confirmations (the message handler) and errors. */
struct Said
{
    juce::StringArray messages, errors;
    juce::File answer;
    juce::StringArray questions;                   // R24: each question asked, in order
    std::optional<bool> discardAnswer { true };   // answers at once (true: Discard changes); empty: keeps the callback
    std::vector<std::function<void (bool)>> pendingAnswers;
    std::vector<presets::PresetActions::FileRequest> requests;
    std::vector<juce::PopupMenu> menus;
    std::vector<std::function<void (int)>> menuCallbacks;
    void install (presets::PresetActions& a)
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
        a.setFileSource ([this] (const presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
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
        menus.clear();
        menuCallbacks.clear();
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
        editor->selectPage (kBrowserPage, 0);
        tick();
    }
    presets::PresetManager& pm() { return proc.getPresets(); }
    ui::BrowserPage& page() { return editor->getBrowserPage(); }
    ui::EditorFrame& frame() { return editor->getFrame(); }
    presets::PresetBar& bar() { return editor->getBar(); }
    juce::File banks() { return pm().getLocations().banks(); }
    /** A user bank in the Banks folder (the factory bank under a new name), the current program linked to A1 of it. */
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

/** A key as JUCE delivers it: to the focused component first, then up through its parents until one uses it. */
bool pressKey (juce::Component& focused, const juce::KeyPress& key)
{
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed (key))
            return true;
    return false;
}

/** True if a label of the top bar shows `text` (the slot shows "--" while the program is in no slot). */
bool barShowsSlot (juce::Component& bar, const juce::String& text)
{
    for (auto* c : bar.getChildren())
        if (auto* l = dynamic_cast<juce::Label*> (c); l != nullptr && l->getText() == text)
            return true;
    return false;
}

std::vector<juce::Component*> tabOrder (juce::Component& container)
{
    std::vector<juce::Component*> order;
    auto traverser = container.createKeyboardFocusTraverser(); // what Tab uses
    REQUIRE (traverser != nullptr);
    auto* c = traverser->getDefaultComponent (&container);
    for (int guard = 0; c != nullptr && guard < 100; ++guard)
    {
        if (std::find (order.begin(), order.end(), c) != order.end())
            break;
        order.push_back (c);
        c = traverser->getNextComponent (c);
    }
    return order;
}
} // namespace

// =================================================================================================
// The model (JUCE-free)
// =================================================================================================

TEST_CASE ("Save model: the places offered and the default in each state; never the factory bank (R11, R12)", "[ui][save][model]")
{
    using P = m::SavePlace;
    SECTION ("factory bank, a factory program (linked)")
    {
        const auto s = factoryState();
        const auto rows = m::placesFor (s, m::SaveWhat::Program);
        CHECK (placesOf (rows, true) == std::vector<P> { P::BankFile, P::NewBank, P::ProgramFile });
        CHECK (m::defaultPlace (s, m::SaveWhat::Program) == P::NewBank);
        CHECK_FALSE (m::offers (s, m::SaveWhat::Program, P::YourBank));
        CHECK (m::showsFactoryLine (s));
        CHECK (rows[0].label == "Into a bank file of yours...");
        CHECK (rows[0].explanation == "you choose the file, then the slot");
        CHECK (rows[1].label == "Into a new bank file...");
        CHECK (rows[1].explanation == "a new bank of 64; yours goes into A1");
        CHECK (rows[2].label == "As a program file...");
        CHECK (rows[2].explanation == "one program in one file (.vsprog)");
    }
    SECTION ("your bank, linked to a slot")
    {
        const auto s = userState (true);
        const auto rows = m::placesFor (s, m::SaveWhat::Program);
        CHECK (placesOf (rows, true) == std::vector<P> { P::YourBank, P::BankFile, P::NewBank, P::ProgramFile });
        CHECK (rows[0].label == "Into your bank \"My Bank\"");
        CHECK (m::defaultPlace (s, m::SaveWhat::Program) == P::YourBank);
        CHECK (m::defaultSlot (s) == 10);
        CHECK_FALSE (m::showsFactoryLine (s));
    }
    SECTION ("your bank, the program in no slot")
    {
        const auto s = userState (false);
        CHECK (placesOf (m::placesFor (s, m::SaveWhat::Program), true) == std::vector<P> { P::YourBank, P::BankFile, P::NewBank, P::ProgramFile });
        CHECK (m::defaultPlace (s, m::SaveWhat::Program) == P::ProgramFile);
        CHECK (m::defaultSlot (s) == 0);
    }
    SECTION ("factory bank, the program in no slot")
    {
        auto s = factoryState();
        s.linked = false;
        CHECK (m::defaultPlace (s, m::SaveWhat::Program) == P::ProgramFile);
        CHECK_FALSE (m::offers (s, m::SaveWhat::Program, P::YourBank));
    }
    SECTION ("one tone: only a tone file; the rest shown greyed with the reason")
    {
        for (const auto& s : { factoryState(), userState (true) })
        {
            const auto rows = m::placesFor (s, m::SaveWhat::Tone);
            CHECK (placesOf (rows, true) == std::vector<P> { P::ToneFile });
            CHECK (m::defaultPlace (s, m::SaveWhat::Tone) == P::ToneFile);
            for (const auto& r : rows)
                if (! r.enabled)
                    CHECK ((r.explanation == "banks hold whole programs only" || r.explanation == "a program file holds both parts"));
            CHECK (rows.back().label == "As a tone file...");
            CHECK (rows.back().explanation == "one part's sound (.vstone); load it later into either part");
        }
    }
    // No row names the factory bank, in any state.
    for (const auto& s : { factoryState(), userState (true), userState (false) })
        for (auto what : { m::SaveWhat::Program, m::SaveWhat::Tone })
            for (const auto& r : m::placesFor (s, what))
            {
                INFO (r.label);
                CHECK (m::asciiLower (r.label).find ("factory") == std::string::npos);
            }
}

TEST_CASE ("Save model: Replaces, the button text, the suggested names (R14, R18) and the dialog titles", "[ui][save][model]")
{
    const auto s = userState (true);
    CHECK (m::replacesText (s, 5) == "Replaces A6 \"Program 6\"");
    CHECK (m::replacesText (s, 10) == "Replaces B3 \"Program 11\"");
    CHECK (m::replacesText (s, 64).empty());
    CHECK (m::saveButtonText (m::SavePlace::YourBank) == "Save");
    for (auto p : { m::SavePlace::BankFile, m::SavePlace::NewBank, m::SavePlace::ProgramFile, m::SavePlace::ToneFile })
        CHECK (m::saveButtonText (p) == "Save...");

    CHECK (m::suggestedName (s, m::SaveWhat::Program, 0) == "Glass Pad");
    CHECK (m::suggestedName (s, m::SaveWhat::Tone, 0) == "Glass Pad Lower");
    CHECK (m::suggestedName (s, m::SaveWhat::Tone, 1) == "Glass Pad Upper");
    CHECK (m::newBankName ({}) == "My bank");
    CHECK (m::newBankName ({ "my BANK" }) == "My bank 2");
    CHECK (m::newBankName ({ "My bank", "My bank 2", "Other" }) == "My bank 3");
    CHECK (m::bankCopyName ("Factory") == "Factory copy");

    CHECK (m::titleSaveProgram ("Copper Fanfare") == "Save the program \"Copper Fanfare\" as a program file");
    CHECK (m::titleSaveTone ("Lower") == "Save the Lower part's sound as a tone file");
    CHECK (m::titleNewBank (64) == "Name the new bank file (64 programs)");
    CHECK (m::titleIntoBankFile ("Copper Fanfare") == "Choose your bank file to save \"Copper Fanfare\" into");
    CHECK (m::titleBankCopy ("Factory", 64) == "Save a copy of the bank \"Factory\" (64 programs)");
    CHECK (m::titleLoadProgram() == "Load a program file (both parts and all settings)");
    CHECK (m::titleLoadBank (64) == "Load a bank file (64 programs)");
    CHECK (m::titleLoadTone ("Lower") == "Load a tone file into the Lower part");
}

TEST_CASE ("Save model: the six texts of the Current program line", "[ui][save][model]")
{
    m::CurrentProgram c;
    c.linked = true;
    c.position = "A3";
    c.name = "Copper Fanfare";
    CHECK (m::currentProgramLine (c) == "Current program: A3 \"Copper Fanfare\", factory bank.");
    c.modified = true;
    CHECK (m::currentProgramLine (c)
           == "Current program: A3 \"Copper Fanfare\" *, changed. Factory programs cannot be changed: Save keeps your version as your own.");
    c = {};
    c.linked = true;
    c.yourBank = true;
    c.position = "B3";
    c.name = "Glass Pad";
    c.bankName = "My Bank";
    CHECK (m::currentProgramLine (c) == "Current program: B3 \"Glass Pad\", your bank \"My Bank\".");
    c.modified = true;
    CHECK (m::currentProgramLine (c) == "Current program: B3 \"Glass Pad\" *, changed. Save writes it into B3 of \"My Bank\".");
    c = {};
    c.name = "My Lead";
    c.fromProgramFile = true;
    CHECK (m::currentProgramLine (c) == "Current program: \"My Lead\", in no slot of this bank (from a program file). Save asks where to keep it.");
    c = {};
    c.name = "Init";
    c.modified = true;
    CHECK (m::currentProgramLine (c) == "Current program: \"Init\" *, in no slot of this bank. Save asks where to keep it.");
    // The program is the bold run.
    c = {};
    c.linked = true;
    c.position = "A3";
    c.name = "Copper Fanfare";
    const auto parts = m::currentProgramParts (c);
    CHECK (parts.lead == "Current program: ");
    CHECK (parts.bold == "A3 \"Copper Fanfare\"");
}

TEST_CASE ("Save model: the confirmation sentences (R13) and the sentence for a bank outside the Banks folder (R19)", "[ui][save][model]")
{
    CHECK (m::savedInPlace ("Glass Pad", "B3", "My Bank") == "Saved \"Glass Pad\" into B3 of your bank \"My Bank\".");
    CHECK (m::savedIntoYourBank ("Glass Pad", "B5", "My Bank", "Old Pad")
           == "Saved \"Glass Pad\" into B5 of your bank \"My Bank\", replacing \"Old Pad\". Current program: B5.");
    CHECK (m::savedIntoNewBank ("Copper Fanfare", "A1", "My bank", "Banks folder", "")
           == "Saved \"Copper Fanfare\" into A1 of the new bank \"My bank\" (Banks folder). The grid now shows it; the factory bank is unchanged.");
    CHECK (m::savedIntoBankFile ("Copper Fanfare", "C2", "Live", "Live.vsbank")
           == "Saved \"Copper Fanfare\" into C2 of your bank \"Live\" (Live.vsbank). The grid now shows \"Live\".");
    CHECK (m::savedProgramFile ("My Lead", "My Lead.vsprog", "Programs folder")
           == "Saved the program \"My Lead\" as My Lead.vsprog (Programs folder). Current program: that file, in no slot.");
    CHECK (m::savedToneFile ("Lower", "Copper Fanfare Lower.vstone", "Tones folder")
           == "Saved the Lower part's sound as Copper Fanfare Lower.vstone (Tones folder). Nothing else changed.");
    CHECK (m::savedBankCopy ("Factory", "Factory copy.vsbank", "Banks folder", "")
           == "Saved a copy of \"Factory\" as Factory copy.vsbank (Banks folder). The grid still shows \"Factory\".");
    CHECK (m::savedBankCopy ("Factory", "Factory copy.vsbank", "Banks folder", "Copper Fanfare")
           == "Saved a copy of \"Factory\" as Factory copy.vsbank (Banks folder). The grid still shows \"Factory\". Your unsaved changes to "
              "\"Copper Fanfare\" are not in the copy.");
    CHECK (m::banksWarning (false).empty());
    CHECK (m::banksWarning (true) == "Songs find banks only in the Banks folder, so this one will be reported as not found when a song is reopened.");
}

// =================================================================================================
// The editor
// =================================================================================================

TEST_CASE ("Current program line: the Browser shows the six states as the program changes", "[ui][save][browser]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& page = rig.page();
    const auto line = [&] {
        rig.tick();
        return page.currentLineText();
    };
    REQUIRE (pm.selectProgram (2));
    const auto factoryName = pm.currentName();
    CHECK (line() == "Current program: A3 \"" + factoryName + "\", factory bank.");
    CHECK (page.noteText() == "Factory programs cannot be changed. Save keeps your version as your own program.");
    rig.set ("lower.vcf.cutoff", 0.31f);
    CHECK (line() == "Current program: A3 \"" + factoryName + "\" *, changed. Factory programs cannot be changed: Save keeps your version as your own.");

    // Init in the factory bank leaves the slot (D4): "Init", changed, in no slot; the top bar shows "--".
    pm.initialise();
    CHECK (line() == "Current program: \"Init\" *, in no slot of this bank. Save asks where to keep it.");
    CHECK (barShowsSlot (rig.bar(), "--")); // the top bar's slot (it refreshes from the manager's change message)

    // A program file loaded through the Browser's flows: "(from a program file)".
    Said said;
    said.install (page.getActions());
    const auto prog = rig.temp / "My Lead.vsprog";
    {
        PresetRig other;
        REQUIRE (other.presets().saveProgramFile (prog, "My Lead").isEmpty());
    }
    said.answer = prog;
    page.getActions().loadProgramFile();
    REQUIRE (said.errors.isEmpty());
    CHECK (line() == "Current program: \"My Lead\", in no slot of this bank (from a program file). Save asks where to keep it.");

    // Your bank.
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (10));
    const auto userName = pm.currentName();
    CHECK (line() == "Current program: B3 \"" + userName + "\", your bank \"My Bank\".");
    CHECK (page.noteText() == "Your bank \"My Bank\" (mine.vsbank). Save writes into it.");
    rig.set ("lower.vcf.cutoff", 0.32f);
    CHECK (line() == "Current program: B3 \"" + userName + "\" *, changed. Save writes it into B3 of \"My Bank\".");

    // The headings of the panel.
    CHECK (page.programsHeadingText() == "Save the program");
    CHECK (page.banksHeadingText() == "Banks (64 programs)");
    CHECK (page.toneHeadingText() == "One part's sound (tone file): Lower");
    rig.editor->selectPage (kBrowserPage, 1);
    rig.tick();
    CHECK (page.toneHeadingText() == "One part's sound (tone file): Upper");
}

TEST_CASE ("Save window: what it offers and starts with in the editor; Replaces follows the slot; Save names the next step", "[ui][save][window]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.4f);

    SECTION ("factory bank")
    {
        auto& w = rig.openWindow();
        CHECK (w.factoryLineShown());
        CHECK (w.place() == m::SavePlace::NewBank);
        CHECK (w.getPlaceButton (m::SavePlace::YourBank) == nullptr);
        CHECK (w.nameText() == pm.currentName());
        CHECK (w.saveButtonText() == "Save...");
        CHECK_FALSE (w.getSlotChooser().isVisible());
        CHECK_FALSE (w.choosePlace (m::SavePlace::YourBank));
        CHECK (w.place() == m::SavePlace::NewBank);
        // One tone: only a tone file, named after the program and the part shown; the part switch is enabled.
        w.chooseWhat (m::SaveWhat::Tone);
        CHECK (w.place() == m::SavePlace::ToneFile);
        CHECK (w.nameText() == pm.currentName() + " Lower");
        CHECK (w.getPartSwitch().isEnabled());
        w.choosePart (1);
        CHECK (w.nameText() == pm.currentName() + " Upper");
        CHECK_FALSE (w.choosePlace (m::SavePlace::ProgramFile));
        CHECK_FALSE (w.getPlaceButton (m::SavePlace::ProgramFile)->isEnabled());
        // A name the user typed is kept when the choice changes.
        w.setNameText ("Typed");
        w.chooseWhat (m::SaveWhat::Program);
        CHECK (w.nameText() == "Typed");
        CHECK_FALSE (w.getPartSwitch().isEnabled());
        w.cancel();
    }
    SECTION ("your bank: the slot, Replaces and a Save without a dialog")
    {
        rig.makeUserBank();
        REQUIRE (pm.selectProgram (5));
        rig.set ("lower.vcf.cutoff", 0.41f);
        auto& w = rig.openWindow();
        CHECK_FALSE (w.factoryLineShown());
        CHECK (w.place() == m::SavePlace::YourBank);
        CHECK (w.slot() == 5);
        CHECK (w.getSlotChooser().isVisible());
        CHECK (w.replacesText() == "Replaces A6 \"" + pm.programName (5) + "\"");
        w.chooseSlot (10);
        CHECK (w.replacesText() == "Replaces B3 \"" + pm.programName (10) + "\"");
        CHECK (w.saveButtonText() == "Save");
        REQUIRE (w.choosePlace (m::SavePlace::ProgramFile));
        CHECK (w.replacesText().isEmpty());
        CHECK (w.saveButtonText() == "Save...");
        w.cancel();
    }
    SECTION ("in no slot: a program file first")
    {
        pm.initialise();
        auto& w = rig.openWindow();
        CHECK (w.place() == m::SavePlace::ProgramFile);
        CHECK (w.nameText() == "Init");
        w.cancel();
    }
    CHECK_FALSE (rig.frame().isDialogOpen());
}

TEST_CASE ("Save window: Cancel, the close button and Esc write nothing; Save writes only after the place is chosen (R11)", "[ui][save][window]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.bar().getActions());
    rig.set ("lower.vcf.cutoff", 0.4f);
    const auto nothingWritten = [&] {
        CHECK_FALSE (rig.banks().exists());
        CHECK_FALSE (pm.getLocations().programs().exists());
        CHECK (said.requests.empty());
        CHECK (said.messages.isEmpty());
        CHECK (said.errors.isEmpty());
        CHECK (pm.isModified());
    };
    rig.openWindow().cancel();
    nothingWritten();
    rig.openWindow().getCloseButton().onClick();
    nothingWritten();
    rig.openWindow().getCancelButton().onClick();
    nothingWritten();
    CHECK_FALSE (rig.frame().isDialogOpen());
    // Save with "Into a new bank file...": the file dialog comes first; cancelled there, nothing is written.
    rig.openWindow().getSaveButton().onClick();
    CHECK_FALSE (rig.frame().isDialogOpen());
    REQUIRE (said.requests.size() == 1);
    CHECK (said.requests[0].title == "Name the new bank file (64 programs)");
    CHECK (said.requests[0].suggestedName == "My bank");
    CHECK (said.requests[0].extension == ".vsbank");
    CHECK (rig.banks().isDirectory()); // R27: made when the save's file dialog was about to open
    CHECK (rig.banks().findChildFiles (juce::File::findFiles, false).isEmpty()); // nothing is written
    CHECK (said.messages.isEmpty());
}

TEST_CASE ("Save flow: every kind of save says what it did in one sentence; the help line shows it for 8 s (R13, R19)", "[ui][save][confirm]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.bar().getActions();
    Said said;
    said.install (actions);
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.4f);
    const auto programName = pm.currentName();

    SECTION ("a new bank file from the factory bank, then from your bank, then outside the Banks folder")
    {
        said.answer = rig.banks().getChildFile ("My bank.vsbank");
        auto& w = rig.openWindow();
        REQUIRE (w.place() == m::SavePlace::NewBank);
        w.commit();
        REQUIRE (said.errors.isEmpty());
        REQUIRE (said.messages.size() == 1);
        CHECK (said.messages[0]
               == "Saved \"" + programName + "\" into A1 of the new bank \"My bank\" (Banks folder). The grid now shows it; the factory bank is unchanged.");
        CHECK (pm.bankName() == "My bank");
        CHECK (pm.currentIndex() == 0);
        CHECK_FALSE (pm.isModified());

        said.clear();
        said.answer = rig.banks().getChildFile ("Second.vsbank");
        actions.saveIntoNewBank ("Second Sound");
        REQUIRE (said.messages.size() == 1);
        CHECK (said.requests[0].suggestedName == "My bank 2");
        CHECK (said.messages[0]
               == "Saved \"Second Sound\" into A1 of the new bank \"Second\" (Banks folder). The grid now shows it; your bank \"My bank\" is unchanged.");

        said.clear();
        said.answer = (rig.temp / "elsewhere").getChildFile ("Away.vsbank");
        actions.saveIntoNewBank ({});
        // R26: the warning of R19 is a message of its own, after the confirmation.
        REQUIRE (said.messages.size() == 2);
        CHECK (said.messages[0].endsWith ("(elsewhere folder). The grid now shows it; your bank \"Second\" is unchanged."));
        CHECK (said.messages[1]
               == "Songs find banks only in the Banks folder, so this one will be reported as not found when a song is reopened.");
    }
    SECTION ("into a slot of your bank: in place, and another slot replacing a program")
    {
        rig.makeUserBank();
        REQUIRE (pm.selectProgram (3));
        rig.set ("lower.vcf.cutoff", 0.42f);
        const auto own = pm.currentName();
        actions.save (rig.bar().getSaveButton());
        REQUIRE (said.messages.size() == 1);
        CHECK (said.messages[0] == "Saved \"" + own + "\" into A4 of your bank \"My Bank\".");
        CHECK_FALSE (rig.frame().isDialogOpen());

        said.clear();
        rig.set ("lower.vcf.cutoff", 0.43f);
        const auto replaced = pm.programName (12);
        auto& w = rig.openWindow();
        w.chooseSlot (12);
        w.setNameText ("Moved Pad");
        w.commit();
        REQUIRE (said.messages.size() == 1);
        CHECK (said.messages[0] == "Saved \"Moved Pad\" into B5 of your bank \"My Bank\", replacing \"" + replaced + "\". Current program: B5.");
        CHECK (pm.currentIndex() == 12);
        CHECK (pm.programName (12) == "Moved Pad");
    }
    SECTION ("into a bank file of yours: the file, then its slot, each named")
    {
        const auto live = rig.banks().getChildFile ("Live.vsbank");
        {
            PresetRig other;
            REQUIRE (other.presets().saveBankCopy (live, "Live").isEmpty());
        }
        said.answer = live;
        auto& w = rig.openWindow();
        REQUIRE (w.choosePlace (m::SavePlace::BankFile));
        w.commit();
        REQUIRE (said.requests.size() == 1);
        CHECK (said.requests[0].title == "Choose your bank file to save \"" + programName + "\" into");
        CHECK_FALSE (said.requests[0].save);
        REQUIRE (said.menus.size() == 1);
        said.menuCallbacks.back() (9 + 1); // C2
        REQUIRE (said.errors.isEmpty());
        REQUIRE (said.messages.size() == 1);
        CHECK (said.messages[0] == "Saved \"" + programName + "\" into B2 of your bank \"Live\" (Live.vsbank). The grid now shows \"Live\".");
        CHECK (pm.bankName() == "Live");
    }
    SECTION ("a program file, a tone file and a copy of the bank")
    {
        pm.initialise(); // in no slot: the program becomes the file's (R6)
        said.answer = pm.getLocations().programs().getChildFile ("My Lead.vsprog");
        auto& w = rig.openWindow();
        REQUIRE (w.choosePlace (m::SavePlace::ProgramFile));
        w.setNameText ("My Lead");
        w.commit();
        REQUIRE (said.requests.size() == 1);
        CHECK (said.requests[0].title == "Save the program \"My Lead\" as a program file");
        CHECK (said.requests[0].suggestedName == "My Lead");
        REQUIRE (said.messages.size() == 1);
        CHECK (said.messages[0] == "Saved the program \"My Lead\" as My Lead.vsprog (Programs folder). Current program: that file, in no slot.");
        CHECK (pm.isDetached());
        rig.tick();
        CHECK (rig.page().currentLineText().contains ("(from a program file)"));

        said.clear();
        said.answer = pm.getLocations().tones().getChildFile ("My Lead Upper.vstone");
        auto& t = rig.openWindow();
        t.chooseWhat (m::SaveWhat::Tone);
        t.choosePart (1);
        t.commit();
        REQUIRE (said.requests.size() == 1);
        CHECK (said.requests[0].title == "Save the Upper part's sound as a tone file");
        CHECK (said.requests[0].suggestedName == "My Lead Upper");
        REQUIRE (said.messages.size() == 1);
        CHECK (said.messages[0] == "Saved the Upper part's sound as My Lead Upper.vstone (Tones folder). Nothing else changed.");

        said.clear();
        REQUIRE (pm.selectProgram (2));
        rig.set ("lower.vcf.cutoff", 0.44f);
        said.answer = rig.temp / "Factory copy.vsbank";
        actions.saveBankCopy();
        REQUIRE (said.requests.size() == 1);
        CHECK (said.requests[0].title == "Save a copy of the bank \"Factory\" (64 programs)");
        CHECK (said.requests[0].suggestedName == "Factory copy");
        REQUIRE (said.messages.size() == 2);
        CHECK (said.messages[0]
               == "Saved a copy of \"Factory\" as Factory copy.vsbank (" + juce::String (m::shortFolder (rig.temp.dir.getFileName().toStdString() + " folder"))
                      + "). The grid still shows \"Factory\". Your unsaved changes to \"" + programName + "\" are not in the copy.");
        CHECK (said.messages[1]
               == "Songs find banks only in the Banks folder, so this one will be reported as not found when a song is reopened.");
        CHECK (pm.isFactoryBank());
    }
    CHECK (said.errors.isEmpty());
}

TEST_CASE ("Save flow: a failed save goes to the error handler only; so does a save a session restore overtook", "[ui][save][confirm]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.bar().getActions();
    Said said;
    said.install (actions);
    rig.set ("lower.vcf.cutoff", 0.4f);

    SECTION ("the place is a folder")
    {
        const auto folder = pm.getLocations().programs().getChildFile ("Taken.vsprog");
        REQUIRE (folder.createDirectory());
        said.answer = folder;
        actions.saveProgramFile ("Taken");
        CHECK (said.messages.isEmpty());
        REQUIRE (said.errors.size() == 1);
        CHECK (said.errors[0].contains ("folder"));
    }
    SECTION ("a session restored between the write and the save taking it in")
    {
        rig.makeUserBank ("Session Bank", "Session.vsbank");
        REQUIRE (pm.selectProgram (9));
        juce::MemoryBlock session;
        rig.proc.getStateInformation (session);
        REQUIRE (pm.selectProgram (2));
        rig.set ("lower.vcf.cutoff", 0.45f);
        bool fired = false;
        pm.setAfterWriteHookForTest ([&] {
            if (fired)
                return;
            fired = true;
            std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
            host.join();
        });
        said.answer = pm.getLocations().programs().getChildFile ("Overtaken.vsprog");
        actions.saveProgramFile ("Overtaken");
        pm.setAfterWriteHookForTest ({});
        CHECK (fired);
        CHECK (said.messages.isEmpty());
        CHECK (said.errors.size() == 1);
    }
    SECTION ("the frame's help line shows no confirmation either")
    {
        // The editor's own handlers (no Said): an error is no message.
        presets::PresetActions& own = rig.page().getActions();
        own.setErrorHandler ([] (const juce::String&) {});
        own.setFileSource ([&] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) {
            done (pm.getLocations().tones().getChildFile ("x.vstone"));
        });
        REQUIRE (pm.getLocations().tones().getChildFile ("x.vstone").createDirectory());
        own.saveToneFile (0);
        CHECK_FALSE (rig.frame().isShowingMessage());
    }
}

TEST_CASE ("Help line: a confirmation stays 8 s or until another control is hovered", "[ui][save][confirm]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& frame = rig.frame();
    rig.makeUserBank();
    rig.set ("lower.vcf.cutoff", 0.5f);
    rig.bar().getSaveButton().onClick(); // in place: the editor's own handler shows it
    REQUIRE (frame.isShowingMessage());
    CHECK (frame.messageMilliseconds() == ui::SaveWindow::kMessageMs);
    CHECK (ui::SaveWindow::kMessageMs == 8000);
    CHECK (frame.getHelpLine().getText().startsWith ("Saved \""));
    frame.endMessage(); // what the timer does after 8 s
    CHECK_FALSE (frame.isShowingMessage());
    CHECK_FALSE (frame.getHelpLine().getText().startsWith ("Saved")); // the page hint again
    CHECK (frame.messageMilliseconds() == 0);

    rig.set ("lower.vcf.cutoff", 0.51f);
    rig.bar().getSaveButton().onClick();
    REQUIRE (frame.isShowingMessage());
    frame.hoverHelp (&rig.page().getSaveAsButton());
    CHECK_FALSE (frame.isShowingMessage());
    CHECK (frame.messageMilliseconds() == 0);
    CHECK (frame.getHelpLine().getText().startsWith ("Save as: Saves the current program"));
}

TEST_CASE ("Load menu: each kind of file says what it is", "[ui][save][menu]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    Said said;
    said.install (rig.bar().getActions());
    rig.bar().getActions().showLoadMenu (rig.bar().getLoadButton());
    REQUIRE (said.menus.size() == 1);
    std::vector<std::pair<juce::String, juce::String>> items;
    for (juce::PopupMenu::MenuItemIterator it (said.menus[0]); it.next();)
        if (! it.getItem().isSeparator)
            items.emplace_back (it.getItem().text, it.getItem().shortcutKeyDescription);
    const std::vector<std::pair<juce::String, juce::String>> expected {
        { "Program file...", "both parts and all settings" },
        { "Bank file...", "64 programs, shown in the Browser" },
        { "Tone file into Lower...", "one part's sound" },
        { "Tone file into Upper...", "one part's sound" },
    };
    CHECK (items == expected);
    // And the titles of their dialogs.
    said.menuCallbacks.back() (1);
    said.menuCallbacks.back() (2);
    said.menuCallbacks.back() (11);
    REQUIRE (said.requests.size() == 3);
    CHECK (said.requests[0].title == "Load a program file (both parts and all settings)");
    CHECK (said.requests[1].title == "Load a bank file (64 programs)");
    CHECK (said.requests[2].title == "Load a tone file into the Upper part");
}

TEST_CASE ("Save window: keyboard and screen reader (9.2, 9.6): roles, names, Tab order inside it, Esc from every control, focus back", "[ui][save][window][a11y]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    rig.makeUserBank();
    REQUIRE (rig.pm().selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.4f);
    auto& opener = rig.bar().getSaveButton();

    {
        auto& w = rig.openWindow();
        const auto handler = [] (juce::Component& c) { return c.createAccessibilityHandler(); };
        const auto role = [&] (juce::Component& c) {
            const auto h = handler (c);
            REQUIRE (h != nullptr);
            return h->getRole();
        };
        CHECK (role (w) == juce::AccessibilityRole::dialogWindow);
        CHECK (w.getTitle() == "Save");
        CHECK (w.isKeyboardFocusContainer());
        CHECK (role (w.getWhatGroup()) == juce::AccessibilityRole::group);
        CHECK (w.getWhatGroup().getTitle() == "What do you want to save?");
        CHECK (role (w.getWhereGroup()) == juce::AccessibilityRole::group);
        CHECK (w.getWhereGroup().getTitle() == "Where should it go?");
        CHECK (role (w.getWhatButton (m::SaveWhat::Program)) == juce::AccessibilityRole::radioButton);
        CHECK (w.getWhatButton (m::SaveWhat::Program).getTitle() == "The program, both parts' sounds and all settings (what the top bar shows)");
        CHECK (w.getWhatButton (m::SaveWhat::Tone).getTitle() == "One tone, the sound of one part only");
        REQUIRE (w.getPlaceButton (m::SavePlace::NewBank) != nullptr);
        CHECK (role (*w.getPlaceButton (m::SavePlace::NewBank)) == juce::AccessibilityRole::radioButton);
        CHECK (w.getPlaceButton (m::SavePlace::NewBank)->getTitle() == "Into a new bank file..., a new bank of 64; yours goes into A1");
        CHECK (w.getPlaceButton (m::SavePlace::YourBank)->getTitle() == "Into your bank \"My Bank\"");
        CHECK (w.getNameField().getTitle() == "Name");
        CHECK (w.getSlotChooser().getTitle() == "Slot");
        CHECK (w.getPartSwitch().getTitle() == "Part to save");
        const auto partHandler = handler (w.getPartSwitch());
        REQUIRE (partHandler != nullptr);
        REQUIRE (partHandler->getValueInterface() != nullptr);
        CHECK (partHandler->getValueInterface()->getCurrentValueAsString() == "Lower");
        CHECK (w.getCancelButton().getTitle() == "Cancel: save nothing");
        CHECK (w.getCloseButton().getTitle() == "Close: save nothing");
        CHECK (w.getSaveButton().getTitle() == "Save");
        // The selected radios say so.
        CHECK (w.getWhatButton (m::SaveWhat::Program).getToggleState());
        CHECK (w.getPlaceButton (m::SavePlace::YourBank)->getToggleState());

        // Tab: the reading order, inside the window only (the part switch is skipped while it is disabled).
        const std::vector<juce::Component*> expected {
            &w.getWhatButton (m::SaveWhat::Program), &w.getWhatButton (m::SaveWhat::Tone), &w.getNameField(), w.getPlaceButton (m::SavePlace::YourBank),
            &w.getSlotChooser(), w.getPlaceButton (m::SavePlace::BankFile), w.getPlaceButton (m::SavePlace::NewBank),
            w.getPlaceButton (m::SavePlace::ProgramFile), &w.getCancelButton(), &w.getSaveButton(), &w.getCloseButton(),
        };
        CHECK (tabOrder (w) == expected);
        // From inside the window, Tab and Shift+Tab stay in it.
        auto traverser = w.getCloseButton().createKeyboardFocusTraverser();
        REQUIRE (traverser != nullptr);
        for (auto* c : expected)
        {
            auto* next = traverser->getNextComponent (c);
            auto* previous = traverser->getPreviousComponent (c);
            CHECK ((next == nullptr || w.isParentOf (next)));
            CHECK ((previous == nullptr || w.isParentOf (previous)));
        }
        w.chooseWhat (m::SaveWhat::Tone);
        const auto toneOrder = tabOrder (w);
        CHECK (std::find (toneOrder.begin(), toneOrder.end(), &w.getPartSwitch()) != toneOrder.end());
        CHECK (std::find (toneOrder.begin(), toneOrder.end(), w.getPlaceButton (m::SavePlace::NewBank)) == toneOrder.end()); // greyed
        // The arrow keys move through a radio group, skipping the greyed rows.
        w.chooseWhat (m::SaveWhat::Program);
        REQUIRE (w.place() == m::SavePlace::YourBank);
        CHECK (pressKey (*w.getPlaceButton (m::SavePlace::YourBank), juce::KeyPress (juce::KeyPress::downKey)));
        CHECK (w.place() == m::SavePlace::BankFile);
        CHECK (pressKey (*w.getPlaceButton (m::SavePlace::BankFile), juce::KeyPress (juce::KeyPress::upKey)));
        CHECK (w.place() == m::SavePlace::YourBank);
        CHECK (pressKey (w.getWhatButton (m::SaveWhat::Program), juce::KeyPress (juce::KeyPress::downKey)));
        CHECK (w.what() == m::SaveWhat::Tone);
        CHECK (pressKey (*w.getPlaceButton (m::SavePlace::ToneFile), juce::KeyPress (juce::KeyPress::upKey)));
        CHECK (w.place() == m::SavePlace::ToneFile); // the only enabled row
        CHECK (pressKey (w.getPartSwitch(), juce::KeyPress (juce::KeyPress::rightKey)));
        CHECK (w.part() == 1);
        w.cancel();
    }
    CHECK (rig.frame().lastFocusReturn() == &opener);

    // Esc from every control closes the window and writes nothing; the focus goes back to the control that opened it.
    const auto before = readText (rig.pm().getLocations().banks().getChildFile ("mine.vsbank"));
    std::vector<juce::String> visited;
    for (size_t index = 0;; ++index)
    {
        auto& w = rig.openWindow();
        const auto order = tabOrder (w);
        if (index >= order.size())
        {
            w.cancel();
            break;
        }
        auto* control = order[index];
        visited.push_back (control->getTitle());
        INFO ("Esc on " << control->getTitle());
        CHECK (pressKey (*control, juce::KeyPress (juce::KeyPress::escapeKey)));
        if (auto* field = dynamic_cast<juce::TextEditor*> (control))
        {
            // The text field reports Esc through a message (it is delivered here as the message loop would).
            CHECK (rig.frame().isDialogOpen());
            static_cast<juce::Component&> (*field).handleCommandMessage (0x10003003);
        }
        CHECK_FALSE (rig.frame().isDialogOpen());
        CHECK (rig.frame().lastFocusReturn() == &opener);
    }
    CHECK (visited.size() == 11);
    CHECK (readText (rig.pm().getLocations().banks().getChildFile ("mine.vsbank")) == before);
    CHECK (rig.pm().isModified());

    // Opened from the Browser's "Save as...", the focus goes back there.
    rig.page().getActions().saveAs (rig.page().getSaveAsButton());
    REQUIRE (rig.frame().isDialogOpen());
    CHECK (pressKey (*rig.frame().getDialog(), juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (rig.frame().lastFocusReturn() == &rig.page().getSaveAsButton());
}

TEST_CASE ("Save window and Current program line: paint allocates nothing (9.5)", "[ui][save][paint]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    rig.set ("lower.vcf.cutoff", 0.4f);
    rig.tick();
#if VS_SEQ_COUNT_ALLOCATIONS
    const auto allocations = [] (juce::Component& c) {
        NullGraphicsContext context ({ 0, 0, 2000, 1000 }, true);
        juce::Graphics g (context);
        c.paint (g); // warm
        vs::seq::test::AllocationCounter counter;
        c.paint (g);
        c.paint (g);
        CHECK (context.glyphRuns > 0);
        return counter.count();
    };
    auto& w = rig.openWindow();
    CHECK (allocations (w) == 0);
    for (auto* b : { &w.getWhatButton (m::SaveWhat::Program), w.getPlaceButton (m::SavePlace::NewBank) })
        CHECK (allocations (*b) == 0);
    w.chooseWhat (m::SaveWhat::Tone);
    CHECK (allocations (w) == 0);
    CHECK (allocations (w.getPartSwitch()) == 0);
    w.cancel();
    CHECK (allocations (rig.page().getCurrentLine()) == 0);
#else
    SKIP ("allocation counting is not built in this configuration");
#endif
}

namespace
{
/** Everything "the program" is: every parameter, the name, the slot and the changed flag. */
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

TEST_CASE ("Browser: Init has its own group \"Start from scratch\" with the button \"New blank program\", apart from saving (R23)", "[ui][save][browser][init]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& page = rig.page();
    CHECK (page.scratchHeadingText() == "Start from scratch");
    CHECK (page.programsHeadingText() == "Save the program");
    CHECK (page.getInitButton().getButtonText() == "New blank program");
    // It sits below the save group's buttons (its own heading between), not beside them.
    CHECK (page.getInitButton().getY() > page.getSaveButton().getBottom());
    CHECK (page.getInitButton().getY() > page.getSaveAsButton().getBottom());
    CHECK (page.getInitButton().getTitle() == "New blank program");
    CHECK (page.getInitButton().isAccessible());
}

TEST_CASE ("Browser: Save and Save as... say they act on the current program, also with another cell selected", "[ui][save][browser]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& page = rig.page();
    const auto file = rig.makeUserBank();
    REQUIRE (pm.selectProgram (2));
    rig.tick();
    const auto name = pm.currentName();
    page.selectSlot (9); // a click on a cell selects it and loads nothing
    CHECK (pm.linkedIndex() == 2);
    CHECK (pm.currentName() == name);
    CHECK (page.getSaveButton().isEnabled());
    CHECK (page.getSaveAsButton().isEnabled());

    juce::StringArray panels;
    for (auto* c : page.getChildren())
        if (c->isParentOf (&page.getSaveButton()))
            panels.add (c->getTitle());
    CHECK (panels == juce::StringArray { "Program and bank" });
    CHECK (page.programsHeadingText() == "Save the program");
    CHECK (page.getSaveButton().getDescription()
           == "Stores the current program, not a cell you only selected, in its slot of your bank. From the factory bank or in no slot, "
              "it asks where to keep it.");
    CHECK (page.getSaveAsButton().getDescription()
           == "Saves the current program, not a cell you only selected, or one tone: to a slot of your bank, a new bank or a file. "
              "The factory bank is never changed.");

    // What the texts say is what happens: Save stores in the current program's slot, not the selected one.
    Said said;
    said.install (page.getActions());
    rig.set ("lower.vcf.cutoff", 0.3f);
    const auto selectedName = pm.programName (9);
    page.getSaveButton().onClick();
    REQUIRE (said.messages.size() == 1);
    CHECK (said.messages[0] == "Saved \"" + name + "\" into A3 of your bank \"My Bank\".");
    CHECK (pm.programName (9) == selectedName);
}

TEST_CASE ("R24: New blank program asks first when the program is changed; Cancel changes nothing, Discard starts blank", "[ui][save][init][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    Said said;
    said.install (rig.page().getActions());
    said.discardAnswer.reset(); // the question stays open until the test answers it
    REQUIRE (rig.pm().selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.77f);
    rig.tick();
    REQUIRE (rig.pm().isModified());
    const auto name = rig.pm().currentName();
    const auto before = snapshotOf (rig);

    rig.page().getInitButton().onClick();
    REQUIRE (said.questions.size() == 1);
    CHECK (said.questions[0] == "Discard your unsaved changes to \"" + name + "\"?");
    CHECK (snapshotOf (rig) == before); // nothing yet

    said.pendingAnswers.back() (false); // Cancel
    CHECK (snapshotOf (rig) == before);

    rig.page().getInitButton().onClick();
    REQUIRE (said.questions.size() == 2);
    said.pendingAnswers.back() (true); // Discard changes
    CHECK (rig.pm().currentName() == "Init");
    CHECK (rig.pm().isModified());
    CHECK (std::abs (rig.get ("lower.vcf.cutoff") - 0.77f) > 0.01f);

    // An unchanged program: no question at all.
    REQUIRE (rig.pm().selectProgram (5));
    REQUIRE_FALSE (rig.pm().isModified());
    rig.page().getInitButton().onClick();
    CHECK (said.questions.size() == 2);
    CHECK (rig.pm().currentName() == "Init");
}

TEST_CASE ("R24: the top bar's Init asks the same question", "[ui][save][init][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    Said said;
    said.install (rig.bar().getActions());
    said.discardAnswer = false;
    rig.set ("lower.vcf.cutoff", 0.77f);
    const auto before = snapshotOf (rig);
    rig.bar().getInitButton().onClick();
    CHECK (said.questions.size() == 1);
    CHECK (snapshotOf (rig) == before);
}

TEST_CASE ("R24: every way of loading a bank file asks before the file dialog opens; Cancel changes nothing, Discard opens it", "[ui][save][bank][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    const auto file = rig.makeUserBank();
    rig.pm().setBank ({}, juce::File());
    Said barSaid, pageSaid;
    barSaid.install (rig.bar().getActions());
    pageSaid.install (rig.page().getActions());
    barSaid.discardAnswer.reset();
    pageSaid.discardAnswer.reset();
    barSaid.answer = pageSaid.answer = file;
    rig.set ("lower.vcf.cutoff", 0.77f);
    rig.tick();
    const auto before = snapshotOf (rig);

    // The three routes: the bar's Load menu, the Browser's button and the bank chooser's entry.
    const std::vector<std::pair<const char*, std::function<void()>>> routes {
        { "top bar Load > Bank file", [&] { rig.bar().getActions().handleLoadChoice (2); } },
        { "Browser Load bank file", [&] { rig.page().getImportButton().onClick(); } },
        { "bank chooser Load bank file", [&] { rig.page().chooseBank (3); } },
    };
    for (const auto& [label, run] : routes)
    {
        INFO (label);
        auto& said = std::string (label).find ("top bar") == 0 ? barSaid : pageSaid;
        const auto asked = said.questions.size();
        run();
        REQUIRE (said.questions.size() == asked + 1);
        CHECK (said.questions[said.questions.size() - 1] == "Discard your unsaved changes to \"" + before.name + "\"?");
        CHECK (said.requests.empty()); // the file dialog has not opened
        CHECK (snapshotOf (rig) == before);
        said.pendingAnswers.back() (false); // Cancel
        CHECK (said.requests.empty());
        CHECK (snapshotOf (rig) == before);
    }

    // Discard: the file dialog opens and the bank is loaded.
    rig.page().getImportButton().onClick();
    REQUIRE (pageSaid.pendingAnswers.size() == 3);
    pageSaid.pendingAnswers.back() (true);
    CHECK (pageSaid.requests.size() == 1);
    CHECK (rig.pm().bankStatus() == presets::BankStatus::User);
    CHECK (rig.pm().bankFile() == file);
    CHECK (rig.pm().bankName() == "My Bank");

    // An unchanged program: no question.
    rig.pm().setBank ({}, juce::File());
    REQUIRE (rig.pm().selectProgram (3));
    REQUIRE_FALSE (rig.pm().isModified());
    const auto asked = pageSaid.questions.size();
    rig.page().getImportButton().onClick();
    CHECK (pageSaid.questions.size() == asked);
    CHECK (pageSaid.requests.size() == 2);
}

TEST_CASE ("R24: the actions object going away with a question open does nothing afterwards", "[ui][save][init][discard]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    std::function<void (bool)> late;
    REQUIRE (rig.pm().selectProgram (5));
    const auto name = rig.pm().currentName();
    REQUIRE (name != "Init");
    {
        presets::PresetActions own (rig.pm());
        own.setDiscardAsker ([&late] (const juce::String&, std::function<void (bool)> answer) { late = std::move (answer); });
        rig.set ("lower.vcf.cutoff", 0.77f);
        own.newBlankProgram();
        REQUIRE (late);
    }
    late (true); // Discard, but nobody is there any more
    CHECK (rig.pm().currentName() == name);
    CHECK (rig.pm().isModified());
}

// =================================================================================================
// B-20: two places where "New bank file..." did not do what it says.
// =================================================================================================

namespace
{
presets::Bank readBankFile (const presets::PresetManager& pm, const juce::File& file)
{
    std::string data;
    REQUIRE (presets::readPresetFile (file, pm.getSchema().instrument().fileCap(), true, data).isEmpty());
    auto parsed = presets::parseBank (pm.getSchema(), data);
    REQUIRE (parsed.ok);
    return std::move (parsed.value);
}
} // namespace

TEST_CASE ("B-20: the bank chooser's New bank file never stores one program's sound under another's name (R16, R25)", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.page().getActions());
    std::function<void (const juce::File&)> answerDialog;
    rig.page().getActions().setFileSource (
        [&answerDialog] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { answerDialog = std::move (done); });

    REQUIRE (pm.selectProgram (18));
    rig.param ("lower.vcf.cutoff").setValueNotifyingHost (0.2f);
    rig.page().chooseBank (4); // "New bank file...": the file dialog opens
    REQUIRE (answerDialog != nullptr);

    REQUIRE (pm.selectProgram (5)); // a program change while the dialog is open (MIDI, the host)
    const auto program = snapshotOf (rig);
    const auto generation = pm.bankGeneration();
    const auto file = rig.banks().getChildFile ("My bank.vsbank");
    answerDialog (file);

    CHECK_FALSE (file.existsAsFile());
    CHECK (said.messages == juce::StringArray { "The program changed; nothing was saved." });
    CHECK (said.errors.isEmpty());
    CHECK (rig.frame().getDialog() == nullptr);
    CHECK (pm.bankStatus() == presets::BankStatus::Factory);
    CHECK (pm.bankGeneration() == generation);
    CHECK (snapshotOf (rig) == program);
}

TEST_CASE ("Save flow: a file dialog outside the Save window belongs to the program and bank it was opened for (R25)", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    std::function<void (const juce::File&)> answerDialog;
    actions.setFileSource (
        [&answerDialog] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { answerDialog = std::move (done); });
    REQUIRE (pm.selectProgram (18));
    juce::File file;
    juce::String message = "The program changed; nothing was saved.";

    SECTION ("Save tone file...")
    {
        rig.page().getSaveToneButton().onClick();
        file = pm.getLocations().tones().getChildFile ("Tone.vstone");
        REQUIRE (pm.selectProgram (5));
    }
    SECTION ("the program file dialog of an editor without a Save window")
    {
        actions.saveProgramFile();
        file = pm.getLocations().programs().getChildFile ("Program.vsprog");
        REQUIRE (pm.selectProgram (5));
    }
    SECTION ("Save a copy...: another bank is shown meanwhile")
    {
        rig.page().getExportButton().onClick();
        file = rig.banks().getChildFile ("Factory copy.vsbank");
        rig.makeUserBank();
        message = "The bank changed; nothing was saved.";
    }
    REQUIRE (answerDialog != nullptr);
    said.messages.clear();
    answerDialog (file);

    CHECK_FALSE (file.existsAsFile());
    CHECK (said.messages == juce::StringArray { message });
    CHECK (said.errors.isEmpty());
}

TEST_CASE ("Save flow: the extension is added behind a name with a dot; what follows the dot stays, for every kind of file", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    const auto folder = rig.temp.dir.getChildFile ("Out");
    REQUIRE (folder.createDirectory());
    const auto& inst = pm.getSchema().instrument();
    std::function<void()> save;
    juce::String extension, otherExtension = ".vsprog";
    SECTION ("a new bank")
    {
        save = [&] { actions.saveIntoNewBank ({}); };
        extension = inst.bankExtension;
    }
    SECTION ("a copy of the bank")
    {
        save = [&] { actions.saveBankCopy(); };
        extension = inst.bankExtension;
    }
    SECTION ("a program file")
    {
        save = [&] { actions.saveProgramFile(); };
        extension = inst.programExtension;
        otherExtension = ".vsbank";
    }
    SECTION ("a tone file")
    {
        save = [&] { actions.saveToneFile (0); };
        extension = inst.toneExtension;
    }
    // What the dialog returns, and the file that is written.
    const std::pair<juce::String, juce::String> cases[] = {
        { "Live v1.5", "Live v1.5" + extension },
        { "Mine" + extension, "Mine" + extension },
        { "Upper" + extension.toUpperCase(), "Upper" + extension.toUpperCase() },
        { "Other" + otherExtension, "Other" + otherExtension + extension },
        { "Dot.", "Dot" + extension },
    };
    // A file that dropping what follows the last dot would replace.
    const auto neighbour = folder.getChildFile ("Live v1" + extension);
    REQUIRE (neighbour.replaceWithText ("kept"));
    for (const auto& [returned, written] : cases)
    {
        INFO (returned);
        pm.setBank ({}, juce::File()); // the factory bank: nothing is the file of the bank shown
        said.answer = folder.getChildFile (returned);
        save();
        CHECK (said.errors.isEmpty());
        CHECK (folder.getChildFile (written).existsAsFile());
    }
    CHECK (neighbour.loadFileAsString() == "kept");
    CHECK (said.questions.isEmpty()); // nothing was there to replace
    CHECK (folder.getNumberOfChildFiles (juce::File::findFiles) == 6);
}

TEST_CASE ("Save flow: a file the dialog did not ask about is replaced only after the editor asked", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    said.discardAnswer.reset(); // the question stays open
    REQUIRE (pm.selectProgram (3));
    const auto file = pm.getLocations().programs().getChildFile ("Live v1.5.vsprog");
    REQUIRE (file.getParentDirectory().createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    said.answer = file.getSiblingFile ("Live v1.5"); // without the extension
    actions.saveProgramFile();
    REQUIRE (said.questions == juce::StringArray { "\"Live v1.5.vsprog\" exists already. Replace it?" });
    CHECK (file.loadFileAsString() == "kept"); // nothing is written before the answer
    const auto program = snapshotOf (rig);

    SECTION ("Cancel")
    {
        said.pendingAnswers[0] (false);
        CHECK (file.loadFileAsString() == "kept");
        CHECK (snapshotOf (rig) == program);
        CHECK (said.messages.isEmpty());
    }
    SECTION ("Replace")
    {
        said.pendingAnswers[0] (true);
        CHECK (file.loadFileAsString() != "kept");
        CHECK (said.messages.size() == 1);
    }
    SECTION ("the program replaced while the question is open")
    {
        REQUIRE (pm.selectProgram (5));
        said.pendingAnswers[0] (true);
        CHECK (file.loadFileAsString() == "kept");
        CHECK (said.messages == juce::StringArray { "The program changed; nothing was saved." });
    }
    CHECK_FALSE (actions.isAsking());
    CHECK (said.errors.isEmpty());

    // A name that needs nothing added was the dialog's to ask about: the editor does not ask again.
    REQUIRE (file.replaceWithText ("kept"));
    said.questions.clear();
    said.answer = file;
    actions.saveProgramFile();
    CHECK (said.questions.isEmpty());
    CHECK (file.loadFileAsString() != "kept");
}

TEST_CASE ("Save flow: the question before a copy of the bank replaces a file (another program does not end it; another bank does)", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    said.discardAnswer.reset();
    const auto file = rig.banks().getChildFile ("Set 1.2.vsbank");
    REQUIRE (rig.banks().createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    said.answer = rig.banks().getChildFile ("Set 1.2");
    actions.saveBankCopy();
    REQUIRE (said.pendingAnswers.size() == 1);

    SECTION ("another program meanwhile")
    {
        REQUIRE (pm.selectProgram (5));
        said.pendingAnswers[0] (true);
        CHECK (file.loadFileAsString() != "kept");
    }
    SECTION ("another bank meanwhile")
    {
        rig.makeUserBank();
        said.messages.clear();
        said.pendingAnswers[0] (true);
        CHECK (file.loadFileAsString() == "kept");
        CHECK (said.messages == juce::StringArray { "The bank changed; nothing was saved." });
    }
}

TEST_CASE ("B-20: a new bank over your bank's own file is not confirmed as leaving your bank unchanged (R13)", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank(); // "My Bank" in Banks/mine.vsbank, 64 factory sounds
    rig.set ("lower.vcf.cutoff", 0.4f);
    Said said;
    said.install (rig.page().getActions());
    said.install (rig.bar().getActions());
    said.answer = file; // in the dialog the user picks that very file (the system asks "replace?")

    juce::MemoryBlock bytes;
    REQUIRE (file.loadFileAsData (bytes));
    const auto before = readBankFile (pm, file);
    const auto program = snapshotOf (rig);
    const juce::String refusal = "\"mine.vsbank\" is the file of your bank \"My Bank\", which is shown: a new bank file would replace "
                                 "all its programs. Choose another name, or use \"Save as...\" and \"Into your bank\" to store this "
                                 "program in a slot.";

    const auto nothingChanged = [&]
    {
        juce::MemoryBlock now;
        REQUIRE (file.loadFileAsData (now));
        CHECK (now == bytes);
        const auto after = readBankFile (pm, file);
        REQUIRE (after.programs.size() == 64);
        for (size_t s = 0; s < after.programs.size(); ++s)
        {
            CHECK (after.programs[s].meta.name == before.programs[s].meta.name);
            CHECK (pm.programName (static_cast<int> (s)) == before.programs[s].meta.name);
        }
        CHECK (pm.bankFile() == file);
        CHECK (pm.bankName() == "My Bank");
        const auto current = snapshotOf (rig);
        CHECK (current.values == program.values);
        CHECK (current.name == program.name);
        CHECK (current.index == program.index);
        CHECK (current.detached == program.detached);
        CHECK (current.modified == program.modified);
        CHECK (said.messages.isEmpty()); // no confirmation
    };

    SECTION ("the bank chooser's New bank file")
    {
        rig.page().chooseBank (4);
        REQUIRE (said.errors.size() == 1);
        CHECK (said.errors[0] == refusal);
        CHECK (rig.frame().getDialog() == nullptr);
        nothingChanged();
    }
    SECTION ("the Save window's Into a new bank file: it opens again with the user's choices (R29)")
    {
        auto& w = rig.openWindow();
        REQUIRE (w.choosePlace (m::SavePlace::NewBank));
        w.getNameField().setText ("Kept Name", false);
        w.getSaveButton().onClick();
        REQUIRE (said.errors.size() == 1);
        CHECK (said.errors[0] == refusal);
        auto* again = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
        REQUIRE (again != nullptr);
        CHECK (again->place() == m::SavePlace::NewBank);
        CHECK (again->getNameField().getText() == "Kept Name");
        nothingChanged();
    }
}

// =================================================================================================
// Independent review of B-21 to B-24
// =================================================================================================

namespace
{
/** Keeps the answer of the last file dialog. */
std::function<void (const juce::File&)>& holdDialog (presets::PresetActions& actions, std::function<void (const juce::File&)>& answer)
{
    actions.setFileSource ([&answer] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) { answer = std::move (done); });
    return answer;
}

/** Runs the callbacks of dismissed windows now (as ModalFlush in SaveFlowReviewTests.cpp, which says why it is legal). */
struct SavingFlush : juce::ModalComponentManager
{
    static void run()
    {
        auto* manager = juce::ModalComponentManager::getInstance();
        (manager->*(&SavingFlush::handleAsyncUpdate))();
    }
};
} // namespace

TEST_CASE ("Saving review: the bank shown is refused under the final name, without the replace question, from every save of a whole bank", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    const auto file = rig.makeUserBank ("My Bank", "Live v1.5.vsbank");
    const auto bytes = readText (file);
    Said said;
    said.install (actions);
    said.answer = file.getSiblingFile ("Live v1.5"); // the final name is the shown bank's
    SECTION ("new bank") { actions.saveIntoNewBank ({}); }
    SECTION ("copy") { actions.saveBankCopy(); }
    CHECK (said.questions.isEmpty());
    CHECK (said.errors.size() == 1);
    CHECK (said.messages.isEmpty());
    CHECK (readText (file) == bytes);
}

TEST_CASE ("Saving review: events while a file dialog is open (session restore, Init, edit, bank switch, own bank stored)", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    juce::MemoryBlock song;
    rig.proc.getStateInformation (song);
    rig.makeUserBank();
    REQUIRE (pm.selectProgram (7));
    const auto name = pm.currentName();
    std::function<void (const juce::File&)> answer;
    holdDialog (actions, answer);
    const auto file = rig.temp.dir.getChildFile ("Out.vsbank");
    juce::String expected = m::kProgramChanged;

    SECTION ("a session restored on another thread")
    {
        actions.saveIntoNewBank ({});
        std::thread ([&] { rig.proc.setStateInformation (song.getData(), static_cast<int> (song.getSize())); }).join();
    }
    SECTION ("New blank program")
    {
        actions.saveIntoNewBank ({});
        pm.initialise();
    }
    SECTION ("the factory bank shown, the changed sound kept")
    {
        rig.set ("lower.vcf.cutoff", 0.3f);
        actions.saveIntoNewBank ({});
        pm.setBank ({}, juce::File());
    }
    SECTION ("a copy, and the same bank stored into meanwhile")
    {
        actions.saveBankCopy();
        REQUIRE (pm.storeInBank (9, "Later").isEmpty());
        expected = m::kBankChanged;
    }
    SECTION ("an edit counts as the same program: the sound as it is when the file is written")
    {
        actions.saveIntoNewBank ({});
        rig.set ("lower.vcf.cutoff", 0.123f);
        answer (file);
        REQUIRE (file.existsAsFile());
        const auto stored = readBankFile (pm, file).programs[0];
        CHECK (stored.meta.name == name);
        CHECK (std::abs (pm.slotValue (0, pm.getSchema().indexOf ("lower.vcf.cutoff")) - 0.123f) < 1.0e-3f);
        return;
    }
    said.clear();
    answer (file);
    CHECK_FALSE (file.exists());
    CHECK (said.messages == juce::StringArray { expected });
    CHECK (said.errors.isEmpty());
}

TEST_CASE ("Saving review: the editor closed with a save's file dialog or its replace question open writes nothing", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    said.discardAnswer.reset();
    const auto file = rig.temp.dir.getChildFile ("Out 1.2.vsbank");
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    std::function<void (const juce::File&)> answer;
    holdDialog (actions, answer);
    const bool copy = GENERATE (false, true);
    if (copy)
        actions.saveBankCopy();
    else
        actions.saveIntoNewBank ({});
    SECTION ("the dialog")
    {
        rig.editor.reset();
        answer (file.getSiblingFile ("Out 1.2"));
    }
    SECTION ("the question")
    {
        answer (file.getSiblingFile ("Out 1.2"));
        REQUIRE (said.pendingAnswers.size() == 1);
        rig.editor.reset();
        said.pendingAnswers[0] (true);
    }
    CHECK (file.loadFileAsString() == "kept");
    CHECK (said.messages.isEmpty());
    CHECK (said.errors.isEmpty());
    CHECK (pm.bankStatus() == presets::BankStatus::Factory);
}

TEST_CASE ("Saving review: the replace question in its own window: Cancel has Return and Esc, Replace writes that file", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    const auto file = rig.temp.dir.getChildFile ("Out 1.2.vsprog");
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    std::function<void (const juce::File&)> answer;
    holdDialog (actions, answer);
    actions.saveProgramFile();
    answer (file.getSiblingFile ("Out 1.2"));
    auto* mcm = juce::ModalComponentManager::getInstance();
    REQUIRE (mcm->getNumModalComponents() == 1);
    auto* window = dynamic_cast<juce::AlertWindow*> (mcm->getModalComponent (0));
    REQUIRE (window != nullptr);
    CHECK (window->getName() == "File exists");
    REQUIRE (window->getButton ("Cancel") != nullptr);
    REQUIRE (window->getButton ("Replace") != nullptr);
    const bool replace = GENERATE (false, true);
    for (const int key : { juce::KeyPress::returnKey, juce::KeyPress::escapeKey })
    {
        CHECK (window->getButton ("Cancel")->isRegisteredForShortcut (juce::KeyPress (key)));
        CHECK_FALSE (window->getButton ("Replace")->isRegisteredForShortcut (juce::KeyPress (key)));
    }
    window->getButton (replace ? "Replace" : "Cancel")->onClick();
    SavingFlush::run();
    CHECK (mcm->getNumModalComponents() == 0);
    CHECK ((file.loadFileAsString() == "kept") == ! replace);
}

TEST_CASE ("Saving review: Cancel to the replace question brings the Save window back with the user's choices", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    Said said;
    said.install (rig.bar().getActions());
    said.discardAnswer = false;
    const auto file = rig.temp.dir.getChildFile ("Out 1.2.vsbank");
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    said.answer = file.getSiblingFile ("Out 1.2");
    auto& w = rig.openWindow();
    REQUIRE (w.choosePlace (m::SavePlace::NewBank));
    w.getNameField().setText ("My Name", false);
    w.getSaveButton().onClick();
    REQUIRE (said.questions.size() == 1);
    CHECK (file.loadFileAsString() == "kept");
    auto* again = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
    CHECK (again != nullptr);
}

TEST_CASE ("Saving review: the editor closed with the Save window's replace question open opens no window", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    Said said;
    said.install (rig.bar().getActions());
    said.discardAnswer.reset();
    const auto file = rig.temp.dir.getChildFile ("Out 1.2.vsbank");
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    said.answer = file.getSiblingFile ("Out 1.2");
    int opened = 0;
    rig.bar().getActions().setSaveWindowOpener ([&opened] (juce::Component&) { ++opened; });
    presets::PresetActions::SaveGuard guard;
    auto& actions = rig.bar().getActions(); // not through the rig: it forgets the editor before destroying it
    guard.onFailed = [&actions] { actions.reopenSaveWindow ({}); };
    actions.saveIntoNewBank ({}, guard);
    REQUIRE (said.questions.size() == 1);
    rig.editor.reset();
    CHECK (opened == 0);
    CHECK (file.loadFileAsString() == "kept");
}

TEST_CASE ("Saving review: a save that cannot ask because a question is open says that nothing was saved", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    Said said;
    said.install (rig.page().getActions());
    said.install (rig.bar().getActions());
    said.discardAnswer.reset();
    const auto file = rig.temp.dir.getChildFile ("Out 1.2.vsbank");
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    std::function<void (const juce::File&)> answer;
    holdDialog (rig.page().getActions(), answer);
    rig.set ("lower.vcf.cutoff", 0.3f);
    rig.page().getActions().saveBankCopy();
    rig.bar().getActions().newBlankProgram(); // its question is open when the dialog returns
    REQUIRE (said.questions.size() == 1);
    answer (file.getSiblingFile ("Out 1.2"));
    CHECK (file.loadFileAsString() == "kept");
    CHECK (said.messages.size() + said.errors.size() == 1);
    CHECK (said.errors == juce::StringArray { "Another question is open: nothing was saved." });
}

TEST_CASE ("Saving review: names the system dialog can return are written beside each other under that name", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    const auto folder = rig.temp.dir.getChildFile ("Out");
    REQUIRE (folder.createDirectory());
    const std::pair<const char*, const char*> cases[] = {
        { "\xC3\x84\xC3\xA4ni 2.0", "\xC3\x84\xC3\xA4ni 2.0.vsprog" },
        { "Three...", "Three.vsprog" },
        { "Space ", "Space .vsprog" },
        { "a.VSPROG.b", "a.VSPROG.b.vsprog" },
    };
    for (const auto& [returned, written] : cases)
    {
        INFO (returned);
        said.answer = folder.getChildFile (juce::String::fromUTF8 (returned));
        actions.saveProgramFile();
        CHECK (said.errors.isEmpty());
        CHECK (folder.getChildFile (juce::String::fromUTF8 (written)).existsAsFile());
    }
    // Longer than a file name can be: an error, nothing written.
    said.answer = folder.getChildFile (juce::String::repeatedString ("x", 252));
    actions.saveProgramFile();
    CHECK (said.errors.size() == 1);
    CHECK (folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 4);
}

TEST_CASE ("Saving review: a typed name that starts with ~ stays in the folder chosen", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    const auto folder = rig.temp.dir.getChildFile ("Out");
    REQUIRE (folder.createDirectory());
    said.answer = juce::File (folder.getFullPathName() + "/~zz review lead"); // as a system dialog that adds no extension returns it
    REQUIRE (said.answer.getParentDirectory() == folder);
    // A relative path is what the name turns into today, so the process stands in a folder of the test's meanwhile.
    const auto elsewhere = rig.temp.dir.getChildFile ("Elsewhere");
    REQUIRE (elsewhere.createDirectory());
    const auto was = juce::File::getCurrentWorkingDirectory();
    REQUIRE (elsewhere.setAsCurrentWorkingDirectory());
    actions.saveProgramFile();
    REQUIRE (was.setAsCurrentWorkingDirectory());
    INFO ("said: " << said.messages.joinIntoString (" | ") << said.errors.joinIntoString (" | "));
    CHECK (juce::File (folder.getFullPathName() + "/~zz review lead.vsprog").existsAsFile());
    CHECK (elsewhere.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
}

TEST_CASE ("Saving review: the file a save dialog starts with is in its folder, also for a name that starts with ~", "[ui][save]")
{
    TempDir temp;
    REQUIRE (temp.dir.createDirectory());
    presets::PresetActions::FileRequest r;
    r.save = true;
    r.folder = temp.dir;
    r.extension = ".vsprog";
    for (const auto* name : { "~Lead", "~", "..", "Lead" })
    {
        INFO (name);
        r.suggestedName = name;
        const auto f = presets::PresetActions::dialogSuggestion (r);
        CHECK (f.getParentDirectory() == temp.dir);
        CHECK (f.getFileName() == juce::String (name) + ".vsprog");
    }
}

TEST_CASE ("Saving review: a bank in the Banks folder that songs will not find gets a warning", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& pm = rig.pm();
    Said said;
    said.install (rig.page().getActions());
    said.answer = rig.banks().getChildFile ("Live..2.vsbank");
    rig.page().getActions().saveIntoNewBank ({});
    REQUIRE (said.answer.existsAsFile());
    juce::MemoryBlock song;
    rig.proc.getStateInformation (song);
    rig.proc.setStateInformation (song.getData(), static_cast<int> (song.getSize()));
    pm.pollRequests();
    CHECK ((pm.bankStatus() == presets::BankStatus::User || said.messages.size() == 2)); // found, or R19's kind of warning
}

TEST_CASE ("Saving review: every save of a bank file into the Banks folder warns of a name songs will not find", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    const juce::String warning =
        "Songs will not find a bank with this file name: choose a name without \"..\" and not starting with \"-\", \".\", \"~\" or a space.";
    CHECK (rig.frame().messageFits (warning, m::MessageKind::Note)); // R26: never cut off
    REQUIRE (rig.banks().createDirectory());
    const auto name = juce::String (GENERATE (as<std::string>{}, "Live..2.vsbank", "-live.vsbank", " live.vsbank", ".live.vsbank", "Live 2.vsbank"));
    const int how = GENERATE (0, 1, 2); // a new bank, a copy, into a bank file
    INFO (name << " " << how);
    const juce::File file (rig.banks().getFullPathName() + "/" + name);
    said.answer = file;
    if (how == 0)
        actions.saveIntoNewBank ({});
    else if (how == 1)
        actions.saveBankCopy();
    else
    {
        rig.makeUserBank ("Other", "other.vsbank");
        REQUIRE (rig.banks().getChildFile ("other.vsbank").copyFileTo (file));
        actions.saveIntoBankFile ({}, {});
        REQUIRE (said.menuCallbacks.size() == 1);
        said.menuCallbacks[0] (2);
    }
    CHECK (said.errors.isEmpty());
    if (name == "Live 2.vsbank")
        CHECK (said.messages.size() == 1); // a plain name: no warning
    else
    {
        REQUIRE (said.messages.size() == 2);
        CHECK (said.messages[1] == warning);
    }
}

TEST_CASE ("Saving review: a name of dots alone or an extension alone is not written as a hidden, nameless file", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    const auto folder = rig.temp.dir.getChildFile ("Out");
    REQUIRE (folder.createDirectory());
    const auto name = juce::String (GENERATE (0, 1) == 0 ? "..." : ".vsbank");
    INFO (name);
    said.answer = folder.getChildFile (name);
    actions.saveIntoNewBank ({});
    CHECK_FALSE (folder.getChildFile (".vsbank").existsAsFile());
    CHECK (folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
    CHECK (said.errors == juce::StringArray { "The file needs a name." });
    CHECK (said.messages.isEmpty());
}

TEST_CASE ("Saving review: another program closes the replace question at once and says so once", "[ui][save]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    SaveRig rig;
    auto& actions = rig.page().getActions();
    Said said;
    said.install (actions);
    said.discardAnswer.reset();
    const auto file = rig.temp.dir.getChildFile ("Out 1.2.vsbank");
    REQUIRE (rig.temp.dir.createDirectory());
    REQUIRE (file.replaceWithText ("kept"));
    said.answer = file.getSiblingFile ("Out 1.2");
    actions.saveIntoNewBank ({});
    REQUIRE (actions.isAsking());
    REQUIRE (rig.pm().selectProgram (5));
    CHECK_FALSE (actions.isAsking());
    said.pendingAnswers[0] (true); // the window's late answer
    CHECK (said.messages == juce::StringArray { m::kProgramChanged });
    CHECK (file.loadFileAsString() == "kept");
}
