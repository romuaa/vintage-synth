// Independent review of B-8 (R31: a save addresses the slot of the current sound, not a host's queued program request).
// Sequences the change's own tests leave out: a Save window committed between the request and the poll, two requests,
// a request for the current slot, a detached program, the factory bank, a pending session bank, a host restore after
// the request, and what the host is told meanwhile. Two tests documented defects next to R31 (not fixed by B-8): the one
// of a state saved while a request is queued (B-9) is still hidden; the one of a user's pick (B-10) runs now, under R32,
// with the R32 tests of the editor's other entry points at the end of this file.
//
// Every host call runs on a thread of its own that is joined at once (the request is queued, never applied there); the
// poll is called by the test. No sleeps, no assertion on another thread's progress or on time.

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <cmath>
#include <functional>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;

namespace
{
constexpr int kBrowserPage = 6;

struct B8Rig : EditorRig
{
    TempDir temp;
    juce::StringArray messages, errors;
    B8Rig()
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        editor->setVisible (true);
        editor->selectPage (kBrowserPage, 0);
        tick();
        bar().getActions().setMessageHandler ([this] (const juce::String& t) { messages.add (t); });
        bar().getActions().setErrorHandler ([this] (const juce::String& t) { errors.add (t); });
    }
    presets::PresetManager& pm() { return proc.getPresets(); }
    presets::PresetBar& bar() { return editor->getBar(); }
    ui::BrowserPage& browser() { return editor->getBrowserPage(); }
    ui::SaveWindow* window() { return dynamic_cast<ui::SaveWindow*> (editor->getFrame().getDialog()); }
    ui::SaveWindow* openWindow()
    {
        bar().getActions().saveAs (bar().getSaveButton());
        return window();
    }
    juce::File bankFile() { return pm().getLocations().banks().getChildFile ("mine.vsbank"); }

    /** A host's setCurrentProgram from its own thread (queued), joined before it returns. */
    void hostRequests (int slot)
    {
        std::thread ([this, slot] { proc.setCurrentProgram (slot); }).join();
    }
    /** A host's setStateInformation from its own thread, joined before it returns. */
    void hostRestores (const juce::MemoryBlock& state)
    {
        std::thread ([this, &state] { proc.setStateInformation (state.getData(), static_cast<int> (state.getSize())); }).join();
    }
    juce::MemoryBlock hostSaves()
    {
        juce::MemoryBlock state;
        std::thread ([this, &state] { proc.getStateInformation (state); }).join();
        return state;
    }

    std::vector<float> slotValues (int slot)
    {
        std::vector<float> v;
        for (int i = 0; i < pm().getSchema().numParams(); ++i)
            v.push_back (pm().slotValue (slot, i));
        return v;
    }
    std::vector<float> soundValues()
    {
        std::vector<float> v;
        const auto& schema = pm().getSchema();
        for (int i = 0; i < schema.numParams(); ++i)
            v.push_back (proc.getState().getRawParameterValue (schema.spec (i).id)->load());
        return v;
    }
    /** Every non-excluded parameter equal within a normalised round trip of its range. */
    bool same (const std::vector<float>& a, const std::vector<float>& b)
    {
        const auto& schema = pm().getSchema();
        for (int i = 0; i < schema.numParams(); ++i)
        {
            const auto k = static_cast<size_t> (i);
            if (! schema.isExcluded (i) && std::abs (a[k] - b[k]) > 2.0e-6f * (schema.spec (i).hi - schema.spec (i).lo))
                return false;
        }
        return true;
    }
    int menuTick()
    {
        int slot = -1;
        for (const auto& g : bar().programMenuModel().groups)
            for (const auto& e : g.entries)
                if (e.ticked)
                    slot = e.slot;
        return slot;
    }
    bool barShows (int slot) { return bar().describe().contains ("  " + pm().positionName (slot) + "  "); }

