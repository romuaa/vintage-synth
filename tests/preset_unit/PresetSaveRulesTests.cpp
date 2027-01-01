// The preset manager's half of docs/architecture.md 6b.6 "Saving and the factory bank" (rules R1 to R10,
// R15 to R17, R20 to R22 of docs/ui/save-design.md). One test per rule; each can fail. The editor's half
// (the Save window, wording, confirmations) is not tested here.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PresetTestHelpers.h"
#include "../support/FactoryBankScript.h"
#include "../support/UserBank.h"
#include "common/presets/PresetActions.h"
#include "common/presets/PresetFiles.h"
#include "vintage/presets/VintagePresets.h"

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

/** A user bank file made from the factory bank, shown, with slot `slot` holding `program` under `name`. */
juce::File makeShownUserBank (PresetRig& rig, const juce::String& name = "Mine", int slot = 9, unsigned seed = 77)
{
    auto& pm = rig.presets();
    const auto file = bankFileIn (rig, name);
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, name).isEmpty());
    rig.setAll (randomProgram (rig.schema(), seed).values);
    REQUIRE (pm.storeInBank (slot, "Stored Here").isEmpty());
    REQUIRE (pm.selectProgram (3));
    return file;
}

Bank readBank (PresetRig& rig, const juce::File& file)
{
    std::string data;
    REQUIRE (readPresetFile (file, rig.schema().instrument().fileCap(), true, data).isEmpty());
    auto parsed = parseBank (rig.schema(), data);
    REQUIRE (parsed.ok);
    return parsed.value;
}

juce::StringArray propertyNames (const juce::ValueTree& t)
{
    juce::StringArray names;
    for (int i = 0; i < t.getNumProperties(); ++i)
        names.add (t.getPropertyName (i).toString());
    names.sort (false);
    return names;
}

void restoreSession (PresetManager& pm, const juce::ValueTree& info)
{
    {
        const juce::ScopedLock sl (pm.writerLock());
        pm.restoreSessionInfo (info);
    }
    pm.sessionRestored();
}
/** The stored values of `slot` of the bank shown, by schema index. */
std::vector<float> slotValues (PresetRig& rig, int slot)
{
    std::vector<float> v;
    for (int i = 0; i < rig.schema().numParams(); ++i)
        v.push_back (rig.presets().slotValue (slot, i));
    return v;
}

/** Parameters outside the excluded set whose value in `a` and `b` differ (to a normalised round trip's precision). */
juce::StringArray valueDifferences (PresetRig& rig, const std::vector<float>& a, const std::vector<float>& b)
{
    juce::StringArray bad;
    for (int i = 0; i < rig.schema().numParams(); ++i)
        if (! rig.schema().isExcluded (i) && ! rig.matches (i, a[static_cast<size_t> (i)], b[static_cast<size_t> (i)]))
            bad.add (rig.schema().spec (i).id);
    return bad;
}

/** A host's setCurrentProgram from a thread of its own: queued, not applied (no poll here). Joined before it returns. */
void requestFromHostThread (PresetRig& rig, int slot)
{
    std::thread host ([&rig, slot] { rig.proc.setCurrentProgram (slot); });
    host.join();
}

/** A user bank shown with slot 5 chosen and edited (a cutoff the stored programs do not have). Returns the bank file. */
juce::File userBankWithSlot5Edited (PresetRig& rig)
{
    auto& pm = rig.presets();
    const auto file = bankFileIn (rig, "Mine");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Mine").isEmpty());
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.37f);
    REQUIRE (pm.isModified());
    REQUIRE (pm.programName (5) != pm.programName (7));
    return file;
}
} // namespace

TEST_CASE ("R1: every action in the factory bank leaves the 64 factory programs as they were (Vintage Synth)", "[presets][save-rules]")
{
    PresetRig rig;
    vs::tsupport::runFactoryBankScript (rig, makeVintageFactoryBank (rig.schema()));
}

TEST_CASE ("R2: in a user bank the grid shows the stored program until the bank file is written", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = makeShownUserBank (rig);
    const auto stored = readBank (rig, file);
    REQUIRE (pm.selectProgram (3));
    rig.setAll (randomProgram (rig.schema(), 5, "Edited").values);
    CHECK (pm.isModified());
    REQUIRE (pm.renameProgram (4, "Other Slot").isEmpty());
    // Not the current program's own name: the bank's stored program.
    CHECK (pm.slotMeta (3).name == stored.programs[3].meta.name);
    CHECK (pm.programName (3) == stored.programs[3].meta.name);
    CHECK (pm.slotMeta (4).name == "Other Slot");
    // A host rename of the current slot writes the file and renames the current program; an edit does not.
    REQUIRE (pm.renameProgram (3, "Renamed Three").isEmpty());
    CHECK (pm.slotMeta (3).name == "Renamed Three");
    CHECK (readBank (rig, file).programs[3].meta.name == "Renamed Three");
    REQUIRE (pm.storeInBank (3).isEmpty());
    CHECK (pm.slotMeta (3).name == pm.currentName());

    // A session can carry a current name that is not the slot's (saved by an earlier release): the
    // grid still shows the bank file's program.
    auto session = pm.createSessionInfo().createCopy();
    REQUIRE (static_cast<int> (session.getProperty ("program")) == 3);
    session.setProperty ("name", "Name From The Session", nullptr);
    PresetRig other;
    other.presets().setLocations ({ rig.temp.dir });
    restoreSession (other.presets(), session);
    other.presets().pollRequests();
    REQUIRE (other.presets().bankStatus() == BankStatus::User);
    CHECK_FALSE (other.presets().isDetached());
    CHECK (other.presets().currentName() == "Name From The Session");
    CHECK (other.presets().slotMeta (3).name == "Renamed Three");
    CHECK (other.presets().programName (3) == "Renamed Three");
}

TEST_CASE ("R3 and R4: choosing links a program to its slot; edits and tones keep the link and mark it changed", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (7));
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentIndex() == 7);
    CHECK_FALSE (pm.isModified());
    rig.set ("lower.vcf.cutoff", 0.37f);
    CHECK (pm.isModified());
    CHECK (pm.currentIndex() == 7);
    CHECK_FALSE (pm.isDetached());

    REQUIRE (pm.selectNext());
    CHECK (pm.currentIndex() == 8);
    CHECK_FALSE (pm.isModified());
    REQUIRE (pm.applyToneFromSlot (20, 0, 1).isEmpty());
    CHECK (pm.isModified());
    CHECK (pm.currentIndex() == 8);
    CHECK_FALSE (pm.isDetached());

    REQUIRE (pm.selectProgram (9));
    const auto toneFile = rig.temp.dir.getChildFile ("Tones").getChildFile ("t.vstone");
    REQUIRE (pm.saveToneFile (toneFile, 0).isEmpty());
    CHECK_FALSE (pm.isModified()); // saving a tone changes nothing
    REQUIRE (pm.loadToneFile (toneFile, 1).isEmpty());
    CHECK (pm.currentIndex() == 9);
    CHECK_FALSE (pm.isDetached());
}

TEST_CASE ("R5: loading a program file unlinks the program, unmodified, in the factory and in a user bank", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = rig.temp.dir.getChildFile ("Programs").getChildFile ("lead.vsprog");
    REQUIRE (pm.selectProgram (kSlotDual));
    REQUIRE (pm.saveProgramFile (file, "My Lead").isEmpty());

    SECTION ("factory bank")
    {
        REQUIRE (pm.selectProgram (kSlotSplit));
        const auto name = pm.slotMeta (kSlotSplit).name;
        REQUIRE (pm.loadProgramFile (file).isEmpty());
        CHECK (pm.isDetached());
        CHECK_FALSE (pm.isModified());
        CHECK (pm.currentName() == "My Lead");
        CHECK (pm.slotMeta (kSlotSplit).name == name);
        CHECK (pm.programName (kSlotSplit) == name);
    }
    SECTION ("user bank")
    {
        makeShownUserBank (rig);
        const auto name = pm.slotMeta (3).name;
        REQUIRE (pm.loadProgramFile (file).isEmpty());
        CHECK (pm.isDetached());
        CHECK_FALSE (pm.isModified());
        CHECK (pm.currentName() == "My Lead");
        CHECK (pm.slotMeta (3).name == name);
    }
}

