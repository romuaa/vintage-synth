// The preset manager's saves against everything else that can happen meanwhile (docs/architecture.md 6b.6):
// a host restoring a session on another thread while a file is written, a host saving state at any moment,
// what the bank shows after a store, the host being told, files that must not be written.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PresetTestHelpers.h"
#include "../support/StoredBankScript.h"
#include "../support/SymLink.h"
#include "../support/UserBank.h"
#include "common/presets/PresetFiles.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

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
    unchanged, its name and (if `withSound`) its sound. Without the sound (only the session's information was restored,
    the parameters still hold another sound) the slot does not hold that sound: once the bank is read it is marked
    changed (R36), with the slot, name and bank still as restored. */
void checkSessionKept (PresetRig& rig, const SavedSession& session, bool withSound = true)
{
    auto& pm = rig.presets();
    CHECK (pm.bankStatus() == BankStatus::Pending);
    CHECK (pm.bankName() == "Session Bank");
    CHECK (pm.createSessionInfo().getProperty ("bank").toString() == "Session.vsbank");
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentIndex() == 9);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == session.name);
    if (withSound)
        CHECK (rig.differences (session.sound).isEmpty());
    pm.pollRequests();
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK (pm.bankName() == "Session Bank");
    CHECK (pm.currentIndex() == 9);
    CHECK (pm.isModified() == ! withSound);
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

// The counter that tells a save about a restore is advanced by both steps of a restore. The shell holds the writer
// lock across both (withParametersHeld, then restoreSessionInfo), but restoreSessionInfo alone replaces the bank,
// the link, the name and the flag: a save under way must leave those as restored, also when the parameters were
// not restored at all. Here only the session's information is restored (the sound stays the edited one).
TEST_CASE ("Saves: a session's information restored alone while the file is written stays as restored", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto session = makeSession (rig);
    const auto info = pm.createSessionInfo();
    bool fired = false;
    pm.setAfterWriteHookForTest ([&pm, &info, &fired] {
        if (fired)
            return;
        fired = true;
        const juce::ScopedLock w (pm.writerLock());
        pm.restoreSessionInfo (info);
    });

    juce::String r;
    SECTION ("saveProgramFile")
    {
        makeChangedSound (rig);
        r = pm.saveProgramFile ((rig.temp / "Programs").getChildFile ("Alone.vsprog"), "Alone");
    }
    SECTION ("createBankFile")
    {
        makeChangedSound (rig);
        r = pm.createBankFile (inBanks (rig, "New"), "New", 7);
    }
    SECTION ("storeInBankFile")
    {
        const auto file = inBanks (rig, "Other");
        fired = true; // not the copy
        REQUIRE (pm.saveBankCopy (file, "Other").isEmpty());
        fired = false;
        makeChangedSound (rig);
        r = pm.storeInBankFile (file, 7, "Seven");
    }
    SECTION ("storeInBank")
    {
        const auto file = inBanks (rig, "Shown");
        fired = true; // not the copy
        REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Shown").isEmpty());
        fired = false;
        REQUIRE (pm.selectProgram (3));
        rig.setAll (randomProgram (rig.schema(), 99, "Mine").values);
        r = pm.storeInBank (5, "Five");
    }
    REQUIRE (fired);
    CHECK (r.contains (kRestoredMeanwhile));
    checkSessionKept (rig, session, false);
    pm.setAfterWriteHookForTest ({});
}

// ---------------------------------------------------------------------------------------------------
// A host restores sessions on its own thread while saves run: every file is wholly one sound
// ---------------------------------------------------------------------------------------------------
namespace
{
/** A session for the stress test: a slot of the factory bank or of the user bank "Sess.vsbank", unchanged. */
struct StressSession
{
    juce::MemoryBlock state;
    std::vector<float> sound;
    juce::String name;
    bool user = false;
    int slot = 0;
};

StressSession makeStressSession (PresetRig& rig, bool user, int slot)
{
    auto& pm = rig.presets();
    if (user)
        REQUIRE (vs::tsupport::adoptAsUserBank (pm, inBanks (rig, "Sess"), "Sess Bank").isEmpty());
    else
        pm.setBank ({}, juce::File());
    REQUIRE (pm.selectProgram (slot));
    StressSession s;
    rig.proc.getStateInformation (s.state);
    s.sound = rig.raw();
    s.name = pm.currentName();
    s.user = user;
    s.slot = slot;
    return s;
}

/** True if `a` and `b` are the same program: every parameter that is part of a program, to a normalised round trip. */
bool sameSound (PresetRig& rig, const std::vector<float>& a, const std::vector<float>& b)
{
    for (int i = 0; i < rig.schema().numParams(); ++i)
        if (! rig.schema().isExcluded (i) && ! rig.matches (i, a[static_cast<size_t> (i)], b[static_cast<size_t> (i)]))
            return false;
    return true;
}

/** Restores sessions on its own thread, as a host does, while the message thread saves: after `delayUs`, one
    session (single) or one after another (burst) until saveReturned(). `last` is read after it. */
class HostRestorer
{
public:
    HostRestorer (PresetRig& r, const std::vector<StressSession>& s, unsigned seed, double delayUs, bool burst)
        : rig (r), sessions (s), rng (seed)
    {
        worker = std::thread ([this, delayUs, burst] { run (delayUs, burst); });
    }
    ~HostRestorer() { saveReturned(); }
    HostRestorer (const HostRestorer&) = delete;
    HostRestorer& operator= (const HostRestorer&) = delete;

    /** Stops restoring (a restore under way completes) and joins the thread. */
    void saveReturned()
    {
        stop.store (true);
        if (worker.joinable())
            worker.join();
    }

    /** Waits until the first restore is done (burst: then restores run while the save starts). */
    void waitForFirstRestore() const
    {
        while (count.load() == 0)
            std::this_thread::yield();
    }

    int last = -1;                // the session restored last (-1: none)
    std::atomic<int> count { 0 }; // restores done

private:
    void run (double delayUs, bool burst)
    {
        const auto start = std::chrono::steady_clock::now();
        while (! stop.load() && std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() < delayUs)
        {
        }
        do
        {
            if (stop.load())
                return;
            const auto k = static_cast<size_t> (rng() % sessions.size());
            rig.proc.setStateInformation (sessions[k].state.getData(), static_cast<int> (sessions[k].state.getSize()));
            last = static_cast<int> (k);
            ++count;
        } while (burst);
    }

    PresetRig& rig;
    const std::vector<StressSession>& sessions;
    std::mt19937 rng;
    std::atomic<bool> stop { false };
    std::thread worker;
};
} // namespace

// The four saves that change the manager, each run many times while a host thread restores sessions: one restore
// at a random moment of the save, or restores back to back from before the save starts until it returns. Checked after each save:
//   - the file written holds wholly one sound: the edited one or one session's, never a mix of two (a capture that
//     reads half a restore);
//   - if the save took effect and nothing replaced it afterwards (the program is "Saved"), the sound is the file's,
//     unchanged, and linked as the save says;
//   - otherwise a session was restored (during or after the save) and the manager is exactly the last one restored.
// None of this depends on timing, so it cannot fail on a correct manager; timing only decides how often a restore
// lands in a window of a wrong one.
TEST_CASE ("Saves: a host restoring sessions on its own thread during saves; every file is wholly one sound", "[presets][save-safety][slow]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    std::vector<StressSession> sessions;
    sessions.push_back (makeStressSession (rig, false, 9));
    sessions.push_back (makeStressSession (rig, true, 3));
    sessions.push_back (makeStressSession (rig, false, 17));

    constexpr int kSlot = 7;
    constexpr int kIterations = 150; // per save and mode
    const char* const kinds[] = { "saveProgramFile", "createBankFile", "storeInBankFile", "storeInBank" };
    std::mt19937 rng (12345);
    for (int kind = 0; kind < 4; ++kind)
    {
        const auto targetOf = [&] (int k)
        {
            return kind == 0 ? (rig.temp / "Programs").getChildFile ("p" + juce::String (k % 5) + ".vsprog") : inBanks (rig, "t" + juce::String (k % 5));
        };
        /** A changed sound, ready to be saved by this kind of save (no restorer running). */
        const auto prepare = [&] (int k)
        {
            const auto target = targetOf (k);
            pm.setBank ({}, juce::File());
            if (kind == 0 || kind == 1)
                REQUIRE ((! target.exists() || target.deleteFile()));
            if (kind == 3)
            {
                REQUIRE (vs::tsupport::adoptAsUserBank (pm, target, "Shown").isEmpty());
                REQUIRE (pm.selectProgram (3));
            }
            else
            {
                if (kind == 2)
                    REQUIRE (pm.saveBankCopy (target, "Target").isEmpty());
                if (kind == 0)
                    pm.initialise(); // in no slot: only then the save takes the program to the file (R6)
                else
                    REQUIRE (pm.selectProgram (40));
            }
            rig.setAll (randomProgram (schema, 1000u + static_cast<unsigned> (k), "X").values);
            return rig.raw();
        };
        const auto save = [&] (int k)
        {
            const auto target = targetOf (k);
            switch (kind)
            {
                case 0: return pm.saveProgramFile (target, "Saved");
                case 1: return pm.createBankFile (target, "N", kSlot, "Saved");
                case 2: return pm.storeInBankFile (target, kSlot, "Saved");
                default: return pm.storeInBank (kSlot, "Saved");
            }
        };
        // How long a save takes here: single restores land anywhere in it.
        double saveUs = 0.0;
        for (int k = 0; k < 5; ++k)
        {
            prepare (k);
            const auto t0 = std::chrono::steady_clock::now();
            REQUIRE (save (k).isEmpty());
            saveUs += std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() / 5.0;
        }

        for (int mode = 0; mode < 2; ++mode)
        {
            int mixed = 0, mine = 0, ofASession = 0, noFile = 0, took = 0, overtaken = 0, refused = 0, violations = 0;
            juce::String firstViolation;
            for (int k = 0; k < kIterations; ++k)
            {
                const auto edited = prepare (k);
                const auto target = targetOf (k);
                const bool burst = mode == 1;
                const double delayUs = burst ? 0.0 : static_cast<double> (rng() % 1000u) / 1000.0 * saveUs * 1.2;
                HostRestorer host (rig, sessions, 77u + static_cast<unsigned> (k), delayUs, burst);
                if (burst)
                    host.waitForFirstRestore();
                const auto r = save (k);
                host.saveReturned();
                pm.pollRequests();

                // The file's program.
                Program fileProgram;
                bool haveFile = false;
                std::string data;
                if (readPresetFile (target, schema.instrument().fileCap(), true, data).isEmpty())
                {
                    if (kind == 0)
                    {
                        const auto parsed = parseProgram (schema, data);
                        haveFile = parsed.ok;
                        if (parsed.ok)
                            fileProgram = parsed.value;
                    }
                    else
                    {
                        const auto parsed = parseBank (schema, data);
                        if (parsed.ok && parsed.value.programs.size() > static_cast<size_t> (kSlot))
                        {
                            fileProgram = parsed.value.programs[static_cast<size_t> (kSlot)];
                            haveFile = fileProgram.meta.name == "Saved"; // else the save wrote nothing (refused)
                        }
                    }
                }
                if (! haveFile)
                    ++noFile;
                else if (sameSound (rig, fileProgram.values, edited))
                    ++mine;
                else if (std::any_of (sessions.begin(), sessions.end(), [&] (const StressSession& s) { return sameSound (rig, fileProgram.values, s.sound); }))
                    ++ofASession;
                else
                    ++mixed;

                juce::String bad;
                const auto sound = rig.raw();
                if (r.isEmpty() && pm.currentName() == "Saved")
                {
                    ++took;
                    if (! haveFile || pm.isModified() || ! sameSound (rig, sound, fileProgram.values))
                        bad = "took effect, but the sound is not the file's or is marked changed";
                    else if (kind == 0 ? ! pm.isDetached() : (pm.isDetached() || pm.currentIndex() != kSlot || pm.bankStatus() != BankStatus::User))
                        bad = "took effect, but not linked as the save says";
                }
                else
                {
                    if (r.contains (kRestoredMeanwhile))
                        ++overtaken;
                    else if (r.isNotEmpty())
                        ++refused;
                    const auto& s = sessions[static_cast<size_t> (std::max (0, host.last))];
                    if (host.count.load() == 0)
                        bad = "no session was restored, yet the save did not take effect: " + r;
                    else if (! sameSound (rig, sound, s.sound) || pm.currentName() != s.name || pm.isModified() || pm.isDetached()
                             || pm.currentIndex() != s.slot || (pm.bankStatus() == BankStatus::User) != s.user)
                        bad = "the manager is not the session restored last (result '" + r + "')";
                }
                if (bad.isNotEmpty() && ++violations == 1)
                    firstViolation = "iteration " + juce::String (k) + ": " + bad;
            }
            const auto summary = juce::String (kinds[kind]) + (mode == 0 ? ", single restores" : ", restores back to back") + ": " + juce::String (kIterations)
                                 + " saves, took effect " + juce::String (took) + ", overtaken " + juce::String (overtaken) + ", refused " + juce::String (refused)
                                 + " | files: edited sound " + juce::String (mine) + ", a session's " + juce::String (ofASession) + ", MIXED " + juce::String (mixed)
                                 + ", none " + juce::String (noFile) + " | violations " + juce::String (violations) + " " + firstViolation;
            std::printf ("restore stress: %s\n", summary.toRawUTF8());
            INFO (summary);
            CHECK (mixed == 0);
            CHECK (violations == 0);
        }
    }
}