    /** A user bank in Banks/, slot 5 chosen and edited. */
    void userBankWithSlot5Edited()
    {
        REQUIRE (vs::tsupport::adoptAsUserBank (pm(), bankFile(), "Mine").isEmpty());
        REQUIRE (pm().selectProgram (5));
        set ("lower.vcf.cutoff", 0.37f);
        REQUIRE (pm().isModified());
        tick();
    }
    /** Everything the editor and the host show agrees that `slot` of the user bank is current and unmodified. */
    void checkAllShow (int slot)
    {
        INFO ("bar: " << bar().describe() << "; current line: " << browser().currentLineText());
        CHECK (pm().linkedIndex() == slot);
        CHECK (pm().currentIndex() == slot);
        CHECK (proc.getCurrentProgram() == slot);
        CHECK_FALSE (pm().isDetached());
        CHECK_FALSE (pm().isModified());
        CHECK (pm().currentName() == pm().programName (slot));
        CHECK (proc.getProgramName (proc.getCurrentProgram()) == pm().currentName());
        CHECK (barShows (slot));
        CHECK (menuTick() == slot);
        CHECK (browser().getGrid().current() == slot);
        CHECK (browser().selectedSlot() == slot);
        CHECK (browser().currentLineText().contains (pm().positionName (slot)));
        CHECK (same (soundValues(), slotValues (slot)));
    }
};
} // namespace

// Item (b) of the review: the Save window is open when the host's request arrives (or is opened after it), and Save is
// pressed before the poll. It stores into slot 5, the slot of the sound (the slot its question is about),
// program 7 is untouched in memory and on disk, and the poll then applies program 7 over the just-saved 5 with every
// display and the host agreeing.
TEST_CASE ("B-8 review: a Save window committed between a host's program request and the poll stores into the slot of the current sound and the request then wins everywhere", "[ui][save][stale][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    const auto name5 = pm.currentName();
    const auto name7 = pm.programName (7);
    REQUIRE (name5 != name7);
    const auto stored7 = rig.slotValues (7);
    const auto edited = rig.soundValues();

    // Another instance stored into slot 5 meanwhile, so Save asks, and its Replace goes into that slot.
    {
        PresetRig other;
        REQUIRE (other.presets().loadBankFile (rig.bankFile()).isEmpty());
        REQUIRE (other.presets().selectProgram (5));
        REQUIRE (other.presets().storeInBank (5, "Theirs").isEmpty());
    }
    const auto openWindow = [&rig] {
        rig.bar().getActions().save (rig.bar().getSaveButton());
        return rig.window();
    };
    ui::SaveWindow* w = nullptr;
    SECTION ("opened before the request")
    {
        w = openWindow();
        REQUIRE (w != nullptr);
        rig.hostRequests (7);
    }
    SECTION ("opened after the request")
    {
        rig.hostRequests (7);
        w = openWindow();
        REQUIRE (w != nullptr);
    }
    REQUIRE (pm.currentIndex() == 7);
    REQUIRE (pm.linkedIndex() == 5);
    CHECK (w->question().slot == 5);
    CHECK (w->targetText().contains (pm.positionName (5)));
    w->chooseReplace (true);
    w->commit();
    rig.tick();
    INFO ("messages: " << rig.messages.joinIntoString (" | ") << "; errors: " << rig.errors.joinIntoString (" | "));
    CHECK (rig.errors.isEmpty());
    REQUIRE (rig.messages.size() == 1);
    CHECK (rig.messages[0] == juce::String (ui::model::savedReplacing (name5.toStdString(), { pm.positionName (5).toStdString(), false, "Mine" }, "Theirs")));
    CHECK (rig.same (rig.slotValues (5), edited));
    CHECK (rig.same (rig.slotValues (7), stored7));
    CHECK (pm.programName (7) == name7);
    {
        std::string data;
        REQUIRE (presets::readPresetFile (rig.bankFile(), pm.getSchema().instrument().fileCap(), true, data).isEmpty());
        const auto onDisk = presets::parseBank (pm.getSchema(), data);
        REQUIRE (onDisk.ok);
        CHECK (onDisk.value.programs[7].meta.name == name7);
        CHECK (rig.same (onDisk.value.programs[7].values, stored7));
        CHECK (rig.same (onDisk.value.programs[5].values, edited));
    }
    // Until the poll: the saved program 5 is current for the editor, program 7 for the host.
    CHECK (rig.barShows (5));
    CHECK (rig.browser().getGrid().current() == 5);
    CHECK_FALSE (pm.isModified());
    CHECK (rig.proc.getCurrentProgram() == 7);

    pm.pollRequests();
    rig.tick();
    rig.checkAllShow (7);
    CHECK (rig.same (rig.soundValues(), stored7));
}