TEST_CASE ("R6: saving a program file changes nothing else for a program in a slot; one in no slot becomes the file's", "[presets][save-rules][user-bank]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto target = rig.temp.dir.getChildFile ("Programs").getChildFile ("mine.vsprog");

    SECTION ("in a slot, factory and user bank: slot, name and changed mark stay")
    {
        const bool inUserBank = GENERATE (false, true);
        if (inUserBank)
            makeShownUserBank (rig);
        REQUIRE (pm.selectProgram (3));
        const auto name = pm.currentName();
        const bool changed = GENERATE (false, true);
        if (changed)
            rig.set ("lower.vcf.cutoff", 0.21f);
        REQUIRE (pm.isModified() == changed);
        const auto before = pm.createSessionInfo();
        const auto generation = pm.bankGeneration();
        REQUIRE (pm.saveProgramFile (target, "mine").isEmpty());
        CHECK_FALSE (pm.isDetached());
        CHECK (pm.linkedIndex() == 3);
        CHECK (pm.currentName() == name);
        CHECK (pm.isModified() == changed);
        CHECK (pm.bankGeneration() == generation);
        CHECK (pm.createSessionInfo().isEquivalentTo (before));
        // The file holds the sound as it is, under the name given.
        const auto sound = rig.raw();
        PresetRig other;
        REQUIRE (other.presets().loadProgramFile (target).isEmpty());
        CHECK (other.presets().currentName() == "mine");
        CHECK (other.differences (sound).isEmpty());
    }
    SECTION ("in no slot: unmodified, under the file's name")
    {
        pm.initialise();
        rig.set ("lower.vcf.cutoff", 0.21f);
        REQUIRE (pm.saveProgramFile (target, "mine").isEmpty());
        CHECK (pm.isDetached());
        CHECK_FALSE (pm.isModified());
        CHECK (pm.currentName() == "mine");
        CHECK (pm.isFactoryBank());
        const auto info = pm.createSessionInfo();
        CHECK (static_cast<int> (info.getProperty ("program")) == -1);
        CHECK (info.getProperty ("name").toString() == "mine");
    }
}

TEST_CASE ("R7: New blank program leaves its slot in every bank", "[presets][save-rules][user-bank]")
{
    PresetRig rig;
    auto& pm = rig.presets();

    SECTION ("factory bank")
    {
        REQUIRE (pm.selectProgram (12));
        pm.initialise();
        CHECK (pm.isDetached());
        CHECK (pm.isModified());
        CHECK (pm.currentName() == "Init");
        CHECK (pm.slotMeta (12).name != "Init");
    }
    SECTION ("a bank file: Save no longer replaces the program it started from")
    {
        const auto file = makeShownUserBank (rig);
        REQUIRE (pm.selectProgram (12));
        const auto bytes = readText (file);
        pm.initialise();
        CHECK (pm.isDetached());
        CHECK (pm.currentIndex() == 0);
        CHECK (pm.isModified());
        CHECK (pm.currentName() == "Init");
        CHECK (pm.bankStatus() == BankStatus::User); // the bank shown stays
        CHECK (pm.checkSaveInPlace().answer == PresetManager::SaveInPlace::Answer::NoSlot);
        CHECK (readText (file) == bytes);
    }
    SECTION ("User")
    {
        int slot = -1;
        REQUIRE (pm.storeInUser (slot, "Mine").isEmpty());
        pm.initialise();
        CHECK (pm.isDetached());
        CHECK (pm.isUserBankShown());
        CHECK (pm.userSlotMeta (slot).name == "Mine");
    }
    SECTION ("a session's bank that is pending or missing")
    {
        makeShownUserBank (rig);
        REQUIRE (pm.selectProgram (12));
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        PresetRig pending;
        pending.presets().setLocations ({ rig.temp.dir });
        pending.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        REQUIRE (pending.presets().bankStatus() == BankStatus::Pending);
        pending.presets().initialise();
        CHECK (pending.presets().isDetached());
        pending.presets().pollRequests(); // the bank is found; the blank program stays in no slot
        CHECK (pending.presets().bankStatus() == BankStatus::User);
        CHECK (pending.presets().isDetached());
        CHECK (pending.presets().isModified());

        PresetRig missing;
        missing.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        missing.presets().pollRequests();
        REQUIRE (missing.presets().bankStatus() == BankStatus::Missing);
        missing.presets().initialise();
        CHECK (missing.presets().isDetached());
        CHECK (missing.presets().isModified());
    }
}

TEST_CASE ("R8: showing the factory bank while keeping a changed sound unlinks it, still changed", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    makeShownUserBank (rig);
    REQUIRE (pm.selectProgram (14));
    rig.set ("lower.vcf.cutoff", 0.44f);
    REQUIRE (pm.isModified());
    const auto sound = rig.raw();

    pm.setBank ({}, juce::File()); // what the bank chooser does for "Factory" when the sound is kept
    CHECK (pm.isFactoryBank());
    CHECK (pm.isDetached());
    CHECK (pm.isModified());
    CHECK (sameValues (rig.raw(), sound));
    vs::tsupport::checkFactoryUnchanged (pm, makeVintageFactoryBank (rig.schema()), "factory shown with a changed sound");

    // An unchanged sound is not unlinked by this (the caller selects a program).
    REQUIRE (pm.selectProgram (14));
    pm.setBank ({}, juce::File());
    CHECK_FALSE (pm.isDetached());
}

TEST_CASE ("R9: a session restored in the factory bank is linked only if its name is that slot's", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (5));
    // The form the released code writes (createSessionInfo): factory, program 5, the factory name.
    const auto saved = pm.createSessionInfo();
    REQUIRE (saved.getProperty ("bankKind").toString() == "factory");
    REQUIRE (static_cast<int> (saved.getProperty ("program")) == 5);
    const auto factoryName = saved.getProperty ("name").toString();
    const auto sound = rig.raw();

    SECTION ("a name that is not the slot's (a program file loaded there, an Init, a host rename)")
    {
        auto session = saved.createCopy();
        session.setProperty ("name", "My Lead", nullptr);
        session.setProperty ("modified", false, nullptr);
        restoreSession (pm, session);
        CHECK (pm.isDetached());
        CHECK (pm.isFactoryBank());
        CHECK (pm.currentName() == "My Lead");
        CHECK_FALSE (pm.isModified()); // its flag as saved
        CHECK (sameValues (rig.raw(), sound));
        CHECK (pm.slotMeta (5).name == factoryName);
        CHECK (static_cast<int> (pm.createSessionInfo().getProperty ("program")) == -1);
    }
    SECTION ("a changed one keeps its flag")
    {
        auto session = saved.createCopy();
        session.setProperty ("name", "Init", nullptr);
        session.setProperty ("modified", true, nullptr);
        restoreSession (pm, session);
        CHECK (pm.isDetached());
        CHECK (pm.isModified());
    }
    SECTION ("the factory name: linked to slot 5, as saved")
    {
        auto session = saved.createCopy();
        session.setProperty ("modified", true, nullptr);
        restoreSession (pm, session);
        CHECK_FALSE (pm.isDetached());
        CHECK (pm.currentIndex() == 5);
        CHECK (pm.isModified());
        CHECK (pm.currentName() == factoryName);
    }
    SECTION ("an unlinked program stays unlinked")
    {
        auto session = saved.createCopy();
        session.setProperty ("program", -1, nullptr);
        restoreSession (pm, session);
        CHECK (pm.isDetached());
    }
}

