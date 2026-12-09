// R35 (docs/ui/save-design.md; bug B-12): a replacement of the whole sound made from inside a parameter notification of an
// apply (on the message thread, so inside the apply's own `writer` scope) is the later action and wins: the apply that
// was writing stops, commits no table and links nothing. All of it on one thread: a listener on the processor runs the
// nested action from the Nth parameter notification of the apply under test. No sleeps, no other threads (except the
// host thread that queues a request, joined before the apply starts).

#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "common/presets/PresetBar.h"

#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
/** Runs `during` once, from the `at`-th parameter notification (counted from 1 since `count` was last reset). */
struct NthWrite final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    int count = 0;
    int at = 0;
    std::function<void()> during;
    explicit NthWrite (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~NthWrite() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override
    {
        ++count;
        if (during && count == at)
            std::exchange (during, nullptr)();
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};

/** Counts the host's program-change notifications and keeps what the host reads at the last one. */
struct HostTold final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    int programChanges = 0;
    int lastProgram = -1;
    juce::String lastName;
    explicit HostTold (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~HostTold() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (! details.programChanged)
            return;
        ++programChanges;
        lastProgram = proc.getCurrentProgram();
        lastName = proc.getProgramName (lastProgram);
    }
};

std::vector<float> r35SlotValues (PresetRig& rig, int slot)
{
    std::vector<float> v;
    for (int i = 0; i < rig.schema().numParams(); ++i)
        v.push_back (rig.presets().slotValue (slot, i));
    return v;
}

/** A user bank shown, with random programs named "Slot N" in slots 2, 4, 6 and 8, and slot 2 chosen. */
void r35UserBank (PresetRig& rig)
{
    auto& pm = rig.presets();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, (rig.temp / "Banks").getChildFile ("Mine.vsbank"), "Mine").isEmpty());
    for (const int slot : { 2, 4, 6, 8 })
    {
        rig.setAll (randomProgram (rig.schema(), 100u + static_cast<unsigned> (slot)).values);
        REQUIRE (pm.storeInBank (slot, "Slot " + juce::String (slot)).isEmpty());
    }
    REQUIRE (pm.selectProgram (2));
}

/** How many parameters `apply` writes from the current state; the state is put back with `back` afterwards. */
int writesOf (NthWrite& probe, const std::function<void()>& apply, const std::function<void()>& back)
{
    probe.count = 0;
    apply();
    const int n = probe.count;
    back();
    probe.count = 0;
    REQUIRE (n >= 3);
    return n;
}

/** The sound, name, slot and "unchanged" mark are program `slot`'s alone, and nothing is left held. */
void checkWhole (PresetRig& rig, int slot)
{
    auto& pm = rig.presets();
    INFO ("expected slot " << slot << "; linked " << pm.linkedIndex() << " named " << pm.currentName() << "; modified "
                           << (pm.isModified() ? "yes" : "no"));
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == slot);
    CHECK (pm.currentIndex() == slot);
    CHECK (pm.currentName() == pm.programName (slot));
    CHECK (rig.differences (r35SlotValues (rig, slot)).isEmpty());
    CHECK_FALSE (pm.isModified());
    CHECK (pm.getGate().holdDepth() == 0);
    CHECK_FALSE (pm.getGate().isHolding());
    PresetBar bar (pm);
    CHECK (bar.describe().endsWith ("  " + pm.programName (slot))); // the editor's bar: this name, no " *"
}
} // namespace