// Item (g): two requests queued before a poll. The host sees the last one, Save in place still goes to slot 5, and the
// poll applies only the last request; neither requested slot is written.
TEST_CASE ("B-8 review: two host program requests queued in a row leave Save in place on the slot of the current sound and the poll applies the last", "[ui][save][stale][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    const auto stored7 = rig.slotValues (7), stored9 = rig.slotValues (9);
    const auto edited = rig.soundValues();
    rig.hostRequests (7);
    rig.hostRequests (9);
    CHECK (rig.proc.getCurrentProgram() == 9);
    CHECK (pm.linkedIndex() == 5);
    rig.bar().getActions().save (rig.bar().getSaveButton());
    INFO ("messages: " << rig.messages.joinIntoString (" | ") << "; errors: " << rig.errors.joinIntoString (" | "));
    CHECK (rig.errors.isEmpty());
    CHECK (rig.messages.joinIntoString (" | ").contains (" into " + pm.positionName (5) + " of \"Mine\""));
    CHECK (rig.same (rig.slotValues (5), edited));
    CHECK (rig.same (rig.slotValues (7), stored7));
    CHECK (rig.same (rig.slotValues (9), stored9));
    pm.pollRequests();
    rig.tick();
    rig.checkAllShow (9);
}

// Item (h): the host asks for the slot that is already current. Save in place stores the edit there; the poll reloads
// that slot, which now holds the edit: the sound stays, unmodified. Without a save the poll reloads the stored program
// (the host asked for it), and the edit is gone: that is the host's program change, not a save.
TEST_CASE ("B-8 review: a host request for the slot that is already current keeps a Save in place and reloads the slot at the poll", "[ui][save][stale][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    const auto stored5 = rig.slotValues (5);
    const auto edited = rig.soundValues();
    rig.hostRequests (5);
    CHECK (pm.currentIndex() == 5);
    CHECK (pm.linkedIndex() == 5);
    SECTION ("saved before the poll")
    {
        rig.bar().getActions().save (rig.bar().getSaveButton());
        CHECK (rig.errors.isEmpty());
        CHECK (rig.same (rig.slotValues (5), edited));
        pm.pollRequests();
        rig.tick();
        rig.checkAllShow (5);
        CHECK (rig.same (rig.soundValues(), edited));
    }
    SECTION ("not saved")
    {
        pm.pollRequests();
        rig.tick();
        rig.checkAllShow (5);
        CHECK (rig.same (rig.soundValues(), stored5));
    }
}

// Items (c) and (d): a program in no slot, and the factory bank. Save does not store in place but opens the Save window,
// for a new program in User; Init leaves no slot.
// Nothing is written anywhere until the window's Save, and no factory program changes. Init is the later action and
// drops the request (R32, B-10; until then the poll applied it over Init).
TEST_CASE ("B-8 review: with a host request queued a detached program or a factory program opens the Save window and Init leaves no slot and drops the request", "[ui][save][stale][r31][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    bool expectUserBank = false;
    SECTION ("detached in a user bank")
    {
        REQUIRE (pm.selectProgram (5));
        rig.set ("lower.vcf.cutoff", 0.37f);
        REQUIRE (vs::tsupport::adoptAsUserBank (pm, rig.bankFile(), "Mine").isEmpty()); // a changed sound stays, unlinked (R8)
        REQUIRE (pm.isDetached());
        expectUserBank = true;
    }
    SECTION ("factory bank")
    {
        REQUIRE (pm.selectProgram (5));
        rig.set ("lower.vcf.cutoff", 0.37f);
        REQUIRE_FALSE (pm.isDetached());
    }
    const auto stored7 = rig.slotValues (7);
    const auto fileBefore = rig.bankFile().existsAsFile() ? rig.bankFile().loadFileAsString() : juce::String();
    rig.tick();
    rig.hostRequests (7);
    REQUIRE (pm.currentIndex() == 7);
    rig.tick();
    CHECK_FALSE (rig.barShows (7));

    rig.bar().getActions().save (rig.bar().getSaveButton());
    auto* w = rig.window();
    REQUIRE (w != nullptr); // not stored in place
    CHECK (w->state().userBank == expectUserBank);
    CHECK_FALSE ((w->state().linked && w->state().currentSlot == 7));
    CHECK (w->ask() == ui::model::SaveAsk::NewProgram);
    w->cancel();
    CHECK (rig.messages.isEmpty());
    CHECK (rig.errors.isEmpty());
    CHECK (rig.same (rig.slotValues (7), stored7));
    CHECK ((rig.bankFile().existsAsFile() ? rig.bankFile().loadFileAsString() : juce::String()) == fileBefore);

    pm.initialise();
    CHECK (pm.isDetached()); // factory: D4; detached: stays in no slot
    CHECK (pm.currentName() == "Init");
    CHECK (rig.proc.getCurrentProgram() == 0); // a program in no slot reports 0; the request is gone (R32)
    pm.pollRequests();
    rig.tick();
    CHECK (pm.isDetached());
    CHECK (pm.currentName() == "Init");
    CHECK (rig.proc.getCurrentProgram() == 0);
    CHECK_FALSE (rig.barShows (7));
}