TEST_CASE ("R10: the changed mark follows the rule after each action", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = rig.temp.dir.getChildFile ("Programs").getChildFile ("x.vsprog");
    REQUIRE (pm.selectProgram (2));
    CHECK_FALSE (pm.isModified());                    // in its slot
    rig.set ("lower.vcf.cutoff", 0.9f);
    CHECK (pm.isModified());                          // no longer what its slot holds
    REQUIRE (pm.saveProgramFile (file, "x").isEmpty());
    CHECK (pm.isModified());                          // the file is a copy: the slot still holds another sound (R6)
    pm.initialise();
    rig.set ("lower.vcf.cutoff", 0.9f);
    REQUIRE (pm.saveProgramFile (file, "x").isEmpty());
    CHECK_FALSE (pm.isModified());                    // in no slot: it is the file's program
    rig.set ("lower.vcf.cutoff", 0.1f);
    CHECK (pm.isModified());                          // no longer what the file holds
    REQUIRE (pm.loadProgramFile (file).isEmpty());
    CHECK_FALSE (pm.isModified());
    pm.initialise();
    CHECK (pm.isModified());                          // an unlinked Init is changed
    REQUIRE (pm.selectProgram (2));
    CHECK_FALSE (pm.isModified());
}

TEST_CASE ("R15: a saved copy of the bank writes the stored programs and changes nothing else", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto userFile = makeShownUserBank (rig, "Mine", 9);
    REQUIRE (pm.selectProgram (3));
    const auto storedSound = rig.raw(); // what slot 3 holds
    rig.setAll (randomProgram (rig.schema(), 5).values);
    const auto editedSound = rig.raw();
    REQUIRE (pm.renameProgram (6, "Six").isEmpty()); // stored
    REQUIRE (pm.isModified());
    const auto generation = pm.bankGeneration();
    const auto bankName = pm.bankName();
    const auto status = pm.bankStatus();
    const auto name = pm.currentName();
    const auto index = pm.currentIndex();

    const auto copy = bankFileIn (rig, "Copy");
    REQUIRE (pm.saveBankCopy (copy, "The Copy").isEmpty());
    CHECK (pm.bankGeneration() == generation);
    CHECK (pm.bankName() == bankName);
    CHECK (pm.bankStatus() == status);
    CHECK (pm.currentName() == name);
    CHECK (pm.currentIndex() == index);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.isModified());

    PresetRig other;
    REQUIRE (other.presets().loadBankFile (copy).isEmpty());
    CHECK (other.presets().bankName() == "The Copy");
    CHECK (other.presets().programName (9) == "Stored Here"); // the 64 stored programs
    CHECK (other.presets().programName (6) == "Six");
    // The copy does not hold the unsaved changes: slot 3 is what was stored, not the current sound.
    REQUIRE (other.presets().selectProgram (3));
    CHECK (other.differences (storedSound).isEmpty());
    CHECK_FALSE (other.differences (editedSound).isEmpty());
    const auto fromUserFile = readBank (rig, userFile);
    const auto fromCopy = readBank (rig, copy);
    for (size_t s = 0; s < fromCopy.programs.size(); ++s)
        CHECK (toJson (rig.schema(), fromCopy.programs[s]) == toJson (rig.schema(), fromUserFile.programs[s]));
    // Saving still writes into the user bank's file, not into the copy.
    CHECK (pm.storeInBank (index).isEmpty());
    CHECK (readBank (rig, userFile).programs[static_cast<size_t> (index)].meta.name == name);

    SECTION ("also from the factory bank")
    {
        PresetRig f;
        const auto before = f.presets().bankGeneration();
        REQUIRE (f.presets().saveBankCopy (bankFileIn (f, "FactoryCopy")).isEmpty());
        CHECK (f.presets().isFactoryBank());
        CHECK (f.presets().bankGeneration() == before);
        CHECK (readBank (f, bankFileIn (f, "FactoryCopy")).programs[1].meta.name == "Copper Fanfare");
    }
}

TEST_CASE ("R16: a new bank file holds the current sound in the slot and blank programs elsewhere; it is shown", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (kSlotDual));
    rig.setAll (randomProgram (rig.schema(), 9, "My Own").values);
    REQUIRE (pm.renameProgram (kSlotDual, "x").isNotEmpty()); // (refused in the factory bank: the name stays)
    const auto sound = rig.raw();
    const auto generation = pm.bankGeneration();
    const auto file = bankFileIn (rig, "Fresh");

    CHECK (pm.createBankFile (file, "Fresh Bank", 64).isNotEmpty()); // no such slot, nothing written
    CHECK_FALSE (file.existsAsFile());
    REQUIRE (pm.createBankFile (file, "Fresh Bank", 11).isEmpty());
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK (pm.bankName() == "Fresh Bank");
    CHECK (pm.bankGeneration() != generation);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentIndex() == 11);
    CHECK_FALSE (pm.isModified());
    CHECK (sameValues (rig.raw(), sound));
    CHECK (pm.slotMeta (11).name == pm.currentName());
    CHECK (pm.slotMeta (0).name == "Init");
    CHECK (pm.slotMeta (63).name == "Init");

    PresetRig other;
    REQUIRE (other.presets().loadBankFile (file).isEmpty());
    CHECK (other.presets().bankName() == "Fresh Bank");
    for (int s = 0; s < 64; ++s)
        if (s != 11)
            CHECK (other.presets().programName (s) == "Init");
    REQUIRE (other.presets().selectProgram (11));
    CHECK (other.differences (sound).isEmpty());
    CHECK (other.presets().currentName() == pm.currentName());
}

TEST_CASE ("R16: a new bank file stores the program under the name given; the bank keeps its own name", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (kSlotDual));
    rig.setAll (randomProgram (rig.schema(), 21, "Ignored").values);
    const auto file = bankFileIn (rig, "Named");
    REQUIRE (pm.createBankFile (file, "The Bank", 4, "My Program").isEmpty());
    CHECK (pm.bankName() == "The Bank");
    CHECK (pm.currentName() == "My Program");
    CHECK (pm.slotMeta (4).name == "My Program");
    CHECK (pm.programName (4) == "My Program");
    const auto onDisk = readBank (rig, file);
    CHECK (onDisk.name == "The Bank");
    CHECK (onDisk.programs[4].meta.name == "My Program");
    // Without a name the program keeps its own.
    REQUIRE (pm.selectProgram (2));
    const auto own = pm.currentName();
    REQUIRE (pm.createBankFile (bankFileIn (rig, "Unnamed"), "Other Bank", 5).isEmpty());
    CHECK (pm.currentName() == own);
    CHECK (readBank (rig, bankFileIn (rig, "Unnamed")).programs[5].meta.name == own);
}

