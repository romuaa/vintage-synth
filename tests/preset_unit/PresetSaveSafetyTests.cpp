// The preset manager's saves against everything else that can happen meanwhile (docs/architecture.md 6b.6):
// a host restoring a session on another thread while a file is written, a host saving state at any moment,
// what the bank shows after a store, the host being told, files that must not be written.

#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"
#include "../support/StoredBankScript.h"
#include "../support/UserBank.h"
#include "common/presets/PresetFiles.h"

#include <atomic>
#include <thread>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
juce::File inBanks (PresetRig& rig, const juce::String& name) { return (rig.temp / "Banks").getChildFile (name + ".vsbank"); }

/** A session to restore: the user bank "Session.vsbank" shown, slot 9 of it chosen (linked, unchanged). */
struct SavedSession
{
    juce::MemoryBlock state;
    std::vector<float> sound;
    juce::String name;
};

SavedSession makeSession (PresetRig& rig)
{
    auto& pm = rig.presets();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, inBanks (rig, "Session"), "Session Bank").isEmpty());
    REQUIRE (pm.selectProgram (9));
    SavedSession s;
    rig.proc.getStateInformation (s.state);
    s.sound = rig.raw();
    s.name = pm.currentName();
    REQUIRE_FALSE (pm.isModified());
    return s;
}

/** Restores `session` on another thread (as a host does) the first time a save has written its file, at the
    moment between the write and the save taking in what it changed. */
void restoreDuringNextWrite (PresetRig& rig, const SavedSession& session, bool& fired)
{
    fired = false;
    rig.presets().setAfterWriteHookForTest ([&rig, &session, &fired] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.state.getData(), static_cast<int> (session.state.getSize())); });
        host.join();
    });
}

/** The manager shows exactly what the restored session set: its user bank pending (then found), slot 9 linked,
    unchanged, its name and its sound. */
void checkSessionKept (PresetRig& rig, const SavedSession& session)
{
    auto& pm = rig.presets();
    CHECK (pm.bankStatus() == BankStatus::Pending);
    CHECK (pm.bankName() == "Session Bank");
    CHECK (pm.createSessionInfo().getProperty ("bank").toString() == "Session.vsbank");
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentIndex() == 9);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == session.name);
    CHECK (rig.differences (session.sound).isEmpty());
    pm.pollRequests();
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK (pm.bankName() == "Session Bank");
    CHECK (pm.currentIndex() == 9);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == session.name);
    CHECK (pm.programName (9) == session.name);
}

Bank readBankFile (PresetRig& rig, const juce::File& f)
{
    std::string data;
    REQUIRE (readPresetFile (f, rig.schema().instrument().fileCap(), true, data).isEmpty());
    auto parsed = parseBank (rig.schema(), data);
    REQUIRE (parsed.ok);
    return parsed.value;
}

/** A changed sound, linked to factory slot 40. */
std::vector<float> makeChangedSound (PresetRig& rig)
{
    rig.presets().setBank ({}, juce::File());
    REQUIRE (rig.presets().selectProgram (40));
    rig.setAll (randomProgram (rig.schema(), 1234, "Mine").values);
    REQUIRE (rig.presets().isModified());
    return rig.raw();
}

const char* const kRestoredMeanwhile = "a session was restored meanwhile";
} // namespace

// ---------------------------------------------------------------------------------------------------
// A host restores a session while a save writes its file (F1)
// ---------------------------------------------------------------------------------------------------
TEST_CASE ("Saves: a session restored while the file is written stays as restored; the file is written", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto session = makeSession (rig);
    bool fired = false;

    SECTION ("saveProgramFile")
    {
        const auto mine = makeChangedSound (rig);
        const auto file = (rig.temp / "Programs").getChildFile ("Race.vsprog");
        restoreDuringNextWrite (rig, session, fired);
        const auto r = pm.saveProgramFile (file, "Race");
        REQUIRE (fired);
        CHECK (r.contains (kRestoredMeanwhile));
        std::string data;
        REQUIRE (readPresetFile (file, rig.schema().instrument().fileCap(), true, data).isEmpty());
        const auto parsed = parseProgram (rig.schema(), data);
        REQUIRE (parsed.ok);
        CHECK (parsed.value.meta.name == "Race");
        CHECK (rig.differences (mine).size() > 0); // (the restore replaced the sound)
        checkSessionKept (rig, session);
    }
    SECTION ("createBankFile")
    {
        makeChangedSound (rig);
        const auto file = inBanks (rig, "New");
        restoreDuringNextWrite (rig, session, fired);
        const auto r = pm.createBankFile (file, "New", 7);
        REQUIRE (fired);
        CHECK (r.contains (kRestoredMeanwhile));
        CHECK (readBankFile (rig, file).name == "New");
        checkSessionKept (rig, session);
    }
    SECTION ("storeInBankFile")
    {
        const auto file = inBanks (rig, "Other");
        REQUIRE (pm.saveBankCopy (file, "Other").isEmpty());
        makeChangedSound (rig);
        restoreDuringNextWrite (rig, session, fired);
        const auto r = pm.storeInBankFile (file, 7, "Seven");
        REQUIRE (fired);
        CHECK (r.contains (kRestoredMeanwhile));
        CHECK (readBankFile (rig, file).programs[7].meta.name == "Seven");
        checkSessionKept (rig, session);
    }
    SECTION ("storeInBank")
    {
        const auto file = inBanks (rig, "Shown");
        REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Shown").isEmpty());
        REQUIRE (pm.selectProgram (3));
        rig.setAll (randomProgram (rig.schema(), 99, "Mine").values);
        restoreDuringNextWrite (rig, session, fired);
        const auto r = pm.storeInBank (5, "Five");
        REQUIRE (fired);
        CHECK (r.contains (kRestoredMeanwhile));
        CHECK (readBankFile (rig, file).programs[5].meta.name == "Five");
        checkSessionKept (rig, session);
    }
    pm.setAfterWriteHookForTest ({});
}