// Item (e): the session's user bank is still pending (restored, not yet looked up) when the host's request arrives.
// Save does not store in place (the bank is not read yet); Init is in no slot (R7) and drops
// the request (R32, B-10; until then the poll applied it in the found bank). The poll finds the bank and applies nothing.
TEST_CASE ("B-8 review: with the session's bank pending and a host request queued Init is in no slot and drops the request and the poll finds the bank", "[ui][save][stale][r31][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    const auto session = rig.hostSaves();
    rig.hostRestores (session);
    REQUIRE (pm.bankStatus() == presets::BankStatus::Pending);
    REQUIRE (pm.linkedIndex() == 5);
    REQUIRE_FALSE (pm.isDetached());
    rig.hostRequests (7);
    REQUIRE (pm.currentIndex() == 7);
    rig.tick();
    CHECK (rig.barShows (5));

    rig.bar().getActions().save (rig.bar().getSaveButton());
    auto* w = rig.window();
    REQUIRE (w != nullptr); // a pending bank is not stored into in place
    w->cancel();

    pm.initialise();
    CHECK (pm.isDetached());
    CHECK (pm.currentName() == "Init");

    CHECK (rig.proc.getCurrentProgram() == 0);

    pm.pollRequests();
    rig.tick();
    CHECK (pm.bankStatus() == presets::BankStatus::User);
    CHECK (pm.bankName() == "Mine");
    CHECK (pm.isDetached());
    CHECK (pm.currentName() == "Init");
    CHECK (pm.isModified());
    CHECK (rig.proc.getCurrentProgram() == 0);
    INFO ("bar: " << rig.bar().describe() << "; current line: " << rig.browser().currentLineText());
    CHECK (rig.bar().describe().contains ("  --  Init"));
    CHECK (rig.menuTick() == -1);
    CHECK (rig.browser().getGrid().current() == -1);
    CHECK (rig.browser().currentLineText().contains ("in no slot"));
}

// Item (i): a host restores a session on its own thread after its program request and before the poll. The restore is
// the later of the two and replaces the program: the request is dropped (the host is told the restored program), a save
// that read the counter before the restore is refused (R25), and the poll applies nothing more.
TEST_CASE ("B-8 review: a host restore after a queued program request drops the request and refuses a save begun before it", "[ui][save][stale][epoch][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, rig.bankFile(), "Mine").isEmpty());
    REQUIRE (pm.selectProgram (3));
    const auto session = rig.hostSaves(); // slot 3, unmodified
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.37f);
    const auto stored5 = rig.slotValues (5), stored7 = rig.slotValues (7);
    const auto epoch = pm.programEpoch();

    rig.hostRequests (7);
    rig.hostRestores (session);
    CHECK (pm.currentIndex() == 3);
    CHECK (rig.proc.getCurrentProgram() == 3);
    CHECK (pm.linkedIndex() == 3);
    CHECK (pm.storeInBank (pm.linkedIndex(), {}, epoch) == juce::String (presets::kProgramChangedNothingSaved));
    pm.pollRequests(); // finds the session's bank; no program request is left
    rig.tick();
    rig.checkAllShow (3);
    CHECK (rig.same (rig.slotValues (5), stored5));
    CHECK (rig.same (rig.slotValues (7), stored7));
}

