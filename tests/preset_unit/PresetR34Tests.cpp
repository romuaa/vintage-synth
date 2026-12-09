// R34 (docs/ui/save-design.md): a program and its slot belong to one bank. Bugs B-13 (an apply by slot number read
// the program before it waited for a restore on another thread, then linked it to the slot of the restored bank) and
// B-14 (the poll applied a queued host request or a MIDI Program Change while a restored session's user bank was still
// pending, which ended the wait for that bank).

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PresetTestHelpers.h"
#include "../support/UserBank.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
juce::File bankFileIn (PresetRig& rig, const juce::String& name) { return (rig.temp / "Banks").getChildFile (name + ".vsbank"); }

std::vector<float> slotValues (PresetRig& rig, int slot)
{
    std::vector<float> v;
    for (int i = 0; i < rig.schema().numParams(); ++i)
        v.push_back (rig.presets().slotValue (slot, i));
    return v;
}

/** Spins (yielding) until `done` is true or 10 s have passed; false on the limit. */
bool waitUntil (const std::function<bool()>& done)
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

/** Joins the thread on every way out of the scope; `release` runs first, so a thread waiting for the test goes on. */
struct JoinOnExit
{
    std::thread& thread;
    std::function<void()> release;
    ~JoinOnExit()
    {
        if (release)
            release();
        if (thread.joinable())
            thread.join();
    }
};

/** A host's setStateInformation on a thread of its own, joined before it returns. */
void restoreFromHostThread (PresetRig& rig, const juce::MemoryBlock& state)
{
    std::thread host ([&rig, &state] { rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize())); });
    host.join();
}

void requestFromHostThread (PresetRig& rig, int slot)
{
    std::thread host ([&rig, slot] { rig.proc.setCurrentProgram (slot); });
    host.join();
}

/** A user bank file copied from the bank shown, shown, with slot `slot` holding a random sound under `name`. */
juce::File makeUserBank (PresetRig& rig, const juce::String& file, int slot, unsigned seed, const juce::String& name)
{
    auto& pm = rig.presets();
    const auto f = bankFileIn (rig, file);
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, f, file).isEmpty());
    rig.setAll (randomProgram (rig.schema(), seed).values);
    REQUIRE (pm.storeInBank (slot, name).isEmpty());
    return f;
}

/** Runs `during` once, on the message thread, from the first host notification after it is set. */
struct HostNotification final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::function<void()> during;
    explicit HostNotification (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~HostNotification() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override
    {
        if (juce::MessageManager::existsAndIsCurrentThread() && during)
            std::exchange (during, nullptr)();
    }
};

/** The sound, name, linked slot and bank shown belong together. */
void checkOneBank (PresetRig& rig)
{
    auto& pm = rig.presets();
    REQUIRE_FALSE (pm.isDetached());
    const int slot = pm.linkedIndex();
    INFO ("linked slot " << slot << " named " << pm.currentName() << " in bank " << pm.bankName());
    CHECK (pm.currentName() == pm.programName (slot));
    CHECK (rig.differences (slotValues (rig, slot)).isEmpty());
    CHECK_FALSE (pm.isModified());
}
} // namespace

// B-13. A host thread holds the writer lock (as the shell does across a restore's two steps) while the message thread
// chooses program 5 of the user bank shown, whose slot 5 is not the factory's. The restore goes on once the message
// thread has started its choice: it first parses the session (setStateInformation) and writes every parameter, and
// changes the bank last. On the code before R34 the choice read slot 5 of the user bank meanwhile and, after the
// restore, applied it linked to slot 5 of the restored bank. The outcome asserted holds for any interleaving.
TEST_CASE ("R34: a program chosen while a restore on another thread holds the writer lock belongs to the bank in force", "[presets][save-rules][r34]")
{
    const bool hostForm = GENERATE (false, true);
    INFO ((hostForm ? "a host's program change on the message thread" : "the user's choice"));
    PresetRig rig;
    auto& pm = rig.presets();
    juce::MemoryBlock session;
    bool sessionHasUserBank = false;
    SECTION ("the restored session is in the factory bank")
    {
        REQUIRE (pm.selectProgram (20));
        rig.proc.getStateInformation (session);
    }
    SECTION ("the restored session has a user bank of its own")
    {
        makeUserBank (rig, "Other", 5, 91, "Other Five");
        REQUIRE (pm.selectProgram (20));
        rig.proc.getStateInformation (session);
        sessionHasUserBank = true;
        pm.showFactoryBankFirstProgram();
    }
    makeUserBank (rig, "Mine", 5, 77, "Mine Five");
    REQUIRE (pm.selectProgram (3));
    REQUIRE (pm.programName (5) == "Mine Five");

    std::atomic<bool> holding { false }, choosing { false }, hostTimedOut { false };
    std::thread host;
    JoinOnExit joiner { host, [&choosing] { choosing = true; } };
    host = std::thread ([&] {
        const juce::ScopedLock w (pm.writerLock());
        holding = true;
        if (! waitUntil ([&choosing] { return choosing.load(); }))
            hostTimedOut = true;
        rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); // re-enters the lock
    });
    if (! waitUntil ([&holding] { return holding.load(); }))
        FAIL ("the host thread did not take the writer lock within 10 s");
    choosing = true;
    if (hostForm)
        rig.proc.setCurrentProgram (5); // on the message thread: applied at once
    else
        REQUIRE (pm.selectProgram (5));
    host.join();
    REQUIRE_FALSE (hostTimedOut.load());
    pm.pollRequests();

    // The choice came after the restore (it waited for it): slot 5 of the bank then shown, the factory bank. A user
    // bank of the restored session was still pending, and the choice of a program of the bank shown ends that wait.
    INFO ((sessionHasUserBank ? "session with its own user bank" : "factory session"));
    CHECK (pm.isFactoryBank());
    CHECK (pm.linkedIndex() == 5);
    checkOneBank (rig);
}

