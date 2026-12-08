// Independent review of B-7 (a session's information restored in one step; readers take the program counter first).
// The reader side: what the Save window remembers when it opens while a host restores sessions on its own thread.

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <random>
#include <thread>
#include <vector>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;

namespace
{
constexpr int kBrowserPage = 6;

struct B7Rig : EditorRig
{
    TempDir temp;
    B7Rig()
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        editor->setVisible (true);
        editor->selectPage (kBrowserPage, 0);
        tick();
    }
    presets::PresetManager& pm() { return proc.getPresets(); }
    presets::PresetBar& bar() { return editor->getBar(); }
    ui::SaveWindow* openWindow()
    {
        bar().getActions().saveAs (bar().getSaveButton());
        return dynamic_cast<ui::SaveWindow*> (editor->getFrame().getDialog());
    }
};

/** Stops the host thread and joins it on every way out (a failed REQUIRE throws). */
struct StopAndJoin
{
    std::thread& thread;
    std::atomic<bool>& stop;
    ~StopAndJoin()
    {
        stop.store (true);
        if (thread.joinable())
            thread.join();
    }
};
} // namespace

// A host thread restores two sessions' information alternately (restoreSessionInfo under writerLock(), as the shell's
// second step; each advances the counter by exactly one, so (counter - start) odd is B, even is A), pausing a random
// 0 to 0.4 ms between restores. Meanwhile the message thread opens the Save window again and again. A window whose
// counter is still the manager's right after it opened (so its commit would pass R25's check) must show the program
// of that counter: its name, slot and bank. On a correct reader no kept window can be wrong whatever the timing: the
// window reads the counter first and everything else after it, and the manager advances the counter last in the one
// `lock` scope that changes the rest, so a later restore's name always comes with a changed counter (the window's
// reads that take `lock` after its lock-free reads of the slot wait for any restore under way to finish). A reader
// that reads the counter LAST (the window before B-7) keeps one session's counter with the other's name whenever a
// restore completes during its reads. Whether a run hits that depends on the scheduler: not certain, never a false
// alarm on correct code. On the review's 18-core Mac it failed 34 of 40 runs with the Save window of 4499586 and 37 of
// 40 with that of b1b44d8 (the manager fixed, the window still reading the counter last); 0 of 40 on 5726ab5. No
// assertion on progress or time: the host thread is stopped when the windows are done.
TEST_CASE ("B-7 review: a Save window opened while a host restores sessions on its own thread never holds a counter with another session's name, slot or bank", "[ui][save][stale][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B7Rig rig;
    auto& pm = rig.pm();

    // Session A: factory slot 0, linked. Session B: a user bank (pending once restored), slot 9, another name.
    pm.setBank ({}, juce::File());
    REQUIRE (pm.selectProgram (0));
    const auto infoA = pm.createSessionInfo();
    const auto nameA = pm.currentName();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, pm.getLocations().banks().getChildFile ("Session.vsbank"), "Session Bank").isEmpty());
    REQUIRE (pm.selectProgram (9));
    const auto infoB = pm.createSessionInfo();
    const auto nameB = pm.currentName();
    REQUIRE (nameA != nameB);

    const auto restore = [&pm] (const juce::ValueTree& info) {
        const juce::ScopedLock w (pm.writerLock());
        pm.restoreSessionInfo (info);
    };
    restore (infoA);
    const auto bankNameA = pm.bankName();
    restore (infoB);
    REQUIRE (pm.bankName() == "Session Bank");
    restore (infoA);
    REQUIRE (pm.currentName() == nameA);
    const auto start = pm.programEpoch();

    constexpr int kWindows = 600;
    std::atomic<bool> stop { false };
    std::atomic<std::uint32_t> restoresDone { 0 };
    int kept = 0, wrong = 0;
    juce::String firstWrong;
    {
        std::thread host ([&] {
            std::minstd_rand rng (7u);
            std::uniform_int_distribution<int> pauseUs (0, 400);
            for (std::uint32_t k = 1; ! stop.load(); ++k)
            {
                restore ((k & 1u) != 0 ? infoB : infoA);
                restoresDone.store (k);
                std::this_thread::sleep_for (std::chrono::microseconds (pauseUs (rng)));
            }
        });
        const StopAndJoin joiner { host, stop };
        for (int i = 0; i < kWindows; ++i)
        {
            auto* w = rig.openWindow();
            REQUIRE (w != nullptr);
            const auto opened = w->openedForEpoch();
            const auto st = w->state(); // a copy: the window is closed below
            const bool stillCurrent = pm.programEpoch() == opened;
            w->cancel();
            if (! stillCurrent)
                continue; // a restore came after the window's counter: its commit is refused (R25)
            ++kept;
            const bool isB = ((opened - start) & 1u) != 0;
            const bool right = st.programName == (isB ? nameB : nameA).toStdString() && st.currentSlot == (isB ? 9 : 0)
                               && st.bankName == (isB ? juce::String ("Session Bank") : bankNameA).toStdString() && st.linked && ! st.userBank;
            if (right)
                continue;
            if (wrong++ == 0)
                firstWrong = "counter +" + juce::String (opened - start) + " with \"" + juce::String (st.programName) + "\", slot "
                             + juce::String (st.currentSlot) + ", bank \"" + juce::String (st.bankName) + "\"";
        }
    } // the host thread stopped and joined
    INFO ("restores: " << restoresDone.load() << "; windows kept: " << kept << " of " << kWindows << ", wrong: " << wrong
                       << (firstWrong.isEmpty() ? juce::String() : "; first wrong: " + firstWrong));
    CHECK (wrong == 0);
}