// Item (l): what the host reads between its request and the poll. It is told the program it asked for, with that
// program's name from its list; the plugin's own name for the sound (bar, Browser) is still the current program's.
TEST_CASE ("B-8 review: between a host's program request and the poll the host reads the requested program and its name", "[presets][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    const auto name5 = pm.currentName();
    rig.hostRequests (7);
    int seen = -1;
    juce::String seenName;
    int count = 0;
    std::thread ([&] {
        seen = rig.proc.getCurrentProgram();
        seenName = rig.proc.getProgramName (seen);
        count = rig.proc.getNumPrograms();
    }).join();
    CHECK (seen == 7);
    CHECK (seenName == pm.programName (7));
    CHECK (count == pm.bankSize());
    CHECK (pm.currentName() == name5);
    rig.tick();
    CHECK (rig.bar().describe().contains (name5));
}

// Hidden: documents a defect next to R31, not fixed by B-8 (review of B-8, item 7a). A host that saves its state
// between its program request and the poll gets the OLD program in the state (createSessionInfo writes the applied
// slot, name, flag and parameters; the queued request is not recorded). The running instance then applies the request,
// and the host believes program 7 is current; reopening that state gives the edited program 5 instead. The assertions
// state the behaviour the review proposes (the state written while a request is queued reopens on the program the host
// was told). Fails until that is fixed; run it with the tag [b8-review-state-while-queued].
TEST_CASE ("B-8 review: a state a host saves between its program request and the poll reopens on the program the host was told", "[.][b8-review-state-while-queued]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    rig.hostRequests (7);
    const auto session = rig.hostSaves(); // the host saves its project now; it was told program 7
    pm.pollRequests();
    REQUIRE (pm.linkedIndex() == 7);
    rig.hostRestores (session); // the project reopened (or the host's undo of a later change)
    pm.pollRequests();
    rig.tick();
    CHECK (rig.proc.getCurrentProgram() == 7);
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.currentName() == pm.programName (7));
}

// R32 (bug B-10, found by the review of B-8, item 7b). Until the fix, a program the user picked in the editor (or
// stepped to with next/previous) while a host's request was queued was applied, then replaced by the older host request
// at the next poll, about 30 ms later; between the two the host was told the requested program while the editor showed
// the user's, and next stepped from the requested slot. Now the later action wins: the user's choice drops the request,
// the host is told the user's program at once, next steps from the slot the editor shows, and the poll applies nothing.
TEST_CASE ("R32: a program the user picks in the Browser or with next while a host's program request is queued stays and the host is told it", "[ui][save][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    rig.userBankWithSlot5Edited();
    rig.hostRequests (7);
    int expected = -1;
    SECTION ("picked in the Browser")
    {
        rig.browser().selectSlot (3);
        rig.browser().loadSelected();
        expected = 3;
    }
    SECTION ("next")
    {
        pm.selectNext();
        expected = 6; // from slot 5, which the editor shows; not 8, the step from the requested 7
        CHECK (pm.linkedIndex() == expected);
    }
    CHECK (rig.proc.getCurrentProgram() == expected); // what the host is told right after the user's choice
    pm.pollRequests();
    rig.tick();
    CHECK (pm.linkedIndex() == expected);
    CHECK (rig.proc.getCurrentProgram() == expected);
}

// ---- R32 (bug B-10) at the editor's other entry points ----
// The manager's half is in tests/preset_unit/PresetSaveRulesTests.cpp; these go through the editor's own controls (the
// bar's program menu, its previous and next buttons, "New blank program" with its question, the Browser's bank menu
// and a bank file loaded from it), so a caller that bypassed the manager's drop would fail here.
namespace
{
/** The answers the editor's dialogs get: a discard question answered at once (or kept open), a file chosen. */
struct Answers
{
    std::optional<bool> discard { true }; // empty: the question stays open, its callback is kept
    std::vector<std::function<void (bool)>> pending;
    int questions = 0;
    juce::File file;
    std::vector<std::function<void (int)>> menus;
    void install (presets::PresetActions& a)
    {
        a.setDiscardAsker ([this] (const juce::String&, std::function<void (bool)> answer) {
            ++questions;
            if (discard.has_value())
                answer (*discard);
            else
                pending.push_back (std::move (answer));
        });
        a.setFileSource ([this] (const presets::PresetActions::FileRequest&, std::function<void (const juce::File&)> done) {
            if (file != juce::File())
                done (file);
        });
        a.setMenuRunner ([this] (juce::PopupMenu, juce::Component&, std::function<void (int)> done) { menus.push_back (std::move (done)); });
    }
};

/** The bar's button with this text ("<" previous, ">" next). */
juce::Button* barButton (presets::PresetBar& bar, const juce::String& text)
{
    for (auto* c : bar.getChildren())
        if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getButtonText() == text)
            return b;
    return nullptr;
}
} // namespace