// B-14. A restore whose user bank is pending lands inside the poll, after the poll's check of the flag that asks for
// a lookup: from the host notification of the poll's own lookup of an earlier session's bank (case A, B), or from the
// host notification of the poll's apply of a queued request (case C, before it takes the MIDI Program Change). The
// request or Program Change is applied only after the restored session's bank was looked up, in that bank.
TEST_CASE ("R34: a request or MIDI program change waits while a session's bank restored inside the poll is pending", "[presets][save-rules][r34]")
{
    const bool missing = GENERATE (false, true);
    INFO ((missing ? "the second session's bank file is missing" : "the second session's bank file is there"));
    PresetRig rig;
    auto& pm = rig.presets();
    makeUserBank (rig, "First", 7, 31, "First Seven");
    REQUIRE (pm.selectProgram (2));
    juce::MemoryBlock first, second;
    rig.proc.getStateInformation (first);
    pm.showFactoryBankFirstProgram();
    const auto secondFile = makeUserBank (rig, "Second", 7, 53, "Second Seven");
    REQUIRE (pm.selectProgram (4));
    rig.proc.getStateInformation (second);
    pm.showFactoryBankFirstProgram();
    REQUIRE (pm.programName (7) != "Second Seven");

    if (missing)
        REQUIRE (secondFile.deleteFile());

    HostNotification notification (rig.proc);
    bool hostRequest = false;
    SECTION ("A: a host request, the restore during the host notification of the lookup")
    {
        restoreFromHostThread (rig, first);
        REQUIRE (pm.bankStatus() == BankStatus::Pending);
        notification.during = [&rig, &second] {
            restoreFromHostThread (rig, second); // drops a request queued before it, by design
            requestFromHostThread (rig, 7);
        };
        hostRequest = true;
    }
    SECTION ("B: a MIDI program change, the restore during the host notification of the lookup")
    {
        restoreFromHostThread (rig, first);
        REQUIRE (pm.bankStatus() == BankStatus::Pending);
        pm.getGate().postMidiProgram (7);
        notification.during = [&rig, &second] { restoreFromHostThread (rig, second); };
    }
    SECTION ("C: a MIDI program change, the restore during the host notification of the apply of a queued request")
    {
        requestFromHostThread (rig, 9);
        pm.getGate().postMidiProgram (7);
        notification.during = [&rig, &second] { restoreFromHostThread (rig, second); };
    }

    pm.pollRequests();
    REQUIRE (notification.during == nullptr); // the restore landed inside the poll
    // Nothing was applied while the bank is pending: the restored session as it was saved, its bank still awaited.
    CHECK (pm.bankStatus() == BankStatus::Pending);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == 4);
    if (hostRequest)
        CHECK (pm.currentIndex() == 7); // still queued

    pm.pollRequests(); // looks the bank up, then applies
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.currentIndex() == 7);
    if (missing)
    {
        // As before R34: the bank is reported missing, and a program applied in the factory bank shown ends the report.
        CHECK (pm.isFactoryBank());
        CHECK (pm.programName (7) != "Second Seven");
    }
    else
    {
        CHECK (pm.bankStatus() == BankStatus::User);
        CHECK (pm.bankFile() == secondFile);
        CHECK (pm.programName (7) == "Second Seven");
    }
    checkOneBank (rig);
    const auto epoch = pm.programEpoch();
    pm.pollRequests(); // nothing left
    CHECK (pm.programEpoch() == epoch);
}

// An idle poll takes no lock: with nothing queued it never waits for a host thread that holds the writer lock (a state
// save or restore). The host thread holds the lock until the message thread's poll has returned, or 10 s; a poll that
// waits for the lock returns only after that limit and the test fails (it cannot hang).
TEST_CASE ("R34: a poll with nothing queued takes no lock", "[presets][save-rules][r34]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    pm.pollRequests(); // nothing pending from the set-up
    std::atomic<bool> holding { false }, polled { false }, hostTimedOut { false };
    std::thread host;
    JoinOnExit joiner { host, [&polled] { polled = true; } };
    host = std::thread ([&] {
        const juce::ScopedLock w (pm.writerLock());
        holding = true;
        if (! waitUntil ([&polled] { return polled.load(); }))
            hostTimedOut = true;
    });
    if (! waitUntil ([&holding] { return holding.load(); }))
        FAIL ("the host thread did not take the writer lock within 10 s");
    pm.pollRequests();
    polled = true;
    host.join();
    CHECK_FALSE (hostTimedOut.load()); // the poll returned while the lock was held
}