TEST_CASE ("R17: storing into a bank file that is not shown changes only that slot, and shows the file", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    // A file of the user's, made by another instance, with a program in slot 7.
    PresetRig maker;
    maker.setAll (randomProgram (maker.schema(), 3, "Seven").values);
    const auto file = bankFileIn (rig, "Theirs");
    REQUIRE (maker.presets().createBankFile (file, "Theirs", 7).isEmpty());
    const auto before = readBank (rig, file);

    REQUIRE (pm.selectProgram (kSlotDual));
    rig.setAll (randomProgram (rig.schema(), 4, "Mine").values);
    const auto sound = rig.raw();
    REQUIRE (pm.isFactoryBank());

    SECTION ("stored, shown, linked")
    {
        REQUIRE (pm.storeInBankFile (file, 3, "Three Of Mine").isEmpty());
        CHECK (pm.bankStatus() == BankStatus::User);
        CHECK (pm.bankName() == "Theirs");
        CHECK_FALSE (pm.isDetached());
        CHECK (pm.currentIndex() == 3);
        CHECK_FALSE (pm.isModified());
        CHECK (pm.currentName() == "Three Of Mine");
        CHECK (pm.slotMeta (3).name == "Three Of Mine");

        const auto after = readBank (rig, file);
        REQUIRE (after.programs.size() == before.programs.size());
        for (size_t s = 0; s < after.programs.size(); ++s)
            if (s != 3)
                CHECK (toJson (rig.schema(), after.programs[s]) == toJson (rig.schema(), before.programs[s]));
        CHECK (after.name == before.name);
        PresetRig other;
        REQUIRE (other.presets().loadBankFile (file).isEmpty());
        REQUIRE (other.presets().selectProgram (3));
        CHECK (other.differences (sound).isEmpty());
        // Save now writes there again.
        rig.set ("lower.vcf.cutoff", 0.77f);
        REQUIRE (pm.storeInBank (3).isEmpty());
    }
    SECTION ("a file that is not a bank of this plugin is refused and nothing changes")
    {
        const auto notBank = rig.temp.dir.getChildFile ("Banks").getChildFile ("notbank.vsbank");
        const auto programFile = rig.temp.dir.getChildFile ("Banks").getChildFile ("prog.vsbank");
        REQUIRE (notBank.getParentDirectory().createDirectory());
        REQUIRE (notBank.replaceWithText ("{ this is not a bank"));
        REQUIRE (pm.saveProgramFile (rig.temp.dir.getChildFile ("Programs").getChildFile ("p.vsprog"), "P").isEmpty());
        REQUIRE (rig.temp.dir.getChildFile ("Programs").getChildFile ("p.vsprog").copyFileTo (programFile));
        REQUIRE (pm.selectProgram (kSlotDual));
        rig.setAll (randomProgram (rig.schema(), 4, "Mine").values);

        const auto generation = pm.bankGeneration();
        const auto soundNow = rig.raw();
        const auto text1 = readText (notBank), text2 = readText (programFile);
        for (const auto& f : { notBank, programFile, rig.temp.dir.getChildFile ("Banks").getChildFile ("missing.vsbank") })
        {
            CHECK (pm.storeInBankFile (f, 3).isNotEmpty());
            CHECK (pm.isFactoryBank());
            CHECK (pm.bankGeneration() == generation);
            CHECK (pm.currentIndex() == kSlotDual);
            CHECK_FALSE (pm.isDetached());
            CHECK (pm.isModified());
            CHECK (sameValues (rig.raw(), soundNow));
        }
        CHECK (readText (notBank) == text1);
        CHECK (readText (programFile) == text2);
        CHECK_FALSE ((rig.temp.dir.getChildFile ("Banks").getChildFile ("missing.vsbank")).exists());
        CHECK (pm.storeInBankFile (file, 64).isNotEmpty());
        CHECK (pm.storeInBankFile (file, -1).isNotEmpty());
        CHECK (readBank (rig, file).programs[3].meta.name == before.programs[3].meta.name);
    }
}

TEST_CASE ("R20 and R21: the factory bank cannot be renamed or stored into", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    REQUIRE (pm.selectProgram (kSlotDual));
    const auto generation = pm.bankGeneration();
    CHECK (pm.renameProgram (kSlotDual, "Nope").isNotEmpty());
    CHECK (pm.renameProgram (4, "Nope").isNotEmpty());
    rig.proc.changeProgramName (kSlotDual, "Nope");
    CHECK (rig.proc.getProgramName (kSlotDual) == "Twin Horizon");
    CHECK (pm.currentName() == "Twin Horizon");
    CHECK (pm.programName (4) != "Nope");
    CHECK (pm.bankGeneration() == generation);

    const juce::String text = "Factory programs cannot be changed. Use Save to keep your version as your own program.";
    CHECK (pm.storeInBank (kSlotDual) == text);
    CHECK (pm.storeInBank (3, "A Name") == text);
    CHECK_FALSE (rig.temp.dir.exists()); // nothing written
    CHECK (pm.storeInBank (64) == "No such slot.");

    // In a user bank both work, and storeInBank takes a name.
    makeShownUserBank (rig);
    CHECK (pm.renameProgram (4, "Four").isEmpty());
    REQUIRE (pm.storeInBank (5, "Five").isEmpty());
    CHECK (pm.slotMeta (5).name == "Five");
    CHECK (pm.currentName() == "Five");
}

TEST_CASE ("R22: the session's Preset child has the same properties as before", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    juce::StringArray expected { "bankKind", "bank", "bankName", "program", "name", "category", "author", "modified" };
    expected.sort (false);
    const auto check = [&] (const char* when)
    {
        INFO (when);
        const auto info = pm.createSessionInfo();
        CHECK (info.getType().toString() == "Preset");
        CHECK (propertyNames (info) == expected);
        CHECK (info.getNumChildren() == 0);
    };
    check ("start");
    REQUIRE (pm.saveProgramFile (rig.temp.dir.getChildFile ("Programs").getChildFile ("a.vsprog"), "a").isEmpty());
    check ("unlinked");
    pm.initialise();
    check ("Init");
    makeShownUserBank (rig);
    check ("user bank");
    REQUIRE (pm.createBankFile (bankFileIn (rig, "N"), "N", 2).isEmpty());
    check ("new bank file");
    CHECK (static_cast<int> (pm.createSessionInfo().getProperty ("program")) == 2);
    CHECK (pm.createSessionInfo().getProperty ("bank").toString() == "N.vsbank");
}

TEST_CASE ("bankFile(): empty in the factory bank, the user bank's file after a bank was created or loaded", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    CHECK (pm.bankFile() == juce::File());
    const auto file = bankFileIn (rig, "Getter");
    REQUIRE (pm.createBankFile (file, "Getter Bank", 3).isEmpty());
    CHECK (pm.bankFile() == file);
    pm.setBank ({}, juce::File());
    CHECK (pm.bankFile() == juce::File());
    REQUIRE (pm.loadBankFile (file).isEmpty());
    CHECK (pm.bankFile() == file);
}

TEST_CASE ("R25: programEpoch advances when the program is replaced and not when it only changes or is saved", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    auto epoch = pm.programEpoch();
    const auto advanced = [&] {
        const bool yes = pm.programEpoch() != epoch;
        epoch = pm.programEpoch();
        return yes;
    };

    // Replaced: choosing a program (also a host's request, applied on the message thread), Init, a program file, a bank switch.
    REQUIRE (pm.selectProgram (4));
    CHECK (advanced());
    pm.requestProgram (6);
    CHECK (advanced());
    pm.initialise();
    CHECK (advanced());
    const auto programFile = rig.temp / "p.vsprog";
    REQUIRE (pm.saveProgramFile (programFile).isEmpty()); // a save that keeps the program current
    CHECK_FALSE (advanced());
    REQUIRE (pm.loadProgramFile (programFile).isEmpty());
    CHECK (advanced());
    pm.setBank ({}, juce::File());
    CHECK (advanced());

    // A session restore replaces it on any thread a host calls.
    juce::ValueTree info = pm.createSessionInfo();
    restoreSession (pm, info);
    CHECK (advanced());

    // Not replaced: a parameter edit, a tone, a rename, and every save.
    REQUIRE (pm.selectProgram (4));
    epoch = pm.programEpoch();
    rig.set ("lower.vcf.cutoff", 0.123f);
    CHECK_FALSE (advanced());
    const auto toneFile = rig.temp / "t.vstone";
    REQUIRE (pm.saveToneFile (toneFile, 0).isEmpty());
    CHECK_FALSE (advanced());
    REQUIRE (pm.loadToneFile (toneFile, 1).isEmpty());
    CHECK_FALSE (advanced());
    REQUIRE (pm.saveBankCopy (rig.temp / "copy.vsbank", "Copy").isEmpty());
    CHECK_FALSE (advanced());
    const auto file = bankFileIn (rig, "Epoch");
    REQUIRE (pm.createBankFile (file, "Epoch Bank", 3).isEmpty());
    CHECK_FALSE (advanced());
    REQUIRE (pm.storeInBank (5, "Five").isEmpty());
    CHECK_FALSE (advanced());
    rig.set ("lower.vcf.cutoff", 0.4f);
    REQUIRE (pm.storeInBankFile (file, 7, "Seven").isEmpty());
    CHECK_FALSE (advanced());
    REQUIRE (pm.renameProgram (9, "Nine").isEmpty());
    CHECK_FALSE (advanced());
}

