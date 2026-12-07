// The preset manager's saves against everything else that can happen meanwhile (docs/architecture.md 6b.6):
// a host restoring a session on another thread while a file is written, a host saving state at any moment,
// what the bank shows after a store, the host being told, files that must not be written.

#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"
#include "../support/StoredBankScript.h"
#include "../support/UserBank.h"
#include "common/presets/PresetFiles.h"

#include <atomic>
#include <chrono>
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
} // namespace

TEST_CASE ("Saves: a read-only file is refused before anything is written; file and state unchanged", "[presets][save-safety]")
{
    PresetRig rig;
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
        if (! ro.effective)
            SKIP ("read-only does not stop a write here (a user with root rights)");
        const auto bytes = readText (f);
        const auto before = stateOf (rig);
        CHECK (action() == "The file is read-only: " + f.getFileName());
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
TEST_CASE ("Saves: bank files that cannot be stored into or written are refused; nothing changes", "[presets][save-safety]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto banks = rig.temp / "Banks";
    REQUIRE (banks.createDirectory());
    const auto valid = banks.getChildFile ("valid.vsbank");
    REQUIRE (pm.saveBankCopy (valid, "Valid").isEmpty());
    const auto validText = juce::String (readText (valid));

    const auto prepare = [&]
    {
        pm.setBank ({}, juce::File());
        REQUIRE (pm.selectProgram (kSlotDual));
        rig.setAll (randomProgram (schema, 99, "Mine").values);
        REQUIRE (pm.isModified());
    };
    /** `action` on `f` is refused; the file (or its absence) and the manager's state are as before. */
    const auto refused = [&] (const char* label, const juce::File& f, const std::function<juce::String()>& action)
    {
        INFO (label);
        prepare();
        const bool existed = f.exists();
        const bool wasFile = f.existsAsFile();
        const auto bytes = wasFile ? readText (f) : std::string();
        const auto before = stateOf (rig);
        CHECK (action().isNotEmpty());
        CHECK (f.exists() == existed);
        CHECK (f.existsAsFile() == wasFile);
        if (wasFile)
            CHECK (readText (f) == bytes);
        CHECK (stateOf (rig) == before);
    };

    SECTION ("files that are not a bank of this instrument")
    {
        const auto dirFile = banks.getChildFile ("dir.vsbank");
        REQUIRE (dirFile.createDirectory());
        refused ("store: a directory", dirFile, [&] { return pm.storeInBankFile (dirFile, 3); });
        refused ("new bank: onto a directory", dirFile, [&] { return pm.createBankFile (dirFile, "D", 0); });
        refused ("copy: onto a directory", dirFile, [&] { return pm.saveBankCopy (dirFile); });

        const auto other = banks.getChildFile ("other.vsbank");
        const auto otherText = validText.replace ("\"instrument\": \"" + schema.instrument().id + "\"", "\"instrument\": \"b-side\"");
        REQUIRE (otherText != validText);
        REQUIRE (other.replaceWithText (otherText));
        refused ("store: a bank of the other instrument", other, [&] { return pm.storeInBankFile (other, 3); });

        const auto prog = banks.getChildFile ("prog.vsbank");
        REQUIRE (pm.saveProgramFile ((rig.temp / "Programs").getChildFile ("p.vsprog"), "Prog").isEmpty());
        REQUIRE ((rig.temp / "Programs").getChildFile ("p.vsprog").copyFileTo (prog));
        refused ("store: a program file named as a bank", prog, [&] { return pm.storeInBankFile (prog, 3); });

        const auto tone = banks.getChildFile ("tone.vsbank");
        REQUIRE (pm.saveToneFile (tone, 0).isEmpty());
        refused ("store: a tone file named as a bank", tone, [&] { return pm.storeInBankFile (tone, 3); });

        Bank b65 = makeInitBank (schema);
        b65.name = "Big";
        b65.programs.push_back (makeInitProgram (schema));
        const auto big = banks.getChildFile ("b65.vsbank");
        REQUIRE (big.replaceWithText (juce::String (toJson (schema, b65))));
        refused ("store: a bank with 65 programs", big, [&] { return pm.storeInBankFile (big, 3); });

        const auto huge = banks.getChildFile ("huge.vsbank");
        REQUIRE (huge.replaceWithText (validText + juce::String::repeatedString (" ", static_cast<int> (schema.instrument().fileCap()))));
        refused ("store: a bank over the size cap", huge, [&] { return pm.storeInBankFile (huge, 3); });
    }
    SECTION ("a read-only file")
    {
        const auto f = banks.getChildFile ("ro.vsbank");
        REQUIRE (valid.copyFileTo (f));
        const ReadOnlyScope ro (f);
        if (! ro.effective)
            SKIP ("read-only does not stop a write here (a user with root rights)");
        refused ("store: a read-only bank file", f, [&] { return pm.storeInBankFile (f, 3); });
        refused ("new bank: over a read-only file", f, [&] { return pm.createBankFile (f, "N", 0); });
        refused ("copy: over a read-only file", f, [&] { return pm.saveBankCopy (f); });
        CHECK_FALSE (f.hasWriteAccess());
    }
    SECTION ("a read-only folder")
    {
        const auto roDir = rig.temp / "ReadOnly";
        REQUIRE (roDir.createDirectory());
        const auto inside = roDir.getChildFile ("in.vsbank");
        REQUIRE (valid.copyFileTo (inside));
        const ReadOnlyScope ro (roDir);
        if (! ro.effective)
            SKIP ("a read-only folder does not stop a write here (Windows ignores the flag on folders; a user with root rights)");
        refused ("store: a bank in a read-only folder", inside, [&] { return pm.storeInBankFile (inside, 3); });
        refused ("new bank: in a read-only folder", roDir.getChildFile ("new.vsbank"), [&] { return pm.createBankFile (roDir.getChildFile ("new.vsbank"), "N", 0); });
        refused ("copy: into a read-only folder", roDir.getChildFile ("copy.vsbank"), [&] { return pm.saveBankCopy (roDir.getChildFile ("copy.vsbank")); });
    }
}
