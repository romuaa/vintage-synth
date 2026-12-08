// Independent review of B-7 (a session's information restored in one step; readers take the program counter first).
// The reader side: what the Save window remembers when it opens while a host restores sessions on its own thread.

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <atomic>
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

// Found by this review, not changed by B-7 (present on 4499586 too). A host's setCurrentProgram on its own thread is
// queued (requestProgram) and applied by the next poll on the message thread; it does not advance the counter. Until
// then currentIndex() reports the QUEUED slot while the name, sound and link are still the current program's. Save in
// place reads the counter, then currentIndex(), and stores the current sound into that slot: the edited program of
// slot 5 replaces the stored program of slot 7, and R25 does not stop it (the counter has not changed). The Save
// window likewise opens with slot 7 as the current slot. Hidden ([.]) because it documents the open bug B-8 and fails
// until B-8 is fixed; run it by name or with the tag [b8]. It carries no [ui] or [save] tag on purpose: Catch2 runs a
// hidden test that a tag filter names, so `[ui][save]` would pick it up. The change that fixes B-8 unhides it and
// gives it its tags back.
TEST_CASE ("B-7 review: Save in place while a host's program request is queued stores the sound into the requested slot", "[.][b8][b7-review-known-bug]")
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
    rig.set ("lower.vcf.cutoff", 0.37f); // the user's edit of program 5
    REQUIRE (pm.isModified());

    std::thread host ([&] { rig.proc.setCurrentProgram (7); }); // queued: not the message thread
    host.join();
    INFO ("currentIndex " << pm.currentIndex() << ", name \"" << pm.currentName() << "\"");

    if (auto* w = rig.openWindow())
    {
        CHECK (w->state().currentSlot == 5); // the window is about program 5
        w->cancel();
    }
    actions.save (rig.bar().getSaveButton()); // the user's Save (in place) before the next poll
    INFO ("messages: " << messages.joinIntoString (" | ") << "; errors: " << errors.joinIntoString (" | "));
    CHECK (pm.programName (7) == name7); // program 7 is not overwritten by program 5
}
