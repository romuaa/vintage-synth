// Independent review of R34 (docs/ui/save-design.md; bugs B-13, B-14). Cases the author's tests do not reach: a restore
// made on the message thread itself from inside the poll, and two defects of the same family that R34's fix leaves
// (fixed since: a restore nested in an apply on the same thread, B-12; "New blank program" reading its slot before the restore).

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PresetTestHelpers.h"
#include "../support/UserBank.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
juce::File reviewBankFile (PresetRig& rig, const juce::String& name) { return (rig.temp / "Banks").getChildFile (name + ".vsbank"); }

std::vector<float> reviewSlotValues (PresetRig& rig, int slot)
{
    std::vector<float> v;
    for (int i = 0; i < rig.schema().numParams(); ++i)
        v.push_back (rig.presets().slotValue (slot, i));
    return v;
}

/** A user bank file copied from the bank shown, shown, with slot `slot` holding a random sound under `name`. */
juce::File reviewUserBank (PresetRig& rig, const juce::String& file, int slot, unsigned seed, const juce::String& name)
{
    auto& pm = rig.presets();
    const auto f = reviewBankFile (rig, file);
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, f, file).isEmpty());
    rig.setAll (randomProgram (rig.schema(), seed).values);
    REQUIRE (pm.storeInBank (slot, name).isEmpty());
    return f;
}

void reviewRequestFromHostThread (PresetRig& rig, int slot)
{
    std::thread host ([&rig, slot] { rig.proc.setCurrentProgram (slot); });
    host.join();
}

void reviewRestoreFromHostThread (PresetRig& rig, const juce::MemoryBlock& state)
{
    std::thread host ([&rig, &state] { rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize())); });
    host.join();
}

/** Runs `during` once, on the message thread, from the first host notification (audioProcessorChanged) after it is set. */
struct ReviewHostNotification final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::function<void()> during;
    explicit ReviewHostNotification (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~ReviewHostNotification() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override
    {
        if (juce::MessageManager::existsAndIsCurrentThread() && during)
            std::exchange (during, nullptr)();
    }
};

/** Runs `during` once, from the first parameter notification after it is set (on the thread that writes). */
struct ReviewParameterProbe final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::function<void()> during;
    explicit ReviewParameterProbe (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~ReviewParameterProbe() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override
    {
        if (during)
            std::exchange (during, nullptr)();
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};

/** Spins (yielding) until `done` or 10 s; false on the limit. */
bool reviewWaitUntil (const std::function<bool()>& done)
{
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds (10);
    while (! done())
    {
        if (std::chrono::steady_clock::now() > limit)
            return false;
        std::this_thread::yield();
    }
    return true;
}

/** Joins the thread on every way out; `release` first, so a thread that waits for the test goes on. */
struct ReviewJoinOnExit
{
    std::thread& thread;
    std::function<void()> release;
    ~ReviewJoinOnExit()
    {
        if (release)
            release();
        if (thread.joinable())
            thread.join();
    }
};

void reviewCheckOneBank (PresetRig& rig)
{
    auto& pm = rig.presets();
    REQUIRE_FALSE (pm.isDetached());
    const int slot = pm.linkedIndex();
    INFO ("linked slot " << slot << " named " << pm.currentName() << " in bank " << pm.bankName());
    CHECK (pm.currentName() == pm.programName (slot));
    CHECK (rig.differences (reviewSlotValues (rig, slot)).isEmpty());
    CHECK_FALSE (pm.isModified());
}
} // namespace