TEST_CASE ("R32: a program chosen in the bar's menu or with its previous and next buttons while a host's request is queued stays and the host is told it", "[ui][save][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    Answers answers;
    answers.install (rig.bar().getActions());
    rig.userBankWithSlot5Edited();
    rig.hostRequests (9);
    REQUIRE (rig.proc.getCurrentProgram() == 9);
    int expected = -1;
    SECTION ("the program menu")
    {
        rig.bar().showProgramMenu();
        REQUIRE (answers.menus.size() == 1);
        answers.menus[0] (3 + 1); // a slot + 1
        expected = 3;
    }
    SECTION ("next")
    {
        auto* b = barButton (rig.bar(), ">");
        REQUIRE (b != nullptr);
        b->onClick();
        expected = 6; // from slot 5, which the bar shows; not 10
    }
    SECTION ("previous")
    {
        auto* b = barButton (rig.bar(), "<");
        REQUIRE (b != nullptr);
        b->onClick();
        expected = 4; // not 8
    }
    rig.tick();
    CHECK (rig.proc.getCurrentProgram() == expected);
    CHECK (rig.barShows (expected));
    pm.pollRequests();
    rig.tick();
    rig.checkAllShow (expected);
}

// The first section fails on the unfixed code; the other two guard what must not change (they passed there too): "keep"
// drops nothing (R24), and a request applied while the question is open closes it (R25).
TEST_CASE ("R32: New blank program while a host's request is queued drops it when the program is replaced and not when the question is kept", "[ui][save][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    Answers answers;
    answers.install (rig.browser().getActions());
    rig.userBankWithSlot5Edited();
    rig.hostRequests (9);
    SECTION ("answered discard: Init stays")
    {
        rig.browser().getInitButton().onClick();
        CHECK (answers.questions == 1);
        CHECK (pm.currentName() == "Init");
        CHECK (rig.proc.getCurrentProgram() == 0); // in no slot (R7)
        pm.pollRequests();
        rig.tick();
        CHECK (pm.currentName() == "Init");
        CHECK (pm.isDetached());
        CHECK (pm.isModified());
        CHECK (rig.proc.getCurrentProgram() == 0);
        CHECK (rig.bar().describe().contains ("  --  Init"));
    }
    SECTION ("answered keep: the request is applied by the poll")
    {
        answers.discard = false;
        rig.browser().getInitButton().onClick();
        CHECK (answers.questions == 1);
        CHECK (rig.proc.getCurrentProgram() == 9);
        pm.pollRequests();
        rig.tick();
        rig.checkAllShow (9);
    }
    SECTION ("the poll applies the request while the question is open: the question closes and a late Discard does nothing (R25)")
    {
        answers.discard.reset();
        rig.browser().getInitButton().onClick();
        REQUIRE (answers.pending.size() == 1);
        CHECK (rig.proc.getCurrentProgram() == 9); // asking drops nothing
        pm.pollRequests();
        rig.tick();
        CHECK_FALSE (rig.browser().getActions().isAsking());
        answers.pending[0] (true);
        rig.tick();
        rig.checkAllShow (9);
    }
}