// A host thread saves state over and over while the message thread makes and stores into bank files. Every
// bank file made here holds the program in slot 7 and Init elsewhere, so a saved state that names one of them
// must be linked to slot 7, unchanged. Anything else is half the old state and half the new (the new bank with
// the old link or flag: restored, it would call the factory program's sound slot 2 of the new bank, or call
// the stored program changed). It does catch a torn state: with the earlier locking restored (the bank changed
// in one scope, the link and the flag in another) it failed 4 of 20 runs in an independent review. It cannot
// catch every one, as the window is short; the deterministic tests above cover the restore. Interleavings are
// left to the scheduler: on a correct manager this cannot fail; on a wrong one it fails unless no save lands in
// the window.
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
// A rename never waits for the writer lock
// ---------------------------------------------------------------------------------------------------
// A host may call changeProgramName on any thread while it holds a lock of its own, and the message thread may be
// applying a program under the writer lock and calling back into the host (parameter notifications) meanwhile: a
// rename that waited for the writer lock would deadlock. Here the test's thread holds the writer lock while a host
// thread renames a slot of a user bank; the rename must return while the lock is still held. A rename that needs
// the lock returns only after the limit, when the lock is released: the test fails and cannot hang. The limit is
// far above what a rename takes (one small file written), so a slow machine cannot make it fail.
TEST_CASE ("Saves: renaming a slot never waits for the writer lock", "[presets][save-safety][serial]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = inBanks (rig, "Renamed");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Renamed").isEmpty());
    REQUIRE (pm.selectProgram (4));
    std::atomic<bool> done { false };
    bool returnedWhileHeld = false;
    juce::String result;
    std::thread host;
    {
        const juce::ScopedLock w (pm.writerLock());
        host = std::thread ([&] {
            result = pm.renameProgram (4, "Renamed Four");
            done = true;
        });
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds (20);
        while (! done.load() && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        returnedWhileHeld = done.load();
    }
    host.join();
    CHECK (returnedWhileHeld);
    CHECK (result.isEmpty());
    CHECK (pm.programName (4) == "Renamed Four");
    CHECK (pm.currentName() == "Renamed Four"); // the current program is linked to that slot
    CHECK (readBankFile (rig, file).programs[4].meta.name == "Renamed Four");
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

    SECTION ("saveProgramFile from a slot: nothing changed for the host (R6)")
    {
        const int before = host.programChanges.load();
        REQUIRE (pm.saveProgramFile ((rig.temp / "Programs").getChildFile ("Quiet.vsprog"), "Quiet").isEmpty());
        CHECK (host.programChanges.load() == before);
        CHECK (rig.proc.getCurrentProgram() == kSlotDual);
    }
    SECTION ("saveProgramFile in no slot: the program is the file's, with its name")
    {
        pm.initialise();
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

// ---------------------------------------------------------------------------------------------------
// Files that are not written (F5, F6)
// ---------------------------------------------------------------------------------------------------
namespace
{
/** What the manager shows, to compare before and after an action that must change nothing. */
struct ManagerState
{
    BankStatus status;
    std::uint32_t generation;
    bool detached, modified;
    int index;
    juce::String name, bankName;
    std::vector<float> sound;
    bool operator== (const ManagerState& o) const
    {
        return status == o.status && generation == o.generation && detached == o.detached && modified == o.modified && index == o.index
               && name == o.name && bankName == o.bankName && sameValues (sound, o.sound);
    }
};

ManagerState stateOf (PresetRig& rig)
{
    auto& pm = rig.presets();
    return { pm.bankStatus(), pm.bankGeneration(), pm.isDetached(), pm.isModified(), pm.currentIndex(), pm.currentName(), pm.bankName(), rig.raw() };
}

/** Makes a file or folder read-only for the scope and gives write access back before the temporary folder is
    deleted (Windows deletes no read-only file). `effective` is false where read-only does not stop a write:
    a user with root rights on Linux or macOS, and a folder on Windows (its read-only attribute is ignored). */
struct ReadOnlyScope
{
    juce::File f;
    bool effective = false;
    explicit ReadOnlyScope (const juce::File& file) : f (file)
    {
        REQUIRE (f.setReadOnly (true, false));
        effective = ! f.hasWriteAccess();
    }
    ~ReadOnlyScope() { f.setReadOnly (false, false); }
    ReadOnlyScope (const ReadOnlyScope&) = delete;
    ReadOnlyScope& operator= (const ReadOnlyScope&) = delete;
};

/** Whether a read-only file stops a write here: not for a user with root rights on Linux or macOS. */
bool readOnlyStopsWrites (PresetRig& rig)
{
    REQUIRE (rig.temp.dir.createDirectory());
    const auto probe = rig.temp / "probe.txt";
    REQUIRE (probe.replaceWithText ("probe"));
    bool stops = false;
    {
        const ReadOnlyScope ro (probe);
        stops = ro.effective;
    }
    REQUIRE (probe.deleteFile());
    return stops;
}

/** The answer of a save onto a read-only file. macOS and Linux check first and say so; Windows has no such check
    (PresetManager::writeFile): there the system refuses to replace the file, and only the refusal is checked. */
void checkReadOnlyAnswer (const juce::String& answer, const juce::File& f)
{
#if JUCE_WINDOWS
    juce::ignoreUnused (f); // MSVC: an unreferenced parameter is an error in the tests too (T-25)
    CHECK (answer.isNotEmpty());
#else
    CHECK (answer == "The file is read-only (" + f.getFileName() + ")");
#endif
}
} // namespace

// macOS and Linux: refused before anything is written. Windows: refused where the file would be replaced.
TEST_CASE ("Saves: a read-only file is refused; file and state unchanged", "[presets][save-safety]")
{
    PresetRig rig;
    if (! readOnlyStopsWrites (rig))
        SKIP ("read-only does not stop a write here (a user with root rights)");
    auto& pm = rig.presets();
    const auto shownFile = inBanks (rig, "Shown");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, shownFile, "Shown").isEmpty());
    REQUIRE (pm.selectProgram (3));
    rig.setAll (randomProgram (rig.schema(), 5, "Mine").values);

    // Existing files of every kind, written by the manager.
    const auto program = (rig.temp / "Programs").getChildFile ("ro.vsprog");
    const auto tone = (rig.temp / "Tones").getChildFile ("ro.vstone");
    const auto bank = inBanks (rig, "ro");
    {
        const auto keep = stateOf (rig);
        REQUIRE (pm.saveToneFile (tone, 0, "Tone").isEmpty());
        REQUIRE (pm.saveBankCopy (bank, "Bank").isEmpty());
        REQUIRE (pm.saveProgramFile (program, "Prog").isEmpty());
        // Back to the same state: the shown bank, slot 3, changed.
        pm.setBank ({}, juce::File());
        REQUIRE (vs::tsupport::adoptAsUserBank (pm, shownFile, "Shown").isEmpty());
        REQUIRE (pm.selectProgram (3));
        rig.setAll (randomProgram (rig.schema(), 5, "Mine").values);
        REQUIRE (sameValues (stateOf (rig).sound, keep.sound));
    }

    const auto refused = [&] (const juce::File& f, const std::function<juce::String()>& action)
    {
        INFO (f.getFileName());
        const ReadOnlyScope ro (f);
        REQUIRE (ro.effective);
        const auto bytes = readText (f);
        const auto before = stateOf (rig);
        checkReadOnlyAnswer (action(), f);
        CHECK (readText (f) == bytes);
        CHECK (stateOf (rig) == before);
        CHECK_FALSE (f.hasWriteAccess()); // still read-only
    };
    SECTION ("program file") { refused (program, [&] { return pm.saveProgramFile (program, "Other"); }); }
    SECTION ("tone file") { refused (tone, [&] { return pm.saveToneFile (tone, 1, "Other"); }); }
    SECTION ("bank copy") { refused (bank, [&] { return pm.saveBankCopy (bank, "Other"); }); }
    SECTION ("new bank file") { refused (bank, [&] { return pm.createBankFile (bank, "Other", 4, "Four"); }); }
    SECTION ("store into a bank file") { refused (bank, [&] { return pm.storeInBankFile (bank, 4, "Four"); }); }
    SECTION ("store into the bank shown") { refused (shownFile, [&] { return pm.storeInBank (4, "Four"); }); }
}