// B-8 (found by the review of B-7; present on 4499586 and in 0.10.0). A host's setCurrentProgram on its own thread is
// queued (requestProgram) and applied by the next poll on the message thread; it does not advance the counter. Until
// then currentIndex() reports the QUEUED slot (the host must see the program it asked for) while the name, sound and
// link are still the current program's. Save in place used currentIndex() and stored the edited program of slot 5 into
// slot 7, and R25 did not stop it (the counter had not changed). R31: a save addresses the slot of the current sound
// (linkedIndex()), so the sound goes into slot 5, program 7 is untouched, and the request is still applied by the poll.
TEST_CASE ("R31: Save in place while a host's program request is queued stores the sound into the slot of the current sound and leaves the requested program untouched", "[ui][save][stale][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B7Rig rig;
    auto& pm = rig.pm();
    auto& actions = rig.bar().getActions();
    juce::StringArray messages, errors;
    actions.setMessageHandler ([&] (const juce::String& t) { messages.add (t); });
    actions.setErrorHandler ([&] (const juce::String& e) { errors.add (e); });
    const auto file = pm.getLocations().banks().getChildFile ("mine.vsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    const auto name5 = pm.currentName();
    const auto name7 = pm.programName (7);
    REQUIRE (name5 != name7);
    const auto& schema = pm.getSchema();
    std::vector<float> stored7;
    for (int i = 0; i < schema.numParams(); ++i)
        stored7.push_back (pm.slotValue (7, i));
    rig.set ("lower.vcf.cutoff", 0.37f); // the user's edit of program 5
    REQUIRE (pm.isModified());
    int cutoff = -1;
    for (int i = 0; i < schema.numParams(); ++i)
        if (schema.spec (i).id == juce::String ("lower.vcf.cutoff"))
            cutoff = i;
    REQUIRE (cutoff >= 0);
    const float edited = rig.proc.getState().getRawParameterValue ("lower.vcf.cutoff")->load();

    std::thread host ([&] { rig.proc.setCurrentProgram (7); }); // queued: not the message thread
    host.join();
    REQUIRE (pm.currentIndex() == 7); // the host sees the program it asked for
    REQUIRE (pm.linkedIndex() == 5);

    actions.save (rig.bar().getSaveButton()); // the user's Save (in place) before the next poll
    INFO ("messages: " << messages.joinIntoString (" | ") << "; errors: " << errors.joinIntoString (" | "));
    CHECK (errors.isEmpty());
    CHECK (messages.size() == 1);
    CHECK (messages.joinIntoString (" | ").contains (" into " + pm.positionName (5) + " of your bank"));
    CHECK_FALSE (messages.joinIntoString (" | ").contains (" into " + pm.positionName (7) + " "));
    CHECK (pm.programName (5) == name5);
    // Within a normalised round trip of the parameter's range (the bank shown is the file as read back).
    const auto close = [&schema] (int i, float a, float b) { return std::abs (a - b) <= 2.0e-6f * (schema.spec (i).hi - schema.spec (i).lo); };
    CHECK (close (cutoff, pm.slotValue (5, cutoff), edited));
    CHECK (pm.programName (7) == name7); // program 7 is not overwritten by program 5
    bool same7 = true;
    for (int i = 0; i < schema.numParams(); ++i)
        same7 = same7 && close (i, pm.slotValue (7, i), stored7[static_cast<size_t> (i)]);
    CHECK (same7);

    // The request is still applied: program 7, as stored, unmodified.
    rig.tick();
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.currentIndex() == 7);
    CHECK (pm.currentName() == name7);
    CHECK_FALSE (pm.isModified());
}