TEST_CASE ("R35: a host program change at the first or a middle or the last write of the user's choice wins", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    const int n = writesOf (probe, [&pm] { REQUIRE (pm.selectProgram (4)); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    SECTION ("first") { probe.at = 1; }
    SECTION ("middle") { probe.at = n / 2; }
    SECTION ("last") { probe.at = n; }
    INFO ("nested at write " << probe.at << " of " << n);
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    HostTold host (rig.proc);
    CHECK (pm.selectProgram (4)); // a program was applied: the call replaced the sound, the nested choice is current
    REQUIRE (probe.during == nullptr);
    checkWhole (rig, 6);
    CHECK (host.programChanges == 1);
    CHECK (host.lastProgram == 6);
    CHECK (host.lastName == "Slot 6");

    // Nothing is left behind: the next ordinary change applies as usual and an edit counts as one again.
    REQUIRE (pm.selectProgram (8));
    checkWhole (rig, 8);
    rig.set ("lower.vcf.cutoff", 0.37f);
    CHECK (pm.isModified());
}

TEST_CASE ("R35: a session restored from inside an apply's notification wins", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (20));
    juce::MemoryBlock factorySession, userSession;
    rig.proc.getStateInformation (factorySession);
    r35UserBank (rig);
    REQUIRE (pm.selectProgram (8));
    rig.proc.getStateInformation (userSession);
    REQUIRE (pm.selectProgram (2));
    NthWrite probe (rig.proc);
    const int n = writesOf (probe, [&pm] { REQUIRE (pm.selectProgram (4)); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    probe.at = n / 2;
    HostTold host (rig.proc);
    SECTION ("a factory session")
    {
        probe.during = [&rig, &factorySession] {
            rig.proc.setStateInformation (factorySession.getData(), static_cast<int> (factorySession.getSize()));
        };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        CHECK (pm.isFactoryBank());
        checkWhole (rig, 20);
        CHECK (host.lastProgram == 20);
        CHECK (host.lastName == pm.programName (20));
    }
    SECTION ("a session of the user's bank")
    {
        probe.during = [&rig, &userSession] { rig.proc.setStateInformation (userSession.getData(), static_cast<int> (userSession.getSize())); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        CHECK (pm.bankStatus() == BankStatus::Pending);
        CHECK (pm.linkedIndex() == 8);
        CHECK (pm.currentName() == "Slot 8");
        CHECK_FALSE (pm.isModified());
        CHECK (host.lastProgram == 8);
        pm.pollRequests(); // the session's bank is looked up
        CHECK (pm.bankStatus() == BankStatus::User);
        checkWhole (rig, 8);
    }
}

TEST_CASE ("R35: a program change nested two deep wins over both applies", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    probe.at = 1;
    probe.during = [&rig, &probe] {
        probe.at = probe.count + 1; // the first write of the program chosen here
        probe.during = [&rig] { rig.proc.setCurrentProgram (8); };
        rig.proc.setCurrentProgram (6);
    };
    HostTold host (rig.proc);
    CHECK (pm.selectProgram (4));
    REQUIRE (probe.during == nullptr);
    checkWhole (rig, 8);
    CHECK (host.programChanges == 1);
    CHECK (host.lastProgram == 8);
}

TEST_CASE ("R35: a program change from inside New blank program wins", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    const int n = writesOf (probe, [&pm] { pm.initialise(); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    probe.at = n / 2;
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    HostTold host (rig.proc);
    pm.initialise();
    REQUIRE (probe.during == nullptr);
    checkWhole (rig, 6);
    CHECK (host.programChanges == 1);
    CHECK (host.lastProgram == 6);
}

TEST_CASE ("R35: a program change from inside the poll's apply of a queued request wins", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    const int n = writesOf (probe, [&pm] { REQUIRE (pm.selectProgram (4)); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    SECTION ("a host request queued from another thread")
    {
        std::thread hostThread ([&rig] { rig.proc.setCurrentProgram (4); });
        hostThread.join();
    }
    SECTION ("a MIDI program change") { pm.getGate().postMidiProgram (4); }
    probe.at = n / 2;
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    HostTold host (rig.proc);
    pm.pollRequests();
    REQUIRE (probe.during == nullptr);
    checkWhole (rig, 6);
    CHECK (host.programChanges == 1);
    CHECK (host.lastProgram == 6);
}

// A tone applied to one part is not a replacement of the whole sound, but it is stopped by one: the program chosen from
// inside its notification is the later action, and the tone neither goes on writing nor marks the sound as changed.
TEST_CASE ("R35: a program change from inside a tone's apply wins", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    probe.at = 1;
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    REQUIRE (pm.applyToneFromSlot (4, 0, 0).isEmpty());
    REQUIRE (probe.during == nullptr);
    checkWhole (rig, 6);
}

// Hidden, known and left (R35): a tone applied from inside a program's notification. A tone replaces only part of the
// sound, so it is not a whole replacement and advances no serial: the program it is nested in does not stop. Here it
// comes at the program's last write: the program has nothing left to write, so the tone's part stays, and the program
// then links its own slot and name, unmodified: a sound that is not the linked program, shown as unchanged. The
// assertions state the ideal outcome (the sound is the linked program, or the program is marked modified).
// Run it with the tag [r35-nested-tone].
TEST_CASE ("R35 known and left: a tone applied from inside a program's last write leaves the sound and its mark in agreement", "[.][r35-nested-tone]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    const int n = writesOf (probe, [&pm] { REQUIRE (pm.selectProgram (4)); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    probe.at = n;
    probe.during = [&pm] { REQUIRE (pm.applyToneFromSlot (6, 0, 0).isEmpty()); };
    REQUIRE (pm.selectProgram (4));
    REQUIRE (probe.during == nullptr);
    REQUIRE_FALSE (pm.isDetached());
    const int slot = pm.linkedIndex();
    const bool sameSound = rig.differences (r35SlotValues (rig, slot)).isEmpty();
    INFO ("linked slot " << slot << " named " << pm.currentName() << "; sound is the linked program: " << (sameSound ? "yes" : "no")
                         << "; modified " << (pm.isModified() ? "yes" : "no"));
    CHECK ((sameSound || pm.isModified()));
    CHECK (pm.getGate().holdDepth() == 0);
}

// Hidden, known and left (R35 covers a nesting inside an apply's own parameter loop): a program chosen from inside a
// notification of a session restore's parameter step. That step is JUCE's replaceState, which the serial does not stop:
// it goes on writing the session's values over the program, and the restore's second step then links the session's
// slot and name. No host can reach this case: the plugin-format wrapper drops parameter reports while a state restore
// runs, so only a listener inside the process hears them. The assertions state the ideal outcome (one whole program,
// its name and slot in the bank shown). Run it with the tag [r35-nested-in-restore].
TEST_CASE ("R35 known and left: a program chosen from inside a restore's parameter step leaves one whole program", "[.][r35-nested-in-restore]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (20));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    r35UserBank (rig);
    NthWrite probe (rig.proc);
    probe.at = 1;
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (probe.during == nullptr);
    pm.pollRequests();
    REQUIRE_FALSE (pm.isDetached());
    const int slot = pm.linkedIndex();
    INFO ("linked slot " << slot << " named " << pm.currentName() << " in bank " << pm.bankName());
    CHECK (pm.currentName() == pm.programName (slot));
    CHECK (rig.differences (r35SlotValues (rig, slot)).isEmpty());
}