TEST_CASE ("R28: gridBankName is the bank whose programs the grid shows, never a pending or missing session bank's name", "[presets][save-rules]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    CHECK (pm.gridBankName() == pm.bankName());
    const auto file = makeShownUserBank (rig, "Mine");
    CHECK (pm.gridBankName() == "Mine");
    auto info = pm.createSessionInfo();
    REQUIRE (file.deleteFile());
    restoreSession (pm, info);
    REQUIRE (pm.bankStatus() == BankStatus::Pending);
    CHECK (pm.bankName() == "Mine");        // the chooser's text, unchanged (R22)
    CHECK (pm.gridBankName() == "Factory"); // what the grid shows
    pm.pollRequests();
    REQUIRE (pm.bankStatus() == BankStatus::Missing);
    CHECK (pm.bankName() == "Mine");
    CHECK (pm.gridBankName() == "Factory");
}

// R31 (B-8): a host's program request from another thread is queued until the message thread polls. Until then the host
// sees the requested slot (currentIndex) while the sound, its name and flag are still the linked program's (linkedIndex).
// Once polled the request is applied: the program changed, the counter advanced, and a save carrying the old counter is
// refused (R25).
TEST_CASE ("R31: while a host's program request is queued currentIndex is the requested slot and linkedIndex the current sound's; once applied a save with the old counter is refused", "[presets][save-rules][epoch][r31]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = userBankWithSlot5Edited (rig);
    const auto name5 = pm.currentName();
    const auto name7 = pm.programName (7);
    const auto stored5 = slotValues (rig, 5);
    const auto epoch = pm.programEpoch();

    requestFromHostThread (rig, 7);
    CHECK (pm.currentIndex() == 7);
    CHECK (pm.linkedIndex() == 5);
    CHECK (rig.proc.getCurrentProgram() == 7); // what the host sees
    CHECK (pm.currentName() == name5);
    CHECK (pm.isModified());
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.programEpoch() == epoch); // a queued request has not replaced anything yet

    pm.pollRequests();
    CHECK (pm.currentIndex() == 7);
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.currentName() == name7);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.programEpoch() != epoch);
    const auto fileBefore = file.loadFileAsString();
    CHECK (pm.storeInBank (5, {}, epoch) == juce::String (kProgramChangedNothingSaved));
    CHECK (valueDifferences (rig, slotValues (rig, 5), stored5).isEmpty());
    CHECK (pm.programName (5) == name5);
    CHECK (file.loadFileAsString() == fileBefore);
}

TEST_CASE ("R31: a store in place while a host's program request is queued lands in the linked slot and leaves the requested program as it was", "[presets][save-rules][r31]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = userBankWithSlot5Edited (rig);
    const auto name5 = pm.currentName();
    const auto name7 = pm.programName (7);
    const auto stored7 = slotValues (rig, 7);
    const auto edited = rig.raw();
    const auto epoch = pm.programEpoch();

    requestFromHostThread (rig, 7);
    REQUIRE (pm.currentIndex() == 7);
    // In place, as Save does: the slot of the current sound, under the counter read first.
    CHECK (pm.storeInBank (pm.linkedIndex(), {}, epoch).isEmpty());
    CHECK (valueDifferences (rig, slotValues (rig, 5), edited).isEmpty());
    CHECK (pm.programName (5) == name5);
    CHECK (valueDifferences (rig, slotValues (rig, 7), stored7).isEmpty());
    CHECK (pm.programName (7) == name7);
    CHECK (pm.linkedIndex() == 5);
    CHECK_FALSE (pm.isModified());
    // The file holds the same: slot 7 untouched.
    {
        const auto onDisk = readBank (rig, file);
        CHECK (onDisk.programs[7].meta.name == name7);
        CHECK (valueDifferences (rig, onDisk.programs[7].values, stored7).isEmpty());
        CHECK (valueDifferences (rig, onDisk.programs[5].values, edited).isEmpty());
    }

    // The request is still pending and is applied by the poll: program 7 as it was stored.
    CHECK (pm.currentIndex() == 7);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 7);
    CHECK (pm.currentName() == name7);
    CHECK_FALSE (pm.isModified());
    CHECK (rig.differences (stored7).isEmpty());
}

// Until B-10 the poll applied the request after Init ("the request still wins"); R32 makes Init the later action: the
// request queued before it is dropped and the host is told Init's slot.
TEST_CASE ("R31 R7 and R32: Init while a host's program request is queued is in no slot and drops the request", "[presets][save-rules][r31][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 7);
    REQUIRE (pm.currentIndex() == 7);
    pm.initialise();
    CHECK (pm.isDetached()); // neither in the slot it replaced (R7) nor in the requested one
    CHECK (pm.currentName() == "Init");
    CHECK (pm.currentIndex() == 0); // the host is told at once: in no slot is 0
    pm.pollRequests(); // nothing left to apply
    CHECK (pm.isDetached());
    CHECK (pm.currentName() == "Init");
    CHECK (pm.isModified());
    CHECK (rig.proc.getCurrentProgram() == 0);
}

// ---- R32 (bug B-10): the later action wins ----
// A host's program request from another thread is queued until the message thread polls. An action that replaces the
// program on the user's behalf drops a request queued before it; a request that arrives after the action is applied as
// usual. Every request comes from a real second thread that is joined before anything is asserted; the poll is called
// by the test. No sleeps, no assertion on time.
namespace
{
/** What a host reads when the processor tells it that the program changed: getCurrentProgram, read inside the
    notification (a host asks right then). Optionally runs `during` from the first notification on: the moment a user's
    action is still under way (the notification comes from inside the apply). */
struct HostView final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::vector<int> toldProgram;
    std::function<void()> during;
    explicit HostView (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~HostView() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (! details.programChanged)
            return;
        toldProgram.push_back (proc.getCurrentProgram());
        if (during)
            std::exchange (during, nullptr)();
    }
};

/** A program file of slot 3 of the factory bank, written before the test's user bank is made. */
juce::File programFileOfSlot3 (PresetRig& rig)
{
    auto& pm = rig.presets();
    const auto file = rig.temp.dir.getChildFile ("Programs").getChildFile ("three.vsprog");
    REQUIRE (pm.selectProgram (3));
    REQUIRE (pm.saveProgramFile (file, "Three From A File").isEmpty());
    return file;
}
} // namespace

TEST_CASE ("R32: each action that replaces the program for the user drops a host request queued before it and the host is told the user's program", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto programFile = programFileOfSlot3 (rig);
    const auto bankFile = userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 9);
    REQUIRE (pm.currentIndex() == 9);
    REQUIRE (pm.linkedIndex() == 5);
    HostView host (rig.proc);

    int slot = -1;
    bool detached = false;
    juce::String name;
    SECTION ("a program chosen (Browser and menu)")
    {
        REQUIRE (pm.selectProgram (3));
        slot = 3;
        name = pm.programName (3);
    }
    SECTION ("next steps from the slot shown")
    {
        REQUIRE (pm.selectNext());
        slot = 6; // not 10, the step from the requested 9
        name = pm.programName (6);
    }
    SECTION ("previous steps from the slot shown")
    {
        REQUIRE (pm.selectPrevious());
        slot = 4; // not 8
        name = pm.programName (4);
    }
    SECTION ("New blank program")
    {
        pm.initialise();
        slot = 0; // in no slot (R7): the host is told 0
        detached = true;
        name = "Init";
    }
    SECTION ("a program file")
    {
        REQUIRE (pm.loadProgramFile (programFile).isEmpty());
        slot = 0; // in no slot: the host is told 0
        detached = true;
        name = "Three From A File";
    }
    SECTION ("a bank file")
    {
        REQUIRE (pm.loadBankFile (bankFile).isEmpty());
        slot = 0;
        name = pm.programName (0);
    }
    INFO ("slot " << slot);
    CHECK (pm.isDetached() == detached);
    if (! detached)
        CHECK (pm.linkedIndex() == slot);
    CHECK (pm.currentName() == name);
    // The host: told once, and what it reads then and now is the user's program, not the request.
    REQUIRE (host.toldProgram.size() >= 1);
    CHECK (host.toldProgram.back() == slot);
    CHECK (pm.currentIndex() == slot);
    CHECK (rig.proc.getCurrentProgram() == slot);
    const auto sound = rig.raw();
    const auto epoch = pm.programEpoch();
    const auto told = host.toldProgram.size();

    pm.pollRequests(); // nothing is left to apply
    CHECK (pm.programEpoch() == epoch);
    CHECK (host.toldProgram.size() == told);
    CHECK (pm.isDetached() == detached);
    if (! detached)
        CHECK (pm.linkedIndex() == slot);
    CHECK (pm.currentName() == name);
    CHECK (rig.proc.getCurrentProgram() == slot);
    CHECK (rig.differences (sound).isEmpty());
}