TEST_CASE ("Saves: a copy of the bank cannot be written onto the file of the bank shown", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shownFile = inBanks (rig, "Shown");
    REQUIRE (pm.createBankFile (shownFile, "Shown Bank", 0, "Zero").isEmpty());
    rig.set ("lower.vcf.cutoff", 0.3f);
    const auto bytes = readText (shownFile);
    const auto before = stateOf (rig);
    // The same file, also named by another path to it.
    for (const auto& f : { shownFile, (rig.temp / "Banks").getChildFile ("..").getChildFile ("Banks").getChildFile ("Shown.vsbank") })
    {
        CHECK (pm.saveBankCopy (f, "Renamed By Copy") == "That is the file of the bank shown. Choose another file name for the copy.");
        CHECK (readText (shownFile) == bytes);
        CHECK (stateOf (rig) == before);
    }
    // Another file is fine; the factory bank's copy may go anywhere.
    CHECK (pm.saveBankCopy (inBanks (rig, "Elsewhere"), "Copy").isEmpty());
    pm.setBank ({}, juce::File());
    CHECK (pm.saveBankCopy (shownFile, "Factory Copy").isEmpty());
}

// ---------------------------------------------------------------------------------------------------
// Files a save refuses: each refused, the file and the manager as they were
// ---------------------------------------------------------------------------------------------------
namespace
{
/** A valid bank file in Banks/ and a changed sound; refused() runs an action that must be refused and checks that
    the file (or its absence) and the manager's state are as before. Returns the action's message. */
struct BankRefusals
{
    PresetRig rig;
    juce::File banks, valid;

    BankRefusals() : banks (rig.temp / "Banks"), valid (banks.getChildFile ("valid.vsbank"))
    {
        REQUIRE (banks.createDirectory());
        REQUIRE (rig.presets().saveBankCopy (valid, "Valid").isEmpty());
    }

    void prepare()
    {
        auto& pm = rig.presets();
        pm.setBank ({}, juce::File());
        REQUIRE (pm.selectProgram (kSlotDual));
        rig.setAll (randomProgram (rig.schema(), 99, "Mine").values);
        REQUIRE (pm.isModified());
    }

    juce::String refused (const char* label, const juce::File& f, const std::function<juce::String()>& action)
    {
        INFO (label);
        prepare();
        const bool existed = f.exists();
        const bool wasFile = f.existsAsFile();
        const auto bytes = wasFile ? readText (f) : std::string();
        const auto before = stateOf (rig);
        const auto answer = action();
        CHECK (answer.isNotEmpty());
        CHECK (f.exists() == existed);
        CHECK (f.existsAsFile() == wasFile);
        if (wasFile)
            CHECK (readText (f) == bytes);
        CHECK (stateOf (rig) == before);
        return answer;
    }
};
} // namespace

TEST_CASE ("Saves: bank files that cannot be stored into or written are refused; nothing changes", "[presets][save-safety]")
{
    BankRefusals t;
    auto& pm = t.rig.presets();
    const auto& schema = t.rig.schema();
    const auto validText = juce::String (readText (t.valid));

    // A folder: refused before anything is written, on every system (a write would otherwise replace an empty
    // folder on Linux, and fail later, with another message, elsewhere).
    const auto dirFile = t.banks.getChildFile ("dir.vsbank");
    REQUIRE (dirFile.createDirectory());
    const juce::String folderAnswer = "That is a folder, not a file (dir.vsbank)";
    t.refused ("store: a directory", dirFile, [&] { return pm.storeInBankFile (dirFile, 3); }); // the reader refuses it first
    CHECK (t.refused ("new bank: onto a directory", dirFile, [&] { return pm.createBankFile (dirFile, "D", 0); }) == folderAnswer);
    CHECK (t.refused ("copy: onto a directory", dirFile, [&] { return pm.saveBankCopy (dirFile); }) == folderAnswer);
    const auto dirProgram = (t.rig.temp / "Programs").getChildFile ("dir.vsprog");
    REQUIRE (dirProgram.createDirectory());
    CHECK (t.refused ("program: onto a directory", dirProgram, [&] { return pm.saveProgramFile (dirProgram, "P"); })
           == "That is a folder, not a file (dir.vsprog)");
    const auto dirTone = (t.rig.temp / "Tones").getChildFile ("dir.vstone");
    REQUIRE (dirTone.createDirectory());
    CHECK (t.refused ("tone: onto a directory", dirTone, [&] { return pm.saveToneFile (dirTone, 0, "T"); }) == "That is a folder, not a file (dir.vstone)");

    const auto other = t.banks.getChildFile ("other.vsbank");
    const auto otherText = validText.replace ("\"instrument\": \"" + schema.instrument().id + "\"", "\"instrument\": \"b-side\"");
    REQUIRE (otherText != validText);
    REQUIRE (other.replaceWithText (otherText));
    t.refused ("store: a bank of the other instrument", other, [&] { return pm.storeInBankFile (other, 3); });

    const auto prog = t.banks.getChildFile ("prog.vsbank");
    REQUIRE (pm.saveProgramFile ((t.rig.temp / "Programs").getChildFile ("p.vsprog"), "Prog").isEmpty());
    REQUIRE ((t.rig.temp / "Programs").getChildFile ("p.vsprog").copyFileTo (prog));
    t.refused ("store: a program file named as a bank", prog, [&] { return pm.storeInBankFile (prog, 3); });

    const auto tone = t.banks.getChildFile ("tone.vsbank");
    REQUIRE (pm.saveToneFile (tone, 0).isEmpty());
    t.refused ("store: a tone file named as a bank", tone, [&] { return pm.storeInBankFile (tone, 3); });

    Bank b65 = makeInitBank (schema);
    b65.name = "Big";
    b65.programs.push_back (makeInitProgram (schema));
    const auto big = t.banks.getChildFile ("b65.vsbank");
    REQUIRE (big.replaceWithText (juce::String (toJson (schema, b65))));
    t.refused ("store: a bank with 65 programs", big, [&] { return pm.storeInBankFile (big, 3); });

    const auto huge = t.banks.getChildFile ("huge.vsbank");
    REQUIRE (huge.replaceWithText (validText + juce::String::repeatedString (" ", static_cast<int> (schema.instrument().fileCap()))));
    t.refused ("store: a bank over the size cap", huge, [&] { return pm.storeInBankFile (huge, 3); });
}

// Its own test case: it is skipped as a whole where read-only does not stop a write (a user with root rights).
TEST_CASE ("Saves: a read-only bank file is refused; nothing changes", "[presets][save-safety]")
{
    BankRefusals t;
    if (! readOnlyStopsWrites (t.rig))
        SKIP ("read-only does not stop a write here (a user with root rights)");
    auto& pm = t.rig.presets();
    const auto f = t.banks.getChildFile ("ro.vsbank");
    REQUIRE (t.valid.copyFileTo (f));
    const ReadOnlyScope ro (f);
    REQUIRE (ro.effective);
    checkReadOnlyAnswer (t.refused ("store: a read-only bank file", f, [&] { return pm.storeInBankFile (f, 3); }), f);
    checkReadOnlyAnswer (t.refused ("new bank: over a read-only file", f, [&] { return pm.createBankFile (f, "N", 0); }), f);
    checkReadOnlyAnswer (t.refused ("copy: over a read-only file", f, [&] { return pm.saveBankCopy (f); }), f);
    CHECK_FALSE (f.hasWriteAccess());
}

#if ! JUCE_WINDOWS
// Not on Windows: it ignores the read-only attribute of a folder. Skipped as a whole for a user with root rights.
TEST_CASE ("Saves: a bank file in a read-only folder is refused; nothing changes", "[presets][save-safety]")
{
    BankRefusals t;
    if (! readOnlyStopsWrites (t.rig))
        SKIP ("read-only does not stop a write here (a user with root rights)");
    auto& pm = t.rig.presets();
    const auto roDir = t.rig.temp / "ReadOnly";
    REQUIRE (roDir.createDirectory());
    const auto inside = roDir.getChildFile ("in.vsbank");
    REQUIRE (t.valid.copyFileTo (inside));
    // The bank file shown is in that folder: the store into the bank shown, which the Save window ends in.
    t.prepare();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, inside, "In").isEmpty());
    REQUIRE (pm.selectProgram (3));
    t.rig.setAll (randomProgram (t.rig.schema(), 7, "Mine").values);
    const ReadOnlyScope ro (roDir);
    REQUIRE (ro.effective);
    {
        const auto bytes = readText (inside);
        const auto before = stateOf (t.rig);
        CHECK (pm.storeInBank (4, "Four").isNotEmpty());
        CHECK (readText (inside) == bytes);
        CHECK (stateOf (t.rig) == before);
    }
    t.refused ("store: a bank in a read-only folder", inside, [&] { return pm.storeInBankFile (inside, 3); });
    t.refused ("new bank: in a read-only folder", roDir.getChildFile ("new.vsbank"), [&] { return pm.createBankFile (roDir.getChildFile ("new.vsbank"), "N", 0); });
    t.refused ("copy: into a read-only folder", roDir.getChildFile ("copy.vsbank"), [&] { return pm.saveBankCopy (roDir.getChildFile ("copy.vsbank")); });
}
#endif