// R31 for the Save window: opened while a host's request is queued, its "your bank" slot and its Replaces text are about
// the slot of the current sound. When the request is applied while it is open, the program has changed: the window
// closes with R25's message and nothing is saved.
TEST_CASE ("R31: a Save window opened while a host's program request is queued names the slot of the current sound and closes when the request is applied", "[ui][save][stale][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B7Rig rig;
    auto& pm = rig.pm();
    auto& actions = rig.bar().getActions();
    juce::StringArray messages;
    actions.setMessageHandler ([&] (const juce::String& t) { messages.add (t); });
    const auto file = pm.getLocations().banks().getChildFile ("mine.vsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    const auto name5 = pm.currentName();
    rig.set ("lower.vcf.cutoff", 0.37f);
    const auto fileBefore = file.loadFileAsString();

    std::thread host ([&] { rig.proc.setCurrentProgram (7); });
    host.join();
    REQUIRE (pm.currentIndex() == 7);

    auto* w = rig.openWindow();
    REQUIRE (w != nullptr);
    CHECK (w->state().currentSlot == 5);
    CHECK (w->place() == ui::model::SavePlace::YourBank);
    CHECK (w->slot() == 5);
    CHECK (w->replacesText() == "Replaces " + pm.positionName (5) + " \"" + name5 + "\"");

    pm.pollRequests(); // the request is applied while the window is open: the program changed (R25)
    rig.tick();
    CHECK_FALSE (rig.editor->getFrame().isDialogOpen());
    CHECK (messages.contains (ui::model::kProgramChanged));
    CHECK (file.loadFileAsString() == fileBefore);
    CHECK (pm.currentIndex() == 7);
    CHECK (pm.linkedIndex() == 7);
}

// R31 for the displays that pair a slot with the current program's name and modified flag: while a host's request is
// queued the name and flag are still the current program's, so the bar's position, its menu's tick, the Browser's
// current mark and its Current program line show that program's slot; once the request is applied they all move.
TEST_CASE ("R31: while a host's program request is queued the bar and the Browser show the slot of the current sound", "[ui][save][stale][r31]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    B7Rig rig;
    auto& pm = rig.pm();
    auto& page = rig.editor->getBrowserPage();
    const auto file = pm.getLocations().banks().getChildFile ("mine.vsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.37f);
    rig.tick();
    const auto ticked = [&rig] {
        int slot = -1;
        for (const auto& g : rig.bar().programMenuModel().groups)
            for (const auto& e : g.entries)
                if (e.ticked)
                    slot = e.slot;
        return slot;
    };
    const auto pos5 = pm.positionName (5), pos7 = pm.positionName (7);
    REQUIRE (rig.bar().describe().contains ("  " + pos5 + "  "));

    std::thread host ([&] { rig.proc.setCurrentProgram (7); });
    host.join();
    REQUIRE (pm.currentIndex() == 7);
    page.selectSlot (3); // a change of the Browser's own selection refreshes its state
    rig.tick();
    INFO ("bar: " << rig.bar().describe() << "; current line: " << page.currentLineText());
    CHECK (rig.bar().describe().contains ("  " + pos5 + "  "));
    CHECK_FALSE (rig.bar().describe().contains ("  " + pos7 + "  "));
    CHECK (ticked() == 5);
    CHECK (page.getGrid().current() == 5);
    CHECK (page.currentLineText().contains (pos5));
    CHECK_FALSE (page.currentLineText().contains (pos7));

    pm.pollRequests(); // applied: the program changed, every display follows
    rig.tick();
    CHECK (rig.bar().describe().contains ("  " + pos7 + "  "));
    CHECK (ticked() == 7);
    CHECK (page.getGrid().current() == 7);
    CHECK (page.selectedSlot() == 7);
    CHECK (page.currentLineText().contains (pos7));
}