// Guards the order inside the user's action (clear first, then apply), not the bug itself: on the unfixed code nothing
// was cleared, so this passed there too. A request stored on another thread from inside the user's apply (the moment the
// host is notified) is newer than the user's choice and must be applied by the poll; clearing after the apply would lose
// it (the two "while" sections fail with the clear moved after the apply in selectProgram and initialise). The last
// section does the same for the poll's own apply of an older request.
TEST_CASE ("R32: a host request that arrives after or during the user's action is applied by the poll", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    HostView host (rig.proc);
    SECTION ("after the action")
    {
        REQUIRE (pm.selectProgram (3));
        requestFromHostThread (rig, 9);
    }
    SECTION ("while the action is still applying the user's program")
    {
        requestFromHostThread (rig, 7); // queued before: dropped
        host.during = [&rig] { requestFromHostThread (rig, 9); };
        REQUIRE (pm.selectProgram (3));
        REQUIRE (host.during == nullptr); // it ran
    }
    SECTION ("while New blank program is applied")
    {
        host.during = [&rig] { requestFromHostThread (rig, 9); };
        pm.initialise();
        REQUIRE (host.during == nullptr);
    }
    SECTION ("while the poll applies an older request")
    {
        requestFromHostThread (rig, 7);
        host.during = [&rig] { requestFromHostThread (rig, 9); };
        pm.pollRequests();
        REQUIRE (host.during == nullptr);
        CHECK (pm.linkedIndex() == 7);
    }
    CHECK (pm.currentIndex() == 9); // the host is told its newer request
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 9);
    CHECK (pm.currentName() == pm.programName (9));
    CHECK_FALSE (pm.isModified());
}

// The first half fails on the unfixed code (the poll applied 7 over the user's 3); the second half guards that two
// requests after the user's action still end on the last, as before.
TEST_CASE ("R32: a user's choice drops the queued request and two requests after it end on the last", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 7);
    REQUIRE (pm.selectProgram (3));
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 3);
    CHECK (pm.currentIndex() == 3);

    requestFromHostThread (rig, 9);
    requestFromHostThread (rig, 11);
    CHECK (pm.currentIndex() == 11);
    CHECK (pm.linkedIndex() == 3);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 11);
    CHECK (pm.currentName() == pm.programName (11));
    const auto epoch = pm.programEpoch();
    pm.pollRequests(); // the poll's own apply left nothing behind
    CHECK (pm.programEpoch() == epoch);
}

TEST_CASE ("R32: the user picks the slot the host asked for and edits it before the poll and the edit stays", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 3);
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.21f);
    REQUIRE (pm.isModified());
    const auto edited = rig.raw();
    const auto epoch = pm.programEpoch();
    pm.pollRequests(); // the request was older than the user's pick: the slot is not reloaded over the edit
    CHECK (pm.programEpoch() == epoch);
    CHECK (pm.isModified());
    CHECK (pm.linkedIndex() == 3);
    CHECK (rig.proc.getCurrentProgram() == 3);
    CHECK (rig.differences (edited).isEmpty());
}

TEST_CASE ("R32: a host request on the message thread while another is queued wins and the older one is dropped", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 7);
    REQUIRE (pm.currentIndex() == 7);
    rig.proc.setCurrentProgram (9); // this test runs on the message thread: applied at once
    CHECK (pm.linkedIndex() == 9);
    CHECK (pm.currentIndex() == 9);
    const auto epoch = pm.programEpoch();
    pm.pollRequests();
    CHECK (pm.programEpoch() == epoch);
    CHECK (pm.linkedIndex() == 9);
    CHECK (pm.currentName() == pm.programName (9));
    CHECK (rig.proc.getCurrentProgram() == 9);
}

// Guards the actions that must NOT drop a request, not the bug itself (these passed on the unfixed code too, which
// dropped nothing anywhere): a discard question answered "keep" (R24), a load that fails, a bank switch that keeps a
// changed sound, a store in place and a tone. The poll then applies the request.
TEST_CASE ("R32: what does not replace the program drops no queued host request", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    REQUIRE (pm.isModified());
    PresetActions actions (pm);
    std::vector<std::function<void (bool)>> answers;
    actions.setDiscardAsker ([&answers] (const juce::String&, std::function<void (bool)> answer) { answers.push_back (std::move (answer)); });
    actions.setFileSource ([] (const PresetActions::FileRequest&, std::function<void (const juce::File&)>) {});
    actions.setErrorHandler ([] (const juce::String&) {});
    requestFromHostThread (rig, 9);

    SECTION ("New blank program answered keep")
    {
        actions.newBlankProgram();
        REQUIRE (answers.size() == 1);
        CHECK (pm.currentIndex() == 9); // asking drops nothing
        answers[0] (false);
    }
    SECTION ("loading a bank file answered keep")
    {
        actions.loadBankFile();
        REQUIRE (answers.size() == 1);
        answers[0] (false);
    }
    SECTION ("a program file that cannot be loaded")
    {
        CHECK (pm.loadProgramFile (rig.temp.dir.getChildFile ("missing.vsprog")).isNotEmpty());
    }
    SECTION ("a bank file that cannot be loaded")
    {
        CHECK (pm.loadBankFile (rig.temp.dir.getChildFile ("missing.vsbank")).isNotEmpty());
    }
    SECTION ("the factory bank shown while the changed sound is kept")
    {
        pm.setBank ({}, juce::File());
        REQUIRE (pm.isDetached());
    }
    SECTION ("a store in place")
    {
        REQUIRE (pm.storeInBank (pm.linkedIndex()).isEmpty());
    }
    SECTION ("a tone")
    {
        REQUIRE (pm.applyToneFromSlot (20, 0, 1).isEmpty());
    }
    CHECK_FALSE (actions.isAsking());
    CHECK (pm.currentIndex() == 9);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 9);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentName() == pm.programName (9));
}

TEST_CASE ("R32: New blank program answered discard drops the queued request", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    PresetActions actions (pm);
    std::vector<std::function<void (bool)>> answers;
    actions.setDiscardAsker ([&answers] (const juce::String&, std::function<void (bool)> answer) { answers.push_back (std::move (answer)); });
    requestFromHostThread (rig, 9);
    actions.newBlankProgram();
    REQUIRE (answers.size() == 1);
    CHECK (pm.currentIndex() == 9); // the question is open: nothing replaced, nothing dropped yet
    answers[0] (true);
    CHECK (pm.currentName() == "Init");
    CHECK (pm.currentIndex() == 0);
    pm.pollRequests();
    CHECK (pm.currentName() == "Init");
    CHECK (pm.isDetached());
    CHECK (rig.proc.getCurrentProgram() == 0);
}