// ---------------------------------------------------------------------------------------------------
// R25 made exact (docs/ui/save-design.md, 2026-12-08): a save names the program it expects and the manager compares
// it in the same `writer` scope that captures the sound. Every event that replaces the program on any thread is put
// right before the capture by the test hook (deterministic: a host thread is joined inside the hook).
// ---------------------------------------------------------------------------------------------------
TEST_CASE ("Saves: a save that names its program writes nothing when another program is current at the capture (R25 made exact)", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto session = makeSession (rig); // the user bank "Session" shown, slot 9
    const auto shownBank = inBanks (rig, "Session");
    const auto otherBank = inBanks (rig, "Other");
    REQUIRE (pm.saveBankCopy (otherBank, "Other").isEmpty());
    REQUIRE (pm.selectProgram (4));
    rig.setAll (randomProgram (rig.schema(), 4321, "Mine").values);
    const auto expected = pm.programEpoch();

    struct Save
    {
        const char* what;
        juce::File file;
        std::function<juce::String (std::optional<std::uint32_t>)> run;
    };
    const std::vector<Save> saves {
        { "storeInBank", shownBank, [&] (std::optional<std::uint32_t> e) { return pm.storeInBank (5, "Five", e); } },
        { "storeInBankFile", otherBank, [&] (std::optional<std::uint32_t> e) { return pm.storeInBankFile (otherBank, 7, "Seven", e); } },
        { "createBankFile", inBanks (rig, "New"), [&] (std::optional<std::uint32_t> e) { return pm.createBankFile (inBanks (rig, "New"), "New", 3, {}, e); } },
        { "saveProgramFile", rig.temp / "P.vsprog", [&] (std::optional<std::uint32_t> e) { return pm.saveProgramFile (rig.temp / "P.vsprog", "P", e); } },
        { "saveToneFile", rig.temp / "T.vstone", [&] (std::optional<std::uint32_t> e) { return pm.saveToneFile (rig.temp / "T.vstone", 0, "T", e); } },
    };
    const auto& save = saves[static_cast<size_t> (GENERATE (0, 1, 2, 3, 4))];
    INFO (save.what);
    const auto bytesBefore = save.file.existsAsFile() ? save.file.loadFileAsString() : juce::String();
    const auto unwritten = [&] { return save.file.existsAsFile() ? save.file.loadFileAsString() == bytesBefore : bytesBefore.isEmpty(); };

    struct State
    {
        juce::String name;
        int index;
        bool detached, modified;
        BankStatus status;
        std::uint32_t generation;
        bool operator== (const State& o) const
        {
            return name == o.name && index == o.index && detached == o.detached && modified == o.modified && status == o.status && generation == o.generation;
        }
    };
    const auto state = [&] { return State { pm.currentName(), pm.currentIndex(), pm.isDetached(), pm.isModified(), pm.bankStatus(), pm.bankGeneration() }; };

    // `event` runs once, right before the save takes `writer` for its capture; afterwards the save must refuse.
    bool fired = false;
    std::optional<State> after;
    const auto refusedAfter = [&] (std::function<void()> event) {
        pm.setBeforeCaptureHookForTest ([&, event] {
            if (fired)
                return;
            fired = true;
            event();
            after = state();
        });
        const auto r = save.run (expected);
        pm.setBeforeCaptureHookForTest ({});
        REQUIRE (fired);
        CHECK (r == kProgramChangedNothingSaved);
        CHECK (unwritten());
        REQUIRE (after.has_value());
        CHECK (state() == *after); // the save changed nothing after the event
    };

    SECTION ("the expected program is current: the save goes on")
    {
        CHECK (save.run (expected).isEmpty());
        CHECK_FALSE (unwritten());
    }
    SECTION ("a stale epoch (the program was replaced before the save began)")
    {
        REQUIRE (pm.selectProgram (6));
        const auto before = state();
        CHECK (save.run (expected) == kProgramChangedNothingSaved);
        CHECK (unwritten());
        CHECK (state() == before);
    }
    SECTION ("a host restores a session on its own thread between the caller's check and the capture")
    {
        refusedAfter ([&] {
            std::thread host ([&] { rig.proc.setStateInformation (session.state.getData(), static_cast<int> (session.state.getSize())); });
            host.join();
        });
        checkSessionKept (rig, session);
    }
    SECTION ("a host program change, queued on the host's thread and applied by pollRequests")
    {
        refusedAfter ([&] {
            std::thread host ([&] { pm.requestProgram (7); });
            host.join();
            pm.pollRequests();
            REQUIRE (pm.currentIndex() == 7);
        });
    }
    SECTION ("a MIDI program change, applied by pollRequests")
    {
        refusedAfter ([&] {
            pm.getGate().postMidiProgram (11);
            pm.pollRequests();
            REQUIRE (pm.currentIndex() == 11);
        });
    }
    SECTION ("a bank switch (setBank)")
    {
        refusedAfter ([&] { pm.setBank ({}, juce::File()); });
    }
    SECTION ("an edit of a parameter is not a new program: the save goes on with the sound as it is then")
    {
        pm.setBeforeCaptureHookForTest ([&] { rig.set ("lower.vcf.cutoff", 0.25f); });
        CHECK (save.run (expected).isEmpty());
        pm.setBeforeCaptureHookForTest ({});
        CHECK_FALSE (unwritten());
    }
}

// ---------------------------------------------------------------------------------------------------
// B-7: a session's information is restored in one step for every reader. restoreSessionInfo used to advance the
// program counter (programEpoch) and the bank's status in one `lock` scope and set the current name and link in a
// second one, so a reader between the two read the restored session's counter with the previous program's name: a
// Save window opened there passes the counter check and stores the restored sound under the old name.
// ---------------------------------------------------------------------------------------------------
namespace
{
/** Stops and joins threads on every way out of a scope (a failed REQUIRE throws). The normal path joins them itself
    first, without setting `stop`; this only matters when the scope is left early. */
struct JoinAllOnExit
{
    std::vector<std::thread>& threads;
    std::atomic<bool>& stop;
    ~JoinAllOnExit()
    {
        stop.store (true);
        for (auto& t : threads)
            if (t.joinable())
                t.join();
    }
};

/** What one reader thread saw. */
struct ReaderTally
{
    long kept = 0, wrong = 0;
    std::uint32_t firstWrongStep = 0;
    juce::String firstWrongName;
};
} // namespace

// A host thread restores two sessions' information alternately, under writerLock() as the shell does: A (a factory
// slot, linked) and B (a user bank, pending, another name). Each restore advances the counter by exactly one, so the
// counter says which session is current: (counter - start) odd is B, even is A. Reader threads read as a Save window
// does (programEpoch(), then currentName() and bankStatus(), each a public call) and keep a sample only when the
// counter read again afterwards is unchanged (no restore completed meanwhile). A kept sample must name the session the
// counter belongs to.
// On a correct manager no kept sample can be wrong, whatever the timing: the name and status are read under the
// manager's lock, which the restore holds until after it advanced the counter, so a name of a later restore always
// comes with a changed counter and the sample is dropped. On the old two-step restore a sample read between the two
// steps is kept and is wrong. Whether a run hits that window depends on the scheduler, so this test is not certain to
// catch the old code (the counts on the development Mac are in the B-7 pull request; on a machine with fewer cores it
// may catch it less often). It never fails a correct manager.
// Nothing here depends on scheduling: the writer does its fixed number of restores and is joined without a time limit
// (the test runner's timeout guards against a hang), and every reader takes one more sample after the writer finished,
// which is kept by construction (no restore runs any more). The readers yield now and then, so that on a machine with
// few cores the writer is not starved by three threads spinning on the manager's lock (its locks need not be fair).
TEST_CASE ("Saves: a session restored on a host thread changes the program counter, name and bank in one step (B-7)", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();

    pm.setBank ({}, juce::File());
    REQUIRE (pm.selectProgram (0));
    const auto infoA = pm.createSessionInfo();
    const auto nameA = pm.currentName();
    const auto session = makeSession (rig); // the user bank "Session" shown, slot 9
    const auto infoB = pm.createSessionInfo();
    const auto nameB = session.name;
    REQUIRE (nameA != nameB);

    const auto restore = [&pm] (const juce::ValueTree& info) {
        const juce::ScopedLock w (pm.writerLock());
        pm.restoreSessionInfo (info);
    };
    restore (infoA);
    REQUIRE (pm.currentName() == nameA);
    REQUIRE (pm.bankStatus() == BankStatus::Factory);
    const auto start = pm.programEpoch();

    constexpr std::uint32_t kRestores = 20000;
    constexpr int kReaders = 3;
    constexpr long kSamplesPerYield = 16;
    std::atomic<bool> stop { false }, writerFinished { false };
    std::atomic<std::uint32_t> done { 0 };
    std::vector<ReaderTally> tallies (static_cast<size_t> (kReaders));
    std::vector<std::thread> threads;
    {
        const JoinAllOnExit joiner { threads, stop };
        for (int r = 0; r < kReaders; ++r)
            threads.emplace_back ([&, r] {
                auto& t = tallies[static_cast<size_t> (r)];
                for (long n = 1;; ++n)
                {
                    // Read before the sample: when set, no restore runs during this sample, so it is kept.
                    const bool last = writerFinished.load (std::memory_order_acquire) || stop.load (std::memory_order_relaxed);
                    const auto e1 = pm.programEpoch();
                    const auto name = pm.currentName();
                    const auto status = pm.bankStatus();
                    if (pm.programEpoch() == e1) // else a restore completed meanwhile: the sample is not of one moment
                    {
                        ++t.kept;
                        const bool isB = ((e1 - start) & 1u) != 0;
                        if ((name != (isB ? nameB : nameA) || status != (isB ? BankStatus::Pending : BankStatus::Factory)) && t.wrong++ == 0)
                        {
                            t.firstWrongStep = e1 - start;
                            t.firstWrongName = name;
                        }
                    }
                    if (last)
                        return;
                    if (n % kSamplesPerYield == 0)
                        std::this_thread::yield();
                }
            });
        threads.emplace_back ([&] {
            for (std::uint32_t k = 1; k <= kRestores && ! stop.load (std::memory_order_relaxed); ++k)
            {
                restore ((k & 1u) != 0 ? infoB : infoA);
                done.store (k);
            }
            writerFinished.store (true, std::memory_order_release);
        });
        for (auto& t : threads) // the normal path: no time limit; the readers end after the writer
            t.join();
    }

    long kept = 0, wrong = 0;
    juce::String first;
    for (const auto& t : tallies)
    {
        kept += t.kept;
        wrong += t.wrong;
        if (t.wrong > 0 && first.isEmpty())
            first = "counter +" + juce::String (t.firstWrongStep) + " with the name \"" + t.firstWrongName + "\"";
    }
    INFO ("restores done: " << done.load() << " of " << kRestores << "; samples kept: " << kept << ", wrong: " << wrong
                            << (first.isEmpty() ? juce::String() : "; first wrong: " + first));
    CHECK (done.load() == kRestores);
    for (const auto& t : tallies)
        CHECK (t.kept > 0); // by construction: each reader's last sample, after the writer finished
    CHECK (wrong == 0);
    CHECK (pm.programEpoch() - start == kRestores);
    CHECK (pm.currentName() == nameA); // kRestores is even: A was restored last
    CHECK (pm.bankStatus() == BankStatus::Factory);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentIndex() == 0);
}