// A host thread saves state over and over while the message thread makes and stores into bank files. Every
// bank file made here holds the program in slot 7 and Init elsewhere, so a saved state that names one of them
// must be linked to slot 7, unchanged. Anything else is half the old state and half the new (the new bank with
// the old link or flag: restored, it would call the factory program's sound slot 2 of the new bank, or call
// the stored program changed). The window it looks for is short, so this test mostly guards the rule; the
// deterministic tests above cover the restore. Interleavings are left to the
// scheduler: on a correct manager this cannot fail; on a wrong one it fails unless no save lands in the window.
TEST_CASE ("Saves: a state saved on another thread during a bank save is never half old, half new", "[presets][save-safety][serial]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    std::atomic<bool> stop { false };
    std::atomic<int> saves { 0 }, userStates { 0 }, torn { 0 };
    juce::String example;
    std::thread host ([&] {
        while (! stop.load())
        {
            // What getStateInformation stores of the manager, taken the way it takes it (under the writer lock),
            // without the parameters and the XML around it: many more samples per bank save.
            juce::ValueTree info;
            {
                const juce::ScopedLock w (pm.writerLock());
                info = pm.createSessionInfo();
            }
            ++saves;
            if (info.getProperty ("bankKind").toString() != "user")
                continue;
            ++userStates;
            const int program = static_cast<int> (info.getProperty ("program"));
            const bool changed = static_cast<bool> (info.getProperty ("modified"));
            if ((program != 7 || changed) && ++torn == 1)
                example = "program " + juce::String (program) + ", name '" + info.getProperty ("name").toString() + "', modified " + juce::String (changed ? 1 : 0);
        }
    });
    const auto start = juce::Time::getMillisecondCounterHiRes();
    int i = 0;
    for (; i < 400 && juce::Time::getMillisecondCounterHiRes() - start < 400.0; ++i)
    {
        pm.setBank ({}, juce::File());
        REQUIRE (pm.selectProgram (2)); // the factory program in slot 2, linked, then changed
        rig.set ("lower.vcf.cutoff", i % 2 == 0 ? 0.25f : 0.75f);
        REQUIRE (pm.isModified());
        const auto f = inBanks (rig, "n" + juce::String (i % 4));
        if (i % 2 == 0 || ! f.existsAsFile())
            REQUIRE (pm.createBankFile (f, "N", 7, "Seven").isEmpty());
        else
            REQUIRE (pm.storeInBankFile (f, 7, "Seven").isEmpty());
    }
    stop = true;
    host.join();
    INFO (saves.load() << " states saved during " << i << " bank saves, " << userStates.load() << " of them in a user bank; first torn: " << example);
    CHECK (torn.load() == 0);
}

// ---------------------------------------------------------------------------------------------------
// What the bank shows after a store is what a reload of its file gives (F2)
// ---------------------------------------------------------------------------------------------------
TEST_CASE ("Saves: after a store the bank shown is the file read back, all parameters (Vintage Synth)", "[presets][save-safety]")
{
    vs::tsupport::runStoredBankScript<PresetRig>();
}

// ---------------------------------------------------------------------------------------------------
// The host is told (F4)
// ---------------------------------------------------------------------------------------------------
namespace
{
struct ProgramChangeCounter final : juce::AudioProcessorListener
{
    std::atomic<int> programChanges { 0 };
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
    {
        if (d.programChanged)
            ++programChanges;
    }
};
} // namespace

TEST_CASE ("Saves: the host is told when a program file is saved and when its rename is refused", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    ProgramChangeCounter host;
    rig.proc.addListener (&host);
    REQUIRE (pm.selectProgram (kSlotDual));
    rig.set ("lower.vcf.cutoff", 0.4f);

    SECTION ("saveProgramFile: the program leaves its slot")
    {
        const int before = host.programChanges.load();
        REQUIRE (pm.saveProgramFile ((rig.temp / "Programs").getChildFile ("Told.vsprog"), "Told").isEmpty());
        CHECK (host.programChanges.load() > before);
        CHECK (rig.proc.getCurrentProgram() == 0);
    }
    SECTION ("a refused rename in the factory bank, on the message thread")
    {
        const int before = host.programChanges.load();
        rig.proc.changeProgramName (kSlotDual, "Typed Name");
        CHECK (host.programChanges.load() > before);
        CHECK (rig.proc.getProgramName (kSlotDual) == "Twin Horizon");
    }
    SECTION ("a refused rename in the factory bank, from a host thread")
    {
        const int before = host.programChanges.load();
        std::thread other ([&] { rig.proc.changeProgramName (kSlotDual, "Typed Name"); });
        other.join();
        CHECK (host.programChanges.load() > before);
        CHECK (rig.proc.getProgramName (kSlotDual) == "Twin Horizon");
    }
    rig.proc.removeListener (&host);
}