// ---- Independent review of B-10 (R32) ----
// Interleavings the change's own tests leave out. A host request "during" an action is stored from a real second thread
// that a listener starts and joins from inside the action: from a parameter notification (the apply is writing the
// parameters, under `writer` and inside the gate's hold) or from the program notification (after the apply). The poll is
// called by the test. No sleeps, no assertion on time; every thread is joined before the listener returns.
namespace
{
/** Runs `during` once, from the first parameter notification after it is set (the apply is writing parameters). */
struct ParameterProbe final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::function<void()> during;
    int calls = 0;
    explicit ParameterProbe (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~ParameterProbe() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override
    {
        if (during)
        {
            ++calls;
            std::exchange (during, nullptr)();
        }
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};
} // namespace

// Guards the place of the drop (before the apply), not the bug: on the unfixed code nothing was dropped, so it passed
// there too. Fails when the drop is moved after the apply in any of the actions.
TEST_CASE ("R32 review: a host request stored while the user's program is being written is applied by the poll", "[presets][save-rules][r32][b10-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto programFile = programFileOfSlot3 (rig);
    const auto bankFile = userBankWithSlot5Edited (rig);
    ParameterProbe probe (rig.proc);
    auto requestNine = [&rig] { requestFromHostThread (rig, 9); };
    SECTION ("a program chosen")
    {
        requestFromHostThread (rig, 7);
        probe.during = requestNine;
        REQUIRE (pm.selectProgram (3));
    }
    SECTION ("next")
    {
        requestFromHostThread (rig, 7);
        probe.during = requestNine;
        REQUIRE (pm.selectNext());
    }
    SECTION ("New blank program")
    {
        requestFromHostThread (rig, 7);
        probe.during = requestNine;
        pm.initialise();
    }
    SECTION ("a program file")
    {
        requestFromHostThread (rig, 7);
        probe.during = requestNine;
        REQUIRE (pm.loadProgramFile (programFile).isEmpty());
    }
    SECTION ("a bank file (inside the apply of its first program)")
    {
        requestFromHostThread (rig, 7);
        probe.during = requestNine;
        REQUIRE (pm.loadBankFile (bankFile).isEmpty());
    }
    SECTION ("the poll's own apply of an older request")
    {
        requestFromHostThread (rig, 7);
        probe.during = requestNine;
        pm.pollRequests();
        CHECK (pm.linkedIndex() == 7);
    }
    REQUIRE (probe.calls == 1); // the request was stored from inside the apply
    CHECK (pm.currentIndex() == 9);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 9);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentName() == pm.programName (9));
    CHECK_FALSE (pm.isModified());
}

// loadBankFile drops once, before the bank switch: a request stored during the switch's own notification (before the
// first program is applied) is newer and stays. Passes on the unfixed code too (nothing was dropped there).
TEST_CASE ("R32 review: a host request stored during a bank file's switch notification is applied by the poll", "[presets][save-rules][r32][b10-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto bankFile = userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 7);
    HostView host (rig.proc);
    host.during = [&rig] { requestFromHostThread (rig, 9); }; // the first notification is setBank's
    REQUIRE (pm.loadBankFile (bankFile).isEmpty());
    REQUIRE (host.during == nullptr);
    CHECK (pm.linkedIndex() == 0);
    CHECK (pm.currentIndex() == 9);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 9);
    CHECK (pm.currentName() == pm.programName (9));
}

// Fails on the unfixed code (the poll applied 11 over the user's 3).
TEST_CASE ("R32 review: two host requests and then a user's choice end on the choice", "[presets][save-rules][r32][b10-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 9);
    requestFromHostThread (rig, 11);
    REQUIRE (pm.currentIndex() == 11);
    REQUIRE (pm.selectProgram (3));
    CHECK (pm.currentIndex() == 3);
    const auto epoch = pm.programEpoch();
    pm.pollRequests();
    CHECK (pm.programEpoch() == epoch);
    CHECK (pm.linkedIndex() == 3);
    CHECK (pm.currentName() == pm.programName (3));
}

// Guards (passes on the unfixed code): a direct host request does not drop one that a host stores later.
TEST_CASE ("R32 review: a host request on the message thread and then one from another thread end on the later", "[presets][save-rules][r32][b10-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    rig.proc.setCurrentProgram (9); // the test runs on the message thread: applied at once
    REQUIRE (pm.linkedIndex() == 9);
    requestFromHostThread (rig, 11);
    CHECK (pm.currentIndex() == 11);
    CHECK (pm.linkedIndex() == 9);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 11);
    CHECK (pm.currentName() == pm.programName (11));
}

// A host that answers the notification of the user's choice by calling back into the plugin on the message thread.
TEST_CASE ("R32 review: a host calling back from inside the notification of the user's choice", "[presets][save-rules][r32][b10-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    requestFromHostThread (rig, 7);
    HostView host (rig.proc);
    SECTION ("sets a program: the host's later request wins and the poll applies nothing")
    {
        host.during = [&rig] { rig.proc.setCurrentProgram (9); };
        REQUIRE (pm.selectProgram (3));
        REQUIRE (host.during == nullptr);
        CHECK (host.toldProgram.front() == 3);
        CHECK (pm.linkedIndex() == 9);
        CHECK (pm.currentIndex() == 9);
        const auto epoch = pm.programEpoch();
        pm.pollRequests();
        CHECK (pm.programEpoch() == epoch);
        CHECK (pm.linkedIndex() == 9);
        CHECK (pm.currentName() == pm.programName (9));
        CHECK (rig.differences (slotValues (rig, 9)).isEmpty());
    }
    SECTION ("saves its state: the state holds the user's program, not the dropped request")
    {
        juce::MemoryBlock state;
        host.during = [&rig, &state] { rig.proc.getStateInformation (state); };
        REQUIRE (pm.selectProgram (3));
        REQUIRE (host.during == nullptr);
        REQUIRE (state.getSize() > 0);
        REQUIRE (pm.selectProgram (20));
        rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        pm.pollRequests(); // resolves the session's bank
        CHECK (pm.bankStatus() == BankStatus::User);
        CHECK (pm.linkedIndex() == 3);
        CHECK (pm.currentName() == pm.programName (3));
        CHECK (rig.differences (slotValues (rig, 3)).isEmpty());
    }
}

// Next and previous step from the slot the editor shows (R32) at the edges: wrap-around, a program in no slot, and a
// session's bank that is pending or missing. A host request is queued each time and dropped.
TEST_CASE ("R32 review: next and previous with a host request queued at the ends of the bank and without a slot", "[presets][save-rules][r32][b10-review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const int last = pm.bankSize() - 1;
    int expected = -1;
    SECTION ("next from the last slot wraps to the first (factory bank)")
    {
        REQUIRE (pm.selectProgram (last));
        requestFromHostThread (rig, 9);
        REQUIRE (pm.selectNext());
        expected = 0;
    }
    SECTION ("previous from the first slot wraps to the last (factory bank)")
    {
        REQUIRE (pm.selectProgram (0));
        requestFromHostThread (rig, 9);
        REQUIRE (pm.selectPrevious());
        expected = last;
    }
    SECTION ("next from a program in no slot goes to the second slot (linkedIndex is 0 then)")
    {
        const auto file = programFileOfSlot3 (rig);
        REQUIRE (pm.loadProgramFile (file).isEmpty());
        REQUIRE (pm.isDetached());
        requestFromHostThread (rig, 9);
        REQUIRE (pm.selectNext());
        expected = 1;
    }
    SECTION ("previous from a program in no slot goes to the last slot")
    {
        const auto file = programFileOfSlot3 (rig);
        REQUIRE (pm.loadProgramFile (file).isEmpty());
        requestFromHostThread (rig, 9);
        REQUIRE (pm.selectPrevious());
        expected = last;
    }
    SECTION ("next while the session's bank is pending: from the restored slot, in the factory bank")
    {
        userBankWithSlot5Edited (rig);
        REQUIRE (pm.storeInBank (5).isEmpty());
        const auto info = pm.createSessionInfo();
        REQUIRE (pm.selectProgram (20));
        restoreSession (pm, info);
        REQUIRE (pm.bankStatus() == BankStatus::Pending);
        REQUIRE (pm.linkedIndex() == 5);
        requestFromHostThread (rig, 9);
        REQUIRE (pm.selectNext()); // choosing a program of the bank shown ends the wait (applySlot)
        expected = 6;
    }
    SECTION ("next while the session's bank is missing: a program in no slot, so the second slot")
    {
        userBankWithSlot5Edited (rig);
        REQUIRE (pm.storeInBank (5).isEmpty());
        const auto info = pm.createSessionInfo();
        REQUIRE (pm.bankFile().deleteFile());
        restoreSession (pm, info);
        pm.pollRequests(); // the bank is looked up: missing
        REQUIRE (pm.bankStatus() == BankStatus::Missing);
        REQUIRE (pm.isDetached());
        requestFromHostThread (rig, 9);
        REQUIRE (pm.selectNext());
        expected = 1;
    }
    INFO ("expected slot " << expected);
    CHECK (pm.isFactoryBank());
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == expected);
    CHECK (pm.currentIndex() == expected);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == expected);
    CHECK (pm.currentName() == pm.programName (expected));
    CHECK (rig.proc.getCurrentProgram() == expected);
}