// ---------------------------------------------------------------------------------------------------
// R37: a save never replaces a symbolic link by a plain file (T-16)
// ---------------------------------------------------------------------------------------------------
namespace
{
using vs::tsupport::entriesOf;
using vs::tsupport::fsPath;
using vs::tsupport::isLink;
using vs::tsupport::makeLink;
using vs::tsupport::readAsTheSystemOpens;

const char* const kNoLinks = "symbolic links cannot be created here (a privilege on Windows)";

using Names = std::vector<std::string>;

const juce::String kLinkInBanks = "Songs cannot open a bank through a link in the Banks folder: choose another file name";
const juce::String kSpecialFile = "Not an ordinary file: not saved";

Program readProgramFile (PresetRig& rig, const juce::File& f)
{
    std::string data;
    REQUIRE (readPresetFile (f, rig.schema().instrument().fileCap(), true, data).isEmpty());
    auto parsed = parseProgram (rig.schema(), data);
    REQUIRE (parsed.ok);
    return parsed.value;
}

/** R37 itself: the program the system finds through `link` with plain file I/O ("" if there is none). */
juce::String nameThroughLink (PresetRig& rig, const juce::File& link)
{
    const auto parsed = parseProgram (rig.schema(), readAsTheSystemOpens (link));
    return parsed.ok ? juce::String (parsed.value.meta.name) : juce::String();
}

/** For the messages of a failed check: where a save onto `link` would go. */
std::string resolvedTarget (const juce::File& link)
{
    juce::File target;
    const auto refusal = resolveSaveTarget (link, true, target);
    return (refusal.isEmpty() ? target.getFullPathName() : "refused: " + refusal).toStdString();
}

juce::File emptyFolder (PresetRig& rig, const juce::String& name)
{
    const auto folder = rig.temp / name;
    REQUIRE (folder.createDirectory());
    return folder;
}
} // namespace

TEST_CASE ("Saves through links: a program file link is written through and stays a link", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto real = emptyFolder (rig, "Elsewhere").getChildFile ("real.vsprog");
    pm.initialise(); // in no slot: the program takes the file's name (R6)
    REQUIRE (pm.saveProgramFile (real, "Old").isEmpty());
    const auto link = emptyFolder (rig, "Programs").getChildFile ("link.vsprog");
    if (! makeLink (link, fsPath (real)))
        SKIP (kNoLinks);

    CHECK (pm.saveProgramFile (link, "New") == juce::String());
    CHECK (isLink (link));
    CHECK (readProgramFile (rig, real).meta.name == "New");
    CHECK (entriesOf (real.getParentDirectory()) == Names { "real.vsprog" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "link.vsprog" });
    CHECK (pm.currentName() == "New");
}

TEST_CASE ("Saves through links: a chain of two links is followed to its end", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto real = emptyFolder (rig, "End").getChildFile ("real.vsprog");
    REQUIRE (pm.saveProgramFile (real, "Old").isEmpty());
    const auto middle = emptyFolder (rig, "Middle").getChildFile ("middle.vsprog");
    const auto link = emptyFolder (rig, "Programs").getChildFile ("link.vsprog");
    if (! makeLink (middle, fsPath (real)) || ! makeLink (link, fsPath (middle)))
        SKIP (kNoLinks);

    CHECK (pm.saveProgramFile (link, "New") == juce::String());
    CHECK (isLink (link));
    CHECK (isLink (middle));
    CHECK (readProgramFile (rig, real).meta.name == "New");
    CHECK (entriesOf (real.getParentDirectory()) == Names { "real.vsprog" });
    CHECK (entriesOf (middle.getParentDirectory()) == Names { "middle.vsprog" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "link.vsprog" });
}

TEST_CASE ("Saves through links: a dangling link whose target's folder exists creates the target", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto real = emptyFolder (rig, "Elsewhere").getChildFile ("notyet.vsprog");
    const auto link = emptyFolder (rig, "Programs").getChildFile ("link.vsprog");
    if (! makeLink (link, fsPath (real)))
        SKIP (kNoLinks);

    CHECK (pm.saveProgramFile (link, "New") == juce::String());
    CHECK (isLink (link));
    REQUIRE (real.existsAsFile());
    CHECK (readProgramFile (rig, real).meta.name == "New");
    CHECK (entriesOf (real.getParentDirectory()) == Names { "notyet.vsprog" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "link.vsprog" });
}

TEST_CASE ("Saves through links: a link that cannot be followed or names a folder is refused", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto programs = emptyFolder (rig, "Programs");
    const auto link = programs.getChildFile ("link.vsprog");
    juce::String expected;
    Names names { "link.vsprog" };

    SECTION ("its target's folder does not exist")
    {
        if (! makeLink (link, fsPath ((rig.temp / "Missing").getChildFile ("real.vsprog"))))
            SKIP (kNoLinks);
        expected = "The folder the link points to does not exist (link.vsprog)";
    }
    SECTION ("a loop")
    {
        if (! makeLink (link, fsPath (programs.getChildFile ("other.vsprog"))) || ! makeLink (programs.getChildFile ("other.vsprog"), fsPath (link)))
            SKIP (kNoLinks);
        expected = "The link cannot be followed (link.vsprog)";
        names = { "link.vsprog", "other.vsprog" };
    }
    SECTION ("a folder")
    {
        if (! makeLink (link, fsPath (emptyFolder (rig, "Folder")), true))
            SKIP (kNoLinks);
        expected = "That is a folder, not a file (link.vsprog)";
    }
    const bool linksToFolder = (rig.temp / "Folder").isDirectory();

    const auto before = stateOf (rig);
    CHECK (pm.saveProgramFile (link, "New") == expected);
    CHECK (isLink (link));
    CHECK (entriesOf (programs) == names);
    CHECK_FALSE ((rig.temp / "Missing").exists());
    if (linksToFolder)
        CHECK (entriesOf (rig.temp / "Folder").empty());
    CHECK (stateOf (rig) == before);
}

TEST_CASE ("Saves through links: a link to a read-only file is refused; nothing changes", "[presets][save-safety][links]")
{
    PresetRig rig;
    if (! readOnlyStopsWrites (rig))
        SKIP ("read-only does not stop a write here (a user with root rights)");
    auto& pm = rig.presets();
    const auto real = emptyFolder (rig, "Elsewhere").getChildFile ("real.vsprog");
    REQUIRE (pm.saveProgramFile (real, "Old").isEmpty());
    const auto link = emptyFolder (rig, "Programs").getChildFile ("link.vsprog");
    if (! makeLink (link, fsPath (real)))
        SKIP (kNoLinks);
    const auto bytes = readText (real);
    const ReadOnlyScope ro (real);
    const auto before = stateOf (rig);

    checkReadOnlyAnswer (pm.saveProgramFile (link, "New"), link);
    CHECK (isLink (link));
    CHECK (readText (real) == bytes);
    CHECK_FALSE (real.hasWriteAccess());
    CHECK (entriesOf (real.getParentDirectory()) == Names { "real.vsprog" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "link.vsprog" });
    CHECK (stateOf (rig) == before);
}

TEST_CASE ("Saves through links: every save onto a file the user chose writes through", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto elsewhere = emptyFolder (rig, "Elsewhere");
    const auto shown = elsewhere.getChildFile ("real.vsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, shown, "Real").isEmpty());
    const auto tone = elsewhere.getChildFile ("real.vstone");
    REQUIRE (pm.saveToneFile (tone, 0, "Old").isEmpty());
    const auto link = emptyFolder (rig, "Links").getChildFile ("link.vsbank");
    const auto toneLink = link.getSiblingFile ("link.vstone");
    if (! makeLink (link, fsPath (shown)) || ! makeLink (toneLink, fsPath (tone)))
        SKIP (kNoLinks);
    pm.setBank ({}, juce::File());
    REQUIRE (pm.selectProgram (0));

    const auto written = [&] (int slot) { return readBankFile (rig, shown).programs[static_cast<size_t> (slot)].meta.name; };
    SECTION ("a tone file")
    {
        CHECK (pm.saveToneFile (toneLink, 0, "Toned") == juce::String());
        CHECK (juce::String (readText (tone)).contains ("Toned"));
    }
    SECTION ("a copy of the bank")
    {
        CHECK (pm.saveBankCopy (link, "Copied") == juce::String());
        CHECK (readBankFile (rig, shown).name == "Copied");
    }
    SECTION ("a new bank file")
    {
        CHECK (pm.createBankFile (link, "Created", 2, "Stored") == juce::String());
        CHECK (written (2) == "Stored");
    }
    SECTION ("into a bank file of the user's, then in place and a rename")
    {
        CHECK (pm.storeInBankFile (link, 3, "Into") == juce::String());
        CHECK (written (3) == "Into");
        CHECK (isLink (link));
        CHECK (pm.storeInBank (4, "In place") == juce::String());
        CHECK (written (4) == "In place");
        CHECK (isLink (link));
        CHECK (pm.renameProgram (5, "Renamed") == juce::String());
        CHECK (written (5) == "Renamed");
    }
    SECTION ("a bank loaded through the link, then in place")
    {
        REQUIRE (pm.loadBankFile (link).isEmpty());
        CHECK (pm.storeInBank (4, "In place") == juce::String());
        CHECK (written (4) == "In place");
    }
    CHECK (isLink (link));
    CHECK (isLink (toneLink));
    CHECK (entriesOf (elsewhere) == Names { "real.vsbank", "real.vstone" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "link.vsbank", "link.vstone" });
}

TEST_CASE ("Saves through links: a copy onto a link to the bank shown is refused", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = inBanks (rig, "Shown");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, shown, "Shown").isEmpty());
    const auto link = emptyFolder (rig, "Links").getChildFile ("link.vsbank");
    if (! makeLink (link, fsPath (shown)))
        SKIP (kNoLinks);
    const auto bytes = readText (shown);

    CHECK (pm.saveBankCopy (link, "Other") == "That is the file of the bank shown. Choose another file name for the copy.");
    CHECK (readText (shown) == bytes);
    CHECK (isLink (link));
}