// The sections that replace the sound fail on the unfixed code; the two that keep it guard that nothing is dropped then
// (they passed there too).
TEST_CASE ("R32: the Browser's bank menu while a host's request is queued drops it when the sound is replaced and keeps it when the sound is kept", "[ui][save][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    Answers answers;
    answers.install (rig.browser().getActions());
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, rig.bankFile(), "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    rig.tick();
    SECTION ("Factory with an unchanged program: its first program is loaded and the request dropped")
    {
        rig.hostRequests (9);
        rig.browser().chooseBank (1);
        pm.pollRequests();
        rig.tick();
        CHECK (pm.isFactoryBank());
        CHECK (pm.linkedIndex() == 0);
        CHECK_FALSE (pm.isDetached());
        CHECK (rig.proc.getCurrentProgram() == 0);
        CHECK (pm.currentName() == pm.programName (0));
    }
    SECTION ("Factory with a changed program: the sound is kept, so the request stays and the poll applies it")
    {
        rig.set ("lower.vcf.cutoff", 0.37f);
        rig.hostRequests (9);
        rig.browser().chooseBank (1);
        REQUIRE (pm.isDetached());
        CHECK (rig.proc.getCurrentProgram() == 9);
        pm.pollRequests();
        rig.tick();
        CHECK (pm.linkedIndex() == 9);
        CHECK_FALSE (pm.isDetached());
    }
    SECTION ("a bank file loaded after Discard: its first program stays")
    {
        rig.set ("lower.vcf.cutoff", 0.37f);
        rig.hostRequests (9);
        answers.file = rig.bankFile();
        rig.browser().chooseBank (3);
        CHECK (answers.questions == 1);
        pm.pollRequests();
        rig.tick();
        rig.checkAllShow (0);
    }
    SECTION ("a bank file kept: nothing is loaded and the poll applies the request")
    {
        rig.set ("lower.vcf.cutoff", 0.37f);
        rig.hostRequests (9);
        answers.file = rig.bankFile();
        answers.discard = false;
        rig.browser().chooseBank (3);
        CHECK (answers.questions == 1);
        pm.pollRequests();
        rig.tick();
        rig.checkAllShow (9);
    }
}

// ---- Independent review of B-10 (R32): the Browser's switch to the factory bank ----
namespace
{
/** Runs `during` once, from the first program notification the processor sends after it is set. */
struct ProgramNotice final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::function<void()> during;
    explicit ProgramNotice (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~ProgramNotice() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (details.programChanged && during)
            std::exchange (during, nullptr)();
    }
};
} // namespace

// R32 (found by the review of B-10): the request is dropped once, before the replacement starts, also when it begins
// with a bank switch. Until the fix the Browser's "Factory" with an unchanged program called setBank (which replaces the
// bank, advances the program counter and notifies the host) and only then selectProgram (0), which dropped: a request a
// host stored from another thread during the bank switch's notification, newer than the user's choice, was lost. Now
// one manager call (showFactoryBankFirstProgram) drops before the switch, as loadBankFile does, and the poll applies it.
TEST_CASE ("R32: a host request stored during the Browser's switch to the factory bank is applied by the poll", "[ui][save][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, rig.bankFile(), "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    rig.tick();
    rig.hostRequests (7); // queued before the user's choice: dropped
    ProgramNotice notice (rig.proc);
    notice.during = [&rig] { rig.hostRequests (9); }; // the first notification is setBank's
    rig.browser().chooseBank (1);
    REQUIRE (notice.during == nullptr);
    CHECK (pm.isFactoryBank());
    CHECK (pm.currentIndex() == 9);
    pm.pollRequests();
    rig.tick();
    CHECK (pm.linkedIndex() == 9);
    CHECK (pm.currentName() == pm.programName (9));
}

// R32 with a MIDI Program Change in the Browser's "Factory": with an unchanged program the switch replaces the sound and
// drops a pending Program Change (fails on the code before the MIDI drop); with a changed program the sound is kept and
// the poll applies it (a guard: passed there too).
TEST_CASE ("R32: a pending MIDI program change is dropped by the Browser's switch to the factory bank only when it replaces the sound", "[ui][save][r32]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B8Rig rig;
    auto& pm = rig.pm();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, rig.bankFile(), "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    rig.tick();
    int expected = -1;
    SECTION ("an unchanged program: the factory bank's first program stays")
    {
        std::thread ([&pm] { pm.getGate().postMidiProgram (9); }).join();
        rig.browser().chooseBank (1);
        expected = 0;
    }
    SECTION ("a changed program is kept: the poll applies the Program Change")
    {
        rig.set ("lower.vcf.cutoff", 0.37f);
        std::thread ([&pm] { pm.getGate().postMidiProgram (9); }).join();
        rig.browser().chooseBank (1);
        REQUIRE (pm.isDetached());
        expected = 9;
    }
    pm.pollRequests();
    rig.tick();
    CHECK (pm.isFactoryBank());
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == expected);
    CHECK (pm.currentName() == pm.programName (expected));
    CHECK (rig.proc.getCurrentProgram() == expected);
}