// R32 (found by the review of B-10, item 4; R32 covers it since). Until the fix a MIDI Program Change taken by the audio
// thread before the user's choice and not yet applied by the poll (up to one poll period plus a block, longer while the
// message thread is busy) was applied over the user's choice. Now the user's choice drops it, as a queued host request.
TEST_CASE ("R32: a MIDI program change taken before the user's choice does not replace it at the poll", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    pm.getGate().postMidiProgram (7); // what the audio thread does for a Program Change in a block
    REQUIRE (pm.selectProgram (3));
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 3);
    CHECK (pm.currentName() == pm.programName (3));
}

// R35, fixed in B-12 (was hidden as [b10-review-nested-apply]; review of B-10, item 2g). A host that sets the program on
// the message thread from inside a parameter notification of an apply (the apply is still writing parameters) runs a
// whole second apply nested in the first; the first then wrote the rest of its parameters over it and linked its own
// slot: part one program, part the other, under the first program's name, unmodified. Now the nested program wins and
// the first apply stops. The assertions state that the sound and the name the plugin reports agree.
TEST_CASE ("R32 review: a host program change from inside a parameter notification of an apply leaves one whole program", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    ParameterProbe probe (rig.proc);
    probe.during = [&rig] { rig.proc.setCurrentProgram (9); };
    REQUIRE (pm.selectProgram (3));
    REQUIRE (probe.calls == 1);
    const int slot = pm.linkedIndex();
    INFO ("linked slot " << slot << " named " << pm.currentName() << "; modified " << (pm.isModified() ? "yes" : "no"));
    CHECK (pm.currentName() == pm.programName (slot));
    CHECK (rig.differences (slotValues (rig, slot)).isEmpty());
}

// ---- R32: a MIDI Program Change received and not applied yet ----
// The audio thread posts it to the gate (one atomic store) and the poll applies it on the message thread. Here a real
// second thread posts it, joined before anything is asserted, as the audio thread would.
namespace
{
void midiFromAudioThread (PresetRig& rig, int program)
{
    std::thread audio ([&rig, program] { rig.presets().getGate().postMidiProgram (program); });
    audio.join();
}
} // namespace

TEST_CASE ("R32: each action that replaces the program for the user drops a pending MIDI program change", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto programFile = programFileOfSlot3 (rig);
    const auto bankFile = userBankWithSlot5Edited (rig);
    midiFromAudioThread (rig, 9);
    int slot = -1;
    bool detached = false;
    juce::String name;
    SECTION ("a program chosen")
    {
        REQUIRE (pm.selectProgram (3));
        slot = 3;
        name = pm.programName (3);
    }
    SECTION ("next")
    {
        REQUIRE (pm.selectNext());
        slot = 6;
        name = pm.programName (6);
    }
    SECTION ("previous")
    {
        REQUIRE (pm.selectPrevious());
        slot = 4;
        name = pm.programName (4);
    }
    SECTION ("New blank program")
    {
        pm.initialise();
        slot = 0;
        detached = true;
        name = "Init";
    }
    SECTION ("a program file")
    {
        REQUIRE (pm.loadProgramFile (programFile).isEmpty());
        slot = 0;
        detached = true;
        name = "Three From A File";
    }
    SECTION ("a bank file")
    {
        REQUIRE (pm.loadBankFile (bankFile).isEmpty());
        slot = 0;
        name = pm.programName (0);
    }
    SECTION ("a host request is queued too: both are dropped")
    {
        requestFromHostThread (rig, 11);
        REQUIRE (pm.selectProgram (3));
        slot = 3;
        name = pm.programName (3);
    }
    INFO ("slot " << slot);
    const auto sound = rig.raw();
    const auto epoch = pm.programEpoch();
    pm.pollRequests(); // nothing is left to apply
    CHECK (pm.programEpoch() == epoch);
    CHECK (pm.isDetached() == detached);
    if (! detached)
        CHECK (pm.linkedIndex() == slot);
    CHECK (pm.currentName() == name);
    CHECK (rig.proc.getCurrentProgram() == slot);
    CHECK (rig.differences (sound).isEmpty());
}

// Guards the place of the drop (before the apply), not the bug: on the code before the MIDI drop nothing was dropped, so
// this passed there too. A Program Change posted after the user's action, or from inside its apply, is newer and the
// poll applies it; so is one posted while the poll applies an older host request (the same poll takes it right after).
TEST_CASE ("R32: a MIDI program change that arrives after or during the user's action is applied by the poll", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    ParameterProbe probe (rig.proc);
    auto midiNine = [&rig] { midiFromAudioThread (rig, 9); };
    SECTION ("after a program is chosen")
    {
        REQUIRE (pm.selectProgram (3));
        midiNine();
    }
    SECTION ("while a chosen program is being written")
    {
        midiFromAudioThread (rig, 7); // before: dropped
        probe.during = midiNine;
        REQUIRE (pm.selectProgram (3));
        REQUIRE (probe.calls == 1);
    }
    SECTION ("while New blank program is being written")
    {
        probe.during = midiNine;
        pm.initialise();
        REQUIRE (probe.calls == 1);
    }
    SECTION ("while the poll applies an older host request")
    {
        requestFromHostThread (rig, 7);
        probe.during = midiNine;
        pm.pollRequests();
        REQUIRE (probe.calls == 1);
    }
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 9);
    CHECK (pm.currentName() == pm.programName (9));
    CHECK_FALSE (pm.isModified());
    CHECK (rig.proc.getCurrentProgram() == 9);
}

// Guards what must NOT drop a pending MIDI Program Change (all passed on the code before the MIDI drop, which dropped no
// MIDI anywhere): a discard question answered "keep", a failed load, a bank switch that keeps a changed sound, a store in
// place, a tone, and a host's request on the message thread (the host's action, not the user's, so R32 does not drop
// the Program Change; the poll then applies it).
TEST_CASE ("R32: what does not replace the program for the user drops no pending MIDI program change", "[presets][save-rules][r32]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    userBankWithSlot5Edited (rig);
    PresetActions actions (pm);
    std::vector<std::function<void (bool)>> answers;
    actions.setDiscardAsker ([&answers] (const juce::String&, std::function<void (bool)> answer) { answers.push_back (std::move (answer)); });
    actions.setFileSource ([] (const PresetActions::FileRequest&, std::function<void (const juce::File&)>) {});
    actions.setErrorHandler ([] (const juce::String&) {});
    midiFromAudioThread (rig, 9);
    SECTION ("New blank program answered keep")
    {
        actions.newBlankProgram();
        REQUIRE (answers.size() == 1);
        answers[0] (false);
    }
    SECTION ("loading a bank file answered keep")
    {
        actions.loadBankFile();
        REQUIRE (answers.size() == 1);
        answers[0] (false);
    }
    SECTION ("a program file that cannot be loaded")
    {
        CHECK (pm.loadProgramFile (rig.temp.dir.getChildFile ("missing.vsprog")).isNotEmpty());
    }
    SECTION ("a bank file that cannot be loaded")
    {
        CHECK (pm.loadBankFile (rig.temp.dir.getChildFile ("missing.vsbank")).isNotEmpty());
    }
    SECTION ("the factory bank shown while the changed sound is kept")
    {
        pm.setBank ({}, juce::File());
        REQUIRE (pm.isDetached());
    }
    SECTION ("a store in place")
    {
        REQUIRE (pm.storeInBank (pm.linkedIndex()).isEmpty());
    }
    SECTION ("a tone")
    {
        REQUIRE (pm.applyToneFromSlot (20, 0, 1).isEmpty());
    }
    SECTION ("a host request on the message thread")
    {
        rig.proc.setCurrentProgram (4);
        REQUIRE (pm.linkedIndex() == 4);
    }
    CHECK_FALSE (actions.isAsking());
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 9);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.currentName() == pm.programName (9));
}