// ---------------------------------------------------------------------------------------------------
// A save that would replace the file of the bank shown with something else (B-22)
// ---------------------------------------------------------------------------------------------------
namespace
{
juce::String newBankRefusal (const juce::String& fileName)
{
    return "\"" + fileName + "\" is the file of your bank \"Shown Bank\", which is shown: a new bank file would replace all its programs. "
           "Choose another name, or use \"Save as...\" and \"Into your bank\" to store this program in a slot.";
}

/** "Shown Bank" in `file`, shown, its 64 programs named after their slots, the current program slot 3, changed. */
void showNamedBank (PresetRig& rig, const juce::File& file)
{
    auto& pm = rig.presets();
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Shown Bank").isEmpty());
    for (int s = 0; s < pm.bankSize(); ++s)
        REQUIRE (pm.renameProgram (s, "Kept " + juce::String (s)).isEmpty());
    REQUIRE (pm.selectProgram (3));
    rig.setAll (randomProgram (rig.schema(), 5, "Mine").values);
    REQUIRE (pm.isModified());
}

/** `save` is refused with `message`; the bank's file, the bank shown, its programs and the current program stay. */
void checkBankKept (PresetRig& rig, const juce::File& shown, const juce::String& message, const std::function<juce::String()>& save)
{
    auto& pm = rig.presets();
    const auto bytes = readText (shown);
    const auto before = stateOf (rig);
    CHECK (save() == message);
    CHECK (readText (shown) == bytes);
    CHECK (stateOf (rig) == before);
    CHECK (pm.bankFile() != juce::File());
    for (int s = 0; s < pm.bankSize(); ++s)
        CHECK (pm.programName (s) == "Kept " + juce::String (s));
}
} // namespace

TEST_CASE ("Saves: a new bank file is never written onto the file of the bank shown", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = inBanks (rig, "Shown");
    showNamedBank (rig, shown);

    // The same file, also named by another path to it.
    for (const auto& f : { shown, (rig.temp / "Banks").getChildFile ("..").getChildFile ("Banks").getChildFile ("Shown.vsbank") })
        checkBankKept (rig, shown, newBankRefusal ("Shown.vsbank"), [&] { return pm.createBankFile (f, "Other", 0, "Zero"); });

    // Onto another bank file that exists, as before.
    const auto other = inBanks (rig, "Other");
    REQUIRE (pm.saveBankCopy (other, "Other").isEmpty());
    CHECK (pm.createBankFile (other, "Replaced", 0, "Zero") == juce::String());
    CHECK (pm.bankFile() == other);
    CHECK (readBankFile (rig, other).name == "Replaced");

    // While the factory bank is shown, no file is the shown bank's.
    pm.setBank ({}, juce::File());
    CHECK (pm.createBankFile (shown, "Anew", 0, "Zero") == juce::String());
    CHECK (readBankFile (rig, shown).name == "Anew");
}

TEST_CASE ("Saves: a program or tone file is never written onto the file of the bank shown", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = inBanks (rig, "Shown");
    showNamedBank (rig, shown);
    const juce::String start = "\"Shown.vsbank\" is the file of your bank \"Shown Bank\", which is shown: a ";
    const juce::String end = " file saved there would replace all its programs. Choose another name.";

    checkBankKept (rig, shown, start + "program" + end, [&] { return pm.saveProgramFile (shown, "Prog"); });
    checkBankKept (rig, shown, start + "tone" + end, [&] { return pm.saveToneFile (shown, 0, "Tone"); });
}

TEST_CASE ("Saves through links: a new bank, program or tone file is not written onto the bank shown", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = emptyFolder (rig, "Elsewhere").getChildFile ("Shown.vsbank");
    showNamedBank (rig, shown);
    const auto links = emptyFolder (rig, "Links");
    const auto link = links.getChildFile ("link.vsbank");
    const auto program = links.getChildFile ("link.vsprog");
    const auto folder = links.getChildFile ("folder");
    if (! makeLink (link, fsPath (shown)) || ! makeLink (program, fsPath (shown)) || ! makeLink (folder, fsPath (shown.getParentDirectory()), true))
        SKIP (kNoLinks);

    checkBankKept (rig, shown, newBankRefusal ("link.vsbank"), [&] { return pm.createBankFile (link, "Other", 0, "Zero"); });
    checkBankKept (rig, shown, newBankRefusal ("Shown.vsbank"),
                   [&] { return pm.createBankFile (folder.getChildFile ("Shown.vsbank"), "Other", 0, "Zero"); });
    checkBankKept (rig, shown,
                   "\"link.vsprog\" is the file of your bank \"Shown Bank\", which is shown: a program file saved there would replace all "
                   "its programs. Choose another name.",
                   [&] { return pm.saveProgramFile (program, "Prog"); });
    CHECK (isLink (link));
    CHECK (isLink (program));
}

// (b): a bank found by name in the banks folder is never read through a link, so it is never written through one.
TEST_CASE ("Saves through links: a bank found by name that is a link by now is not written", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto session = makeSession (rig); // "Session.vsbank" in Banks, slot 9
    rig.proc.setStateInformation (session.state.getData(), static_cast<int> (session.state.getSize()));
    pm.pollRequests();
    REQUIRE (pm.bankStatus() == BankStatus::User);
    const auto inFolder = inBanks (rig, "Session");
    const auto moved = emptyFolder (rig, "Elsewhere").getChildFile ("moved.vsbank");
    REQUIRE (inFolder.moveFileTo (moved));
    if (! makeLink (inFolder, fsPath (moved)))
        SKIP (kNoLinks);
    const auto bytes = readText (moved);
    const auto before = stateOf (rig);
    const auto expected = juce::String ("The file is a link: not saved (Session.vsbank)");

    SECTION ("store in place") { CHECK (pm.storeInBank (9, "Stored") == expected); }
    SECTION ("a host's rename") { CHECK (pm.renameProgram (9, "Renamed") == expected); }
    CHECK (isLink (inFolder));
    CHECK (readText (moved) == bytes);
    CHECK (entriesOf (moved.getParentDirectory()) == Names { "moved.vsbank" });
    CHECK (entriesOf (inFolder.getParentDirectory()) == Names { "Session.vsbank" });
    CHECK (stateOf (rig) == before);
}

TEST_CASE ("Saves through links: a relative link target is taken from the link's real folder", "[presets][save-safety][links]")
{
    const bool dangling = GENERATE (false, true);
    PresetRig rig;
    auto& pm = rig.presets();
    const auto elsewhere = emptyFolder (rig, "Deep/Elsewhere");
    const auto programs = emptyFolder (rig, "Deep/Programs");
    const auto real = elsewhere.getChildFile ("real.vsprog");
    if (! dangling)
        REQUIRE (pm.saveProgramFile (real, "Old").isEmpty());
    auto link = programs.getChildFile ("link.vsprog");
    if (! makeLink (link, std::filesystem::path ("..") / "Elsewhere" / "real.vsprog"))
        SKIP (kNoLinks);
    const auto shortcut = rig.temp / "Shortcut"; // <temp>/Elsewhere does not exist: ".." must not be taken from here

    SECTION ("in the link's own folder") {}
    SECTION ("reached through a linked folder, where \"..\" means the real parent")
    {
        if (! makeLink (shortcut, fsPath (programs), true))
            SKIP (kNoLinks);
        link = shortcut.getChildFile ("link.vsprog");
    }
    SECTION ("the second link of a chain, reached through a linked folder")
    {
        const auto first = emptyFolder (rig, "First").getChildFile ("first.vsprog");
        if (! makeLink (shortcut, fsPath (programs), true) || ! makeLink (first, fsPath (shortcut.getChildFile ("link.vsprog"))))
            SKIP (kNoLinks);
        link = first;
    }
    CAPTURE (dangling, link.getFullPathName().toStdString(), resolvedTarget (link));
    REQUIRE (nameThroughLink (rig, link) == (dangling ? "" : "Old"));

    CHECK (pm.saveProgramFile (link, "New") == juce::String());
    CHECK (nameThroughLink (rig, link) == "New");
    CHECK (isLink (link));
    CHECK (isLink (programs.getChildFile ("link.vsprog")));
    CHECK (entriesOf (elsewhere) == Names { "real.vsprog" });
    CHECK (entriesOf (programs) == Names { "link.vsprog" });
    CHECK (readProgramFile (rig, real).meta.name == "New");
}

TEST_CASE ("Saves through links: a plain file is replaced as before", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = emptyFolder (rig, "Programs").getChildFile ("plain.vsprog");
    REQUIRE (pm.saveProgramFile (file, "Old").isEmpty());

    CHECK (pm.saveProgramFile (file, "New") == juce::String());
    CHECK_FALSE (isLink (file));
    CHECK (readProgramFile (rig, file).meta.name == "New");
    CHECK (entriesOf (file.getParentDirectory()) == Names { "plain.vsprog" });
}