// B-14 with the restore made on the message thread itself (a host that restores from inside its own notification). The
// author's cases restore on a host thread; this one re-enters the manager on the poll's thread between the lookup and
// the take, and between the two takes. Deterministic.
TEST_CASE ("R34 review: a restore on the message thread from inside the poll leaves the request and the MIDI program change waiting",
           "[presets][save-rules][r34][b13-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig, "First", 7, 31, "First Seven");
    REQUIRE (pm.selectProgram (2));
    juce::MemoryBlock first, second;
    rig.proc.getStateInformation (first);
    pm.showFactoryBankFirstProgram();
    const auto secondFile = reviewUserBank (rig, "Second", 7, 53, "Second Seven");
    REQUIRE (pm.selectProgram (4));
    rig.proc.getStateInformation (second);
    pm.showFactoryBankFirstProgram();

    ReviewHostNotification notification (rig.proc);
    SECTION ("from the notification of the lookup")
    {
        reviewRestoreFromHostThread (rig, first);
        REQUIRE (pm.bankStatus() == BankStatus::Pending);
        notification.during = [&rig, &second] {
            rig.proc.setStateInformation (second.getData(), static_cast<int> (second.getSize())); // this thread
            reviewRequestFromHostThread (rig, 7);
            rig.presets().getGate().postMidiProgram (7);
        };
    }
    SECTION ("from the notification of the apply of a queued request")
    {
        reviewRequestFromHostThread (rig, 9);
        pm.getGate().postMidiProgram (7);
        notification.during = [&rig, &second] { rig.proc.setStateInformation (second.getData(), static_cast<int> (second.getSize())); };
    }
    pm.pollRequests();
    REQUIRE (notification.during == nullptr);
    CHECK (pm.bankStatus() == BankStatus::Pending);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == 4);

    pm.pollRequests();
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK (pm.bankFile() == secondFile);
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.programName (7) == "Second Seven");
    reviewCheckOneBank (rig);
}

// R35, fixed in B-12 (was hidden as [b13-review-nested-restore]): a defect that predated R34 and that R34's comment "a
// restore lands before or after this, never between" does not cover. Critical sections do not exclude the thread that
// holds them: a host that restores a session on the message thread from inside a parameter notification of an apply by
// slot runs the whole restore inside the apply; the apply then wrote the rest of its program over the restored sound and
// linked it, under its own name, to that slot of the restored bank. Now the restore wins and the apply stops. The
// assertions state R34's outcome (sound, name, slot and bank belong together).
TEST_CASE ("R34 review: a restore nested in an apply by slot on the same thread leaves one bank's program", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (20));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    reviewUserBank (rig, "Mine", 5, 77, "Mine Five");
    REQUIRE (pm.selectProgram (3));
    ReviewParameterProbe probe (rig.proc);
    probe.during = [&rig, &session] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); };
    REQUIRE (pm.selectProgram (5));
    REQUIRE (probe.during == nullptr);
    pm.pollRequests();
    CHECK (pm.isFactoryBank());
    reviewCheckOneBank (rig);
}

// Fixed (was hidden as [b13-review-init-slot]): a defect of the B-13 family outside R34's "chosen by its number": "New
// blank program" (initialise) read the bank status and the linked slot before it took the writer lock. A restore on a
// host thread in between (made deterministic: the host thread holds the writer lock and restores once it sees
// initialise's drop of a queued request) left Init linked to a slot of the restored factory bank, where it must belong
// to no slot (docs/architecture.md 6b.6). Now the slot is decided in the writer scope that applies Init.
TEST_CASE ("R34 review: New blank program decides its slot in the bank in force", "[presets][save-rules][r34]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (20));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    reviewUserBank (rig, "Mine", 5, 77, "Mine Five");
    REQUIRE (pm.selectProgram (3));
    reviewRequestFromHostThread (rig, 9);
    REQUIRE (pm.currentIndex() == 9);

    std::atomic<bool> holding { false }, release { false }, hostTimedOut { false };
    std::thread host;
    ReviewJoinOnExit joiner { host, [&release] { release = true; } };
    host = std::thread ([&] {
        const juce::ScopedLock w (pm.writerLock());
        holding = true;
        // initialise drops the queued request after it has read the status and the slot.
        if (! reviewWaitUntil ([&] { return release.load() || pm.currentIndex() != 9; }))
            hostTimedOut = true;
        rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    });
    if (! reviewWaitUntil ([&holding] { return holding.load(); }))
        FAIL ("the host thread did not take the writer lock within 10 s");
    pm.initialise();
    host.join();
    REQUIRE_FALSE (hostTimedOut.load());
    CHECK (pm.isFactoryBank());
    CHECK (pm.currentName() == "Init");
    CHECK (pm.isDetached());
}