// ---------------------------------------------------------------------------------------------------
// R37, the independent review of T-16. A hidden test (tag [.t16-review-open]) shows an open finding.
// ---------------------------------------------------------------------------------------------------
TEST_CASE ("Saves through links, review: the temporary file is made next to the target only", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto targets = emptyFolder (rig, "Elsewhere"), programs = emptyFolder (rig, "Programs");
    const auto real = targets.getChildFile ("real.vsprog"), link = programs.getChildFile ("link.vsprog");
    REQUIRE (pm.saveProgramFile (real, "Old").isEmpty());
    if (! makeLink (link, fsPath (real)))
        SKIP (kNoLinks);
    const auto bytes = readText (real);

    SECTION ("the link's folder is read-only: written")
    {
        const ReadOnlyScope ro (programs);
        if (! ro.effective)
            SKIP ("a read-only folder does not stop a write here");
        CHECK (pm.saveProgramFile (link, "New") == juce::String());
        CHECK (readProgramFile (rig, real).meta.name == "New");
    }
    SECTION ("the target's folder is read-only: refused, nothing changes")
    {
        const ReadOnlyScope ro (targets);
        if (! ro.effective)
            SKIP ("a read-only folder does not stop a write here");
        const auto before = stateOf (rig);
        CHECK (pm.saveProgramFile (link, "New") == "The file could not be written (link.vsprog)");
        CHECK (readText (real) == bytes);
        CHECK (stateOf (rig) == before);
    }
    CHECK (isLink (link));
    CHECK (entriesOf (targets) == Names { "real.vsprog" });
    CHECK (entriesOf (programs) == Names { "link.vsprog" });
}

TEST_CASE ("Saves through links, review: odd link texts", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto programs = emptyFolder (rig, "Programs"), elsewhere = emptyFolder (rig, "Elsewhere");
    const auto link = programs.getChildFile ("link.vsprog");
    std::filesystem::path text;
    juce::File made; // the file the system creates through the link; none: the save is refused

    SECTION ("a link to a link to a missing file")
    {
        made = elsewhere.getChildFile ("new.vsprog");
        if (! makeLink (elsewhere.getChildFile ("middle.vsprog"), "new.vsprog"))
            SKIP (kNoLinks);
        text = fsPath (elsewhere.getChildFile ("middle.vsprog"));
    }
    // ".." in a link's text: Windows removes it together with the name before it, by the text alone ("Creating
    // Symbolic Links" in its documentation); the other systems follow the name first and then go to its parent.
    SECTION ("\"..\" after a linked folder")
    {
        const auto deep = emptyFolder (rig, "Elsewhere/Deep");
        if (! makeLink (programs.getChildFile ("deep"), fsPath (deep), true))
            SKIP (kNoLinks);
        text = std::filesystem::path ("deep") / ".." / "new.vsprog";
#if JUCE_WINDOWS
        made = programs.getChildFile ("new.vsprog");
#else
        made = elsewhere.getChildFile ("new.vsprog");
#endif
    }
    SECTION ("\"..\" after a missing folder")
    {
        text = std::filesystem::path ("missing") / ".." / "new.vsprog";
#if JUCE_WINDOWS
        made = programs.getChildFile ("new.vsprog");
#endif
    }
    SECTION ("itself") { text = "link.vsprog"; }
    SECTION ("a missing name with a slash at its end") { text = "../Elsewhere/new.vsprog/"; }
    SECTION ("a missing name taken for a folder") { text = "../Elsewhere/new.vsprog/."; }
    SECTION ("its own folder") { text = "."; }
    SECTION ("the parent folder") { text = ".."; }

    if (! makeLink (link, text))
        SKIP (kNoLinks);
    const bool written = made != juce::File();
    auto inPrograms = entriesOf (programs), inElsewhere = entriesOf (elsewhere);
    if (written)
    {
        auto& names = made.getParentDirectory() == programs ? inPrograms : inElsewhere;
        names.push_back ("new.vsprog");
        std::sort (names.begin(), names.end());
    }
    CAPTURE (text.string(), resolvedTarget (link));
    REQUIRE (nameThroughLink (rig, link) == "");

    const auto answer = pm.saveProgramFile (link, "New");
    CAPTURE (answer);
    CHECK (answer.isEmpty() == written);
    CHECK (nameThroughLink (rig, link) == (written ? "New" : ""));
    CHECK (isLink (link));
    CHECK (entriesOf (programs) == inPrograms);
    CHECK (entriesOf (elsewhere) == inElsewhere);
    if (written)
        CHECK (readProgramFile (rig, made).meta.name == "New");
}

TEST_CASE ("Saves through links, review: a plain file in a linked folder is replaced there", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto elsewhere = emptyFolder (rig, "Elsewhere");
    const auto shortcut = rig.temp / "Shortcut";
    if (! makeLink (shortcut, fsPath (elsewhere), true))
        SKIP (kNoLinks);
    CHECK (pm.saveProgramFile (shortcut.getChildFile ("plain.vsprog"), "One") == juce::String());
    CHECK (pm.saveProgramFile (shortcut.getChildFile ("plain.vsprog"), "Two") == juce::String());
    CHECK (isLink (shortcut));
    CHECK (entriesOf (elsewhere) == Names { "plain.vsprog" });
    CHECK (readProgramFile (rig, elsewhere.getChildFile ("plain.vsprog")).meta.name == "Two");
}

TEST_CASE ("Saves through links, review: after a refusal by name the bank can be saved elsewhere and chosen by hand", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto session = makeSession (rig);
    const auto restore = [&] {
        rig.proc.setStateInformation (session.state.getData(), static_cast<int> (session.state.getSize()));
        pm.pollRequests();
    };
    restore();
    REQUIRE (pm.bankStatus() == BankStatus::User);
    const auto inFolder = inBanks (rig, "Session");
    const auto moved = emptyFolder (rig, "Elsewhere").getChildFile ("moved.vsbank");
    REQUIRE (inFolder.moveFileTo (moved));
    if (! makeLink (inFolder, fsPath (moved)))
        SKIP (kNoLinks);
    const auto refusal = juce::String ("The file is a link: not saved (Session.vsbank)");
    REQUIRE (pm.storeInBank (9, "No") == refusal);

    const auto copy = inBanks (rig, "Copy");
    CHECK (pm.saveBankCopy (copy, "Copy") == juce::String());
    CHECK (copy.existsAsFile());
    CHECK (pm.storeInBank (9, "No") == refusal); // the copy changed nothing (R15)

    // Chosen by hand it is still a link in the Banks folder: it can be read, not written.
    const auto bytes = readText (moved);
    SECTION ("stored into the same link, chosen in the dialog")
    {
        CHECK (pm.storeInBankFile (inFolder, 8, "Hand") == kLinkInBanks + " (Session.vsbank)");
        CHECK (pm.storeInBank (9, "No") == refusal);
    }
    SECTION ("loaded by hand")
    {
        CHECK (pm.loadBankFile (inFolder) == juce::String());
        CHECK (pm.storeInBank (9, "No") == kLinkInBanks + " (Session.vsbank)");
    }
    CHECK (isLink (inFolder));
    CHECK (readText (moved) == bytes);
    CHECK (entriesOf (moved.getParentDirectory()) == Names { "moved.vsbank" });

    // The copy under a plain name is the way on: chosen by hand, it takes the store.
    CHECK (pm.storeInBankFile (copy, 9, "Yes") == juce::String());
    CHECK (readBankFile (rig, copy).programs[9].meta.name == "Yes");

    // A session that names the link: not read (6b.4), so there is no bank to store in and nothing is written.
    restore();
    CHECK (pm.bankStatus() == BankStatus::Missing);
    CHECK (pm.storeInBank (9, "No").startsWith ("Factory programs cannot be changed."));
    CHECK (readText (moved) == bytes);
}

#if ! JUCE_WINDOWS
TEST_CASE ("Saves through links, review: a link to the null device is refused", "[presets][save-safety][links]")
{
    PresetRig rig;
    if (! readOnlyStopsWrites (rig))
        SKIP ("never as a user with root rights: the device could be replaced");
    auto& pm = rig.presets();
    const auto link = emptyFolder (rig, "Programs").getChildFile ("link.vsprog");
    REQUIRE (makeLink (link, "/dev/null"));
    CHECK (pm.saveProgramFile (link, "New").isNotEmpty());
    CHECK (isLink (link));
    CHECK (std::filesystem::is_character_file ("/dev/null"));
}

TEST_CASE ("Saves through links, review: a link to a pipe does not replace the pipe", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto pipe = emptyFolder (rig, "Elsewhere").getChildFile ("pipe");
    REQUIRE (::mkfifo (pipe.getFullPathName().toRawUTF8(), 0600) == 0);
    const auto link = emptyFolder (rig, "Programs").getChildFile ("link.vsprog");
    REQUIRE (makeLink (link, fsPath (pipe)));
    const auto before = stateOf (rig);
    CHECK (pm.saveProgramFile (link, "New") == kSpecialFile + " (link.vsprog)");
    CHECK (isLink (link));
    CHECK (std::filesystem::is_fifo (fsPath (pipe)));
    CHECK (entriesOf (pipe.getParentDirectory()) == Names { "pipe" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "link.vsprog" });
    CHECK (stateOf (rig) == before);
}

TEST_CASE ("Saves: a pipe chosen as the file is not replaced", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto pipe = emptyFolder (rig, "Programs").getChildFile ("pipe.vsprog");
    REQUIRE (::mkfifo (pipe.getFullPathName().toRawUTF8(), 0600) == 0);
    const auto before = stateOf (rig);
    CHECK (pm.saveProgramFile (pipe, "New") == kSpecialFile + " (pipe.vsprog)");
    CHECK (std::filesystem::is_fifo (fsPath (pipe)));
    CHECK (entriesOf (pipe.getParentDirectory()) == Names { "pipe.vsprog" });
    CHECK (stateOf (rig) == before);
}
#endif

TEST_CASE ("Saves through links, review: a copy onto the bank shown through a linked folder is refused", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = inBanks (rig, "Shown");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, shown, "Shown").isEmpty());
    const auto shortcut = rig.temp / "Shortcut";
    if (! makeLink (shortcut, fsPath (shown.getParentDirectory()), true))
        SKIP (kNoLinks);
    CHECK (pm.saveBankCopy (shortcut.getChildFile ("Shown.vsbank"), "Other")
           == "That is the file of the bank shown. Choose another file name for the copy.");
    CHECK (readBankFile (rig, shown).name == "Shown");
}

// A hard link is another name of the same file, not the same path: the copy replaces that name alone.
TEST_CASE ("Saves through links: a copy onto a hard link to the bank shown is written", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = inBanks (rig, "Shown");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, shown, "Shown").isEmpty());
    const auto other = emptyFolder (rig, "Elsewhere").getChildFile ("hard.vsbank");
    std::error_code ec;
    std::filesystem::create_hard_link (fsPath (shown), fsPath (other), ec);
    if (ec)
        SKIP ("hard links cannot be created here");
    const auto bytes = readText (shown);

    CHECK (pm.saveBankCopy (other, "Other") == juce::String());
    CHECK (readBankFile (rig, other).name == "Other");
    CHECK (readText (shown) == bytes);
}

TEST_CASE ("Saves through links, review: a song finds the bank saved onto a link in the Banks folder", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto real = emptyFolder (rig, "Elsewhere").getChildFile ("real.vsbank");
    REQUIRE (pm.createBankFile (real, "Real", 2, "Mine").isEmpty());
    const auto link = inBanks (rig, "Linked");
    if (! makeLink (link, fsPath (real)))
        SKIP (kNoLinks);
    REQUIRE (link.getParentDirectory() == pm.getLocations().banks());
    pm.setBank ({}, juce::File()); // else a new bank onto the link is refused as the bank shown
    const auto bytes = readText (real);
    const auto before = stateOf (rig);

    CHECK (pm.createBankFile (link, "Linked", 2, "Mine") == kLinkInBanks + " (Linked.vsbank)");
    CHECK (isLink (link));
    CHECK (readText (real) == bytes);
    CHECK (entriesOf (real.getParentDirectory()) == Names { "real.vsbank" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "Linked.vsbank" });
    CHECK (stateOf (rig) == before);

    // Under a plain name in the same folder, the song finds the bank.
    REQUIRE (pm.createBankFile (inBanks (rig, "Plain"), "Plain", 2, "Mine").isEmpty());
    juce::MemoryBlock state;
    rig.proc.getStateInformation (state);
    pm.setBank ({}, juce::File());
    rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    pm.pollRequests();
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK (pm.bankName() == "Plain");
}

TEST_CASE ("Saves through links: no save of a bank goes onto a link in the Banks folder", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto real = emptyFolder (rig, "Elsewhere").getChildFile ("real.vsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, real, "Real").isEmpty());
    pm.setBank ({}, juce::File()); // else a copy onto the link is refused as the bank shown
    const auto link = inBanks (rig, "Linked");
    bool dangling = false;
    SECTION ("the link's file exists") {}
    SECTION ("a dangling link") { dangling = true; }
    const auto target = dangling ? real.getSiblingFile ("notyet.vsbank") : real;
    if (! makeLink (link, fsPath (target)))
        SKIP (kNoLinks);
    const auto bytes = readText (real);
    const auto refusal = kLinkInBanks + " (Linked.vsbank)";
    auto before = stateOf (rig);

    CHECK (pm.createBankFile (link, "New", 2, "Mine") == refusal);
    CHECK (pm.saveBankCopy (link, "Copy") == refusal);
    CHECK (stateOf (rig) == before);
    if (! dangling)
    {
        CHECK (pm.storeInBankFile (link, 3, "Into") == refusal);
        CHECK (stateOf (rig) == before);
        REQUIRE (pm.loadBankFile (link).isEmpty()); // a chosen file is read through its link
        before = stateOf (rig);
        CHECK (pm.storeInBank (4, "In place") == refusal);
        CHECK (pm.renameProgram (5, "Renamed") == refusal);
        CHECK (stateOf (rig) == before);
    }
    CHECK (isLink (link));
    CHECK (readText (real) == bytes);
    CHECK_FALSE (real.getSiblingFile ("notyet.vsbank").exists());
    CHECK (entriesOf (real.getParentDirectory()) == Names { "real.vsbank" });
    CHECK (entriesOf (link.getParentDirectory()) == Names { "Linked.vsbank" });
}

TEST_CASE ("Saves through links: program and tone files on a link in the Banks folder are written through", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto elsewhere = emptyFolder (rig, "Elsewhere");
    const auto banks = emptyFolder (rig, "Banks");
    const auto program = banks.getChildFile ("link.vsprog"), tone = banks.getChildFile ("link.vstone");
    if (! makeLink (program, fsPath (elsewhere.getChildFile ("real.vsprog")))
        || ! makeLink (tone, fsPath (elsewhere.getChildFile ("real.vstone"))))
        SKIP (kNoLinks);
    CHECK (pm.saveProgramFile (program, "New") == juce::String());
    CHECK (pm.saveToneFile (tone, 0, "Toned") == juce::String());
    CHECK (isLink (program));
    CHECK (isLink (tone));
    CHECK (entriesOf (elsewhere) == Names { "real.vsprog", "real.vstone" });
}

// The helpers the assertions above rest on: an error is neither "no link" nor "an empty folder".
TEST_CASE ("Saves through links: the test helpers report what they cannot read", "[presets][save-safety][links]")
{
    PresetRig rig;
    const auto missing = rig.temp / "Nothing";
    CHECK_FALSE (entriesOf (missing).empty());
    CHECK_THROWS (isLink (missing));
}

// ---------------------------------------------------------------------------------------------------
// Independent review of B-21 to B-24
// ---------------------------------------------------------------------------------------------------
TEST_CASE ("Saving review: a refused new bank leaves no trace, whatever spelling of the shown file is used", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto folder = emptyFolder (rig, "Banks");
    // On disk with a decomposed A-umlaut, as an archive made on an older system unpacks it.
    const auto shown = folder.getChildFile (juce::String::fromUTF8 ("A\xCC\x88nna.vsbank"));
    showNamedBank (rig, shown);
    const auto names = entriesOf (folder);
    std::vector<juce::File> spellings { shown, folder.getChildFile (".").getChildFile (shown.getFileName()) };
    for (const auto& name : { juce::String::fromUTF8 ("\xC3\x84nna.vsbank"), juce::String::fromUTF8 ("A\xCC\x88NNA.VSBANK") })
        if (const auto f = folder.getChildFile (name); f.existsAsFile()) // the volume says whether it is the same file
            spellings.push_back (f);
    for (const auto& f : spellings)
    {
        INFO (f.getFullPathName());
        checkBankKept (rig, shown, newBankRefusal (f.getFileName()), [&] { return pm.createBankFile (f, "Other", 0, "Zero", pm.programEpoch()); });
        CHECK (entriesOf (folder) == names); // no temporary file stays
    }
}

TEST_CASE ("Saving review: a hard link to the shown bank takes a new bank and the shown file keeps its programs", "[presets][save-safety][links]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = emptyFolder (rig, "Elsewhere").getChildFile ("Shown.vsbank");
    showNamedBank (rig, shown);
    const auto other = shown.getSiblingFile ("Hard.vsbank");
    std::error_code ec;
    std::filesystem::create_hard_link (fsPath (shown), fsPath (other), ec);
    if (ec)
        SKIP ("no hard links here");
    const auto bytes = readText (shown);
    CHECK (pm.createBankFile (other, "Other", 0, "Zero") == juce::String());
    CHECK (readText (shown) == bytes);
    CHECK (pm.bankFile() == other);
}

TEST_CASE ("Saving review: the shown bank's file deleted or replaced on disk is still refused to a new bank", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto shown = inBanks (rig, "Shown");
    showNamedBank (rig, shown);
    const auto before = stateOf (rig);
    REQUIRE (shown.replaceWithText ("replaced by something else"));
    CHECK (pm.createBankFile (shown, "Other", 0, "Zero") == newBankRefusal ("Shown.vsbank"));
    CHECK (readText (shown) == "replaced by something else");
    REQUIRE (shown.deleteFile());
    CHECK (pm.createBankFile (shown, "Other", 0, "Zero") == newBankRefusal ("Shown.vsbank"));
    CHECK_FALSE (shown.exists());
    CHECK (stateOf (rig) == before);
}

TEST_CASE ("Saving review: a new bank onto the file of a bank a song reports as not found keeps the song's sound, marked changed", "[presets][save-safety]")
{
    juce::MemoryBlock song;
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = inBanks (rig, "Live");
    showNamedBank (rig, file);
    REQUIRE (pm.selectProgram (3));
    const auto sound = rig.raw();
    rig.proc.getStateInformation (song);

    const auto good = readText (file);
    REQUIRE (file.replaceWithText ("damaged")); // the bank cannot be read when the song opens
    rig.proc.setStateInformation (song.getData(), static_cast<int> (song.getSize()));
    pm.pollRequests();
    REQUIRE (pm.bankStatus() == BankStatus::Missing);
    REQUIRE (file.replaceWithText (juce::String::fromUTF8 (good.data(), static_cast<int> (good.size())))); // and is back later

    CHECK (pm.createBankFile (file, "Live", 0, "Zero") == juce::String()); // written after the system's question only
    CHECK (readBankFile (rig, file).programs[3].meta.name == "Init");

    rig.proc.setStateInformation (song.getData(), static_cast<int> (song.getSize()));
    pm.pollRequests();
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK (pm.currentIndex() == 3);
    CHECK (pm.currentName() == "Kept 3");
    CHECK (sameValues (rig.raw(), sound));
    CHECK (pm.isModified()); // R36: the slot is blank now
}

// B-25: every store reads the file again and replaces one slot (R43 of docs/ui/user-bank-design.md).
TEST_CASE ("Saving review: two instances that show one bank file keep each other's stores (B-25)", "[presets][save-safety][user-bank]")
{
    PresetRig one, two;
    two.presets().setLocations (one.presets().getLocations());
    const auto file = inBanks (one, "Shared");
    showNamedBank (one, file);
    REQUIRE (two.presets().loadBankFile (file).isEmpty());
    REQUIRE (one.presets().storeInBank (1, "From one").isEmpty());
    REQUIRE (two.presets().storeInBank (2, "From two").isEmpty());
    CHECK (readBankFile (one, file).programs[1].meta.name == "From one");
    CHECK (readBankFile (one, file).programs[2].meta.name == "From two");
}
