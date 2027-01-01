// The rules of the User bank (docs/ui/user-bank-design.md R38 to R47, and R22 and R28 for its sessions), as
// scripts both plugins run: tests/preset_unit/PresetUserBankTests.cpp and tests/bside/integration/UserBankTests.cpp.
//
// Templates over the rig, as ManagerSequence.h: it provides `proc`, `presets()` and `temp.dir` (a temporary folder),
// and is default-constructible. "Two instances" are two rigs with one folder; "behind the instance" is a file
// written here, without the manager.
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "ManagerSequence.h"
#include "SymLink.h"
#include "common/presets/PresetModel.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>

namespace vs::tsupport::userbank
{
using presets::Bank;
using presets::BankStatus;
using presets::PresetManager;
using presets::Program;
using presets::StoreOver;
using presets::UserBankState;
using Answer = PresetManager::SaveInPlace::Answer;
using sequence::sameSound;
using sequence::soundOf;

template <class RigT>
juce::File userFile (RigT& rig)
{
    return rig.temp.dir.getChildFile ("Banks").getChildFile ("User" + rig.presets().getSchema().instrument().bankExtension);
}

template <class RigT>
juce::File bankFileNamed (RigT& rig, const juce::String& name)
{
    return rig.temp.dir.getChildFile ("Banks").getChildFile (name + rig.presets().getSchema().instrument().bankExtension);
}

inline std::string bytesOf (const juce::File& f)
{
    juce::MemoryBlock mb;
    f.loadFileAsData (mb);
    return std::string (static_cast<const char*> (mb.getData()), mb.getSize());
}

/** The first continuous parameter that is part of a program. */
inline int someParam (const presets::Schema& schema)
{
    for (int i = 0; i < schema.numParams(); ++i)
        if (! schema.isExcluded (i) && ! schema.spec (i).discrete && schema.spec (i).hi > schema.spec (i).lo)
            return i;
    throw std::runtime_error ("no continuous parameter");
}

/** Changes the sound, as a knob does. */
template <class RigT>
void turnKnob (RigT& rig, float normalised)
{
    const auto& schema = rig.presets().getSchema();
    rig.proc.getState().getParameter (schema.spec (someParam (schema)).id)->setValueNotifyingHost (normalised);
}

/** A program that is not blank: one parameter at `normalised` of its range, and a name. */
inline Program programNamed (const presets::Schema& schema, const juce::String& name, float normalised)
{
    auto p = presets::makeInitProgram (schema);
    const int i = someParam (schema);
    p.meta.name = name;
    p.values[static_cast<size_t> (i)] = schema.sanitise (i, static_cast<double> (schema.spec (i).lo + normalised * (schema.spec (i).hi - schema.spec (i).lo)));
    return p;
}

inline void writeBank (const presets::Schema& schema, const juce::File& f, const Bank& b)
{
    const auto text = presets::toJson (schema, b);
    REQUIRE (f.getParentDirectory().createDirectory());
    REQUIRE (f.replaceWithData (text.data(), text.size()));
}

inline Bank bankIn (const presets::Schema& schema, const juce::File& f)
{
    Bank b;
    REQUIRE (sequence::readBank (schema, f, b));
    return b;
}

/** Another instance's write: one slot of the file, without the manager under test. */
inline void writeSlot (const presets::Schema& schema, const juce::File& f, int slot, const Program& p)
{
    auto b = f.existsAsFile() ? bankIn (schema, f) : presets::makeInitBank (schema);
    b.programs[static_cast<size_t> (slot)] = p;
    writeBank (schema, f, b);
}

/** Everything a write can change in the manager, as text. */
template <class RigT>
std::string stateText (RigT& rig)
{
    auto& pm = rig.presets();
    auto s = pm.createSessionInfo().toXmlString() + " status " + juce::String (static_cast<int> (pm.bankStatus()));
    for (int i = 0; i < pm.bankSize(); ++i)
        s << "|" << pm.programName (i);
    for (const auto v : soundOf (rig))
        s << " " << juce::String (v, 9);
    return s.toStdString();
}

inline void onHostThread (const std::function<void()>& f) { std::thread (f).join(); }

// ---- R38 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void userAlwaysExists()
{
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    const auto file = userFile (rig);
    CHECK (pm.userBankFile() == file);

    SECTION ("without a file: 64 empty slots, and looking creates nothing")
    {
        pm.refreshUserBank();
        CHECK (pm.userBankState() == UserBankState::Absent);
        CHECK (pm.userBankError().isEmpty());
        CHECK (pm.firstEmptySlot() == 0);
        REQUIRE (pm.showUser() == juce::String());
        CHECK (pm.isUserBankShown());
        CHECK (pm.bankStatus() == BankStatus::User);
        CHECK (pm.bankName() == "User");
        for (int i = 0; i < pm.bankSize(); ++i)
        {
            INFO ("slot " << i);
            CHECK (pm.isSlotEmpty (i));
            CHECK (pm.isUserSlotEmpty (i));
            CHECK (pm.programName (i) == "Init");
        }
        CHECK_FALSE (rig.temp.dir.exists());
    }
    SECTION ("the first save creates the file with one program")
    {
        turnKnob (rig, 0.31f);
        const auto sound = soundOf (rig);
        int slot = -1;
        REQUIRE (pm.storeInUser (slot, "First") == juce::String());
        CHECK (slot == 0);
        CHECK (entriesOf (file.getParentDirectory()) == std::vector<std::string> { file.getFileName().toStdString() });
        const auto b = bankIn (schema, file);
        CHECK (b.name == "User");
        CHECK (b.programs[0].meta.name == "First");
        CHECK (sameSound (schema, b.programs[0].values, sound));
        for (size_t i = 1; i < b.programs.size(); ++i)
            CHECK (presets::isEmptyProgram (schema, b.programs[i]));
        CHECK (pm.userBankState() == UserBankState::Ready);
        CHECK (pm.isUserBankShown());
        CHECK (pm.linkedIndex() == 0);
        CHECK_FALSE (pm.isDetached());
        CHECK_FALSE (pm.isModified());
        CHECK (pm.currentName() == "First");
        CHECK (pm.firstEmptySlot() == 1);
    }
    SECTION ("a bank file called User is the User bank, shown as User whatever name it holds")
    {
        auto b = presets::makeInitBank (schema);
        b.name = "Evening set";
        b.programs[2] = programNamed (schema, "Old one", 0.7f);
        writeBank (schema, file, b);
        const bool opened = GENERATE (false, true); // by showUser, or chosen as a bank file
        REQUIRE ((opened ? pm.loadBankFile (file) : pm.showUser()) == juce::String());
        CHECK (pm.isUserBankShown());
        CHECK (pm.bankName() == "User");
        CHECK (pm.gridBankName() == "User");
        CHECK (pm.programName (2) == "Old one");
        CHECK (pm.userSlotMeta (2).name == "Old one");
        CHECK_FALSE (pm.isUserSlotEmpty (2));
        CHECK (pm.firstEmptySlot() == 0);
    }
    SECTION ("the file goes while the plugin runs: the programs held are written back with the new one")
    {
        int slot = 4;
        REQUIRE (pm.storeInUser (slot, "Kept") == juce::String());
        REQUIRE (file.deleteFile());
        pm.refreshUserBank();
        CHECK (pm.userSlotMeta (4).name == "Kept");
        slot = -1;
        turnKnob (rig, 0.9f);
        REQUIRE (pm.storeInUser (slot, "New") == juce::String());
        CHECK (slot == 0);
        const auto b = bankIn (schema, file);
        CHECK (b.programs[4].meta.name == "Kept");
        CHECK (b.programs[0].meta.name == "New");
    }
    SECTION ("no whole-file save takes User's place")
    {
        const bool exists = GENERATE (false, true);
        if (exists)
            writeSlot (schema, file, 1, programNamed (schema, "Mine", 0.4f));
        const auto bytes = bytesOf (file);
        CHECK (pm.saveBankCopy (file, "Copy").isNotEmpty());
        CHECK (pm.createBankFile (file, "New", 0, "P").isNotEmpty());
        CHECK (pm.saveProgramFile (file, "P").isNotEmpty());
        CHECK (pm.saveToneFile (file, 0, "T").isNotEmpty());
        CHECK (file.exists() == exists);
        CHECK (bytesOf (file) == bytes);
    }
}

// ---- R18's manager part ----------------------------------------------------------------------------------------------
template <class RigT>
void freeNames()
{
    RigT rig;
    auto& pm = rig.presets();
    CHECK (pm.suggestedUserName ("Copper Fanfare") == "Copper Fanfare");
    CHECK (pm.suggestedUserName ("Init") == "My program");
    CHECK (pm.suggestedUserName ("") == "My program");
    const auto store = [&] (const juce::String& name)
    {
        int slot = -1;
        REQUIRE (pm.storeInUser (slot, name) == juce::String());
    };
    store ("Copper Fanfare");
    CHECK (pm.suggestedUserName ("Copper Fanfare") == "Copper Fanfare 2");
    store ("Copper Fanfare 2");
    CHECK (pm.suggestedUserName ("Copper Fanfare") == "Copper Fanfare 3");
    CHECK (pm.suggestedUserName ("Copper Fanfare 2") == "Copper Fanfare 3");
    const auto longest = juce::String::repeatedString ("x", presets::kMaxNameChars);
    store (longest);
    const auto next = pm.suggestedUserName (longest);
    CHECK (next.length() <= presets::kMaxNameChars);
    CHECK (next.endsWith (" 2"));
}

// ---- R39 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void emptySlots()
{
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();

    SECTION ("what empty means")
    {
        const auto blank = presets::makeInitProgram (schema);
        CHECK (presets::isEmptyProgram (schema, blank));
        auto p = blank;
        p.meta.name = "Lead";
        CHECK_FALSE (presets::isEmptyProgram (schema, p));
        p = blank;
        p.meta.name = "init"; // the name exactly
        CHECK_FALSE (presets::isEmptyProgram (schema, p));
        p = blank;
        p.meta.category = "Bass";
        CHECK_FALSE (presets::isEmptyProgram (schema, p));
        p = blank;
        p.meta.author = "Me";
        CHECK_FALSE (presets::isEmptyProgram (schema, p));
        for (int i = 0; i < schema.numParams(); ++i)
        {
            const auto& s = schema.spec (i);
            if (! (s.hi > s.lo))
                continue;
            p = blank;
            const bool atTop = std::abs (s.hi - s.def) < std::abs (s.def - s.lo);
            p.values[static_cast<size_t> (i)] = atTop ? s.lo : s.hi;
            INFO (s.id);
            CHECK (presets::isEmptyProgram (schema, p) == schema.isExcluded (i)); // master volume is in no program
        }
    }
    SECTION ("next and previous skip the empty slots of User")
    {
        auto b = presets::makeInitBank (schema);
        for (const int i : { 0, 1, 2, 8 })
            b.programs[static_cast<size_t> (i)] = programNamed (schema, "P" + juce::String (i), 0.1f + 0.1f * static_cast<float> (i));
        writeBank (schema, userFile (rig), b);
        REQUIRE (pm.showUser() == juce::String());
        REQUIRE (pm.selectProgram (2)); // A3
        CHECK (pm.selectNext());
        CHECK (pm.linkedIndex() == 8); // B1
        CHECK (pm.selectNext());
        CHECK (pm.linkedIndex() == 0);
        CHECK (pm.selectPrevious());
        CHECK (pm.linkedIndex() == 8);
        CHECK (pm.selectPrevious());
        CHECK (pm.linkedIndex() == 2);
    }
    SECTION ("without another program they do nothing")
    {
        writeSlot (schema, userFile (rig), 5, programNamed (schema, "Only", 0.2f));
        REQUIRE (pm.showUser() == juce::String());
        REQUIRE (pm.selectProgram (5));
        turnKnob (rig, 0.8f);
        const auto epoch = pm.programEpoch();
        const auto before = stateText (rig);
        CHECK_FALSE (pm.selectNext());
        CHECK_FALSE (pm.selectPrevious());
        CHECK (pm.programEpoch() == epoch);
        CHECK (stateText (rig) == before);
    }
    SECTION ("a bank file is stepped through slot by slot")
    {
        const auto file = bankFileNamed (rig, "Other");
        writeBank (schema, file, presets::makeInitBank (schema));
        REQUIRE (pm.loadBankFile (file) == juce::String());
        CHECK_FALSE (pm.isUserBankShown());
        CHECK (pm.selectNext());
        CHECK (pm.linkedIndex() == 1);
    }
}

// ---- R41 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void versionsOfASlot()
{
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    const bool inUser = GENERATE (true, false); // User, and a bank file of the user's
    const auto file = inUser ? userFile (rig) : bankFileNamed (rig, "Live");
    INFO ((inUser ? "User" : "a bank file"));
    auto b = presets::makeInitBank (schema);
    b.programs[3] = programNamed (schema, "Mine", 0.3f);
    b.programs[6] = programNamed (schema, "Other", 0.6f);
    writeBank (schema, file, b);
    REQUIRE (pm.loadBankFile (file) == juce::String());
    REQUIRE (pm.selectProgram (3));

    /** Save in place is allowed, and does write; or is not, and leaves the bytes alone. */
    const auto expectWrites = [&] (int slot)
    {
        const auto answer = pm.checkSaveInPlace();
        CHECK (answer.answer == Answer::Writes);
        CHECK (answer.slot == slot);
        turnKnob (rig, 0.77f);
        const auto sound = soundOf (rig);
        REQUIRE (pm.storeInBank (slot, pm.currentName(), pm.programEpoch(), StoreOver::OwnVersion) == juce::String());
        CHECK (sameSound (schema, bankIn (schema, file).programs[static_cast<size_t> (slot)].values, sound));
        CHECK (pm.checkSaveInPlace().answer == Answer::Writes); // it is this instance's own version now
    };
    const auto expectOther = [&] (const juce::String& heldName)
    {
        const auto answer = pm.checkSaveInPlace();
        CHECK (answer.answer == Answer::OtherVersion);
        CHECK (answer.slot == 3);
        CHECK (answer.held.name == heldName);
        const auto bytes = bytesOf (file);
        const auto sound = soundOf (rig);
        CHECK (pm.storeInBank (3, "Mine", pm.programEpoch(), StoreOver::OwnVersion) == presets::kSlotHoldsAnother);
        CHECK (bytesOf (file) == bytes);
        CHECK (soundOf (rig) == sound);
    };

    SECTION ("loaded and edited: the version it was loaded from is in the slot")
    {
        turnKnob (rig, 0.5f);
        expectWrites (3);
    }
    SECTION ("another sound was put there behind the instance")
    {
        turnKnob (rig, 0.5f);
        writeSlot (schema, file, 3, programNamed (schema, "Mine", 0.9f));
        expectOther ("Mine");
    }
    SECTION ("another name alone is another version")
    {
        turnKnob (rig, 0.5f);
        writeSlot (schema, file, 3, programNamed (schema, "mine", 0.3f));
        expectOther ("mine");
    }
    SECTION ("another program elsewhere in the file is not")
    {
        turnKnob (rig, 0.5f);
        writeSlot (schema, file, 6, programNamed (schema, "Changed", 0.9f));
        expectWrites (3);
        CHECK (bankIn (schema, file).programs[6].meta.name == "Changed");
    }
    SECTION ("the slot was emptied: nothing can be lost")
    {
        turnKnob (rig, 0.5f);
        writeSlot (schema, file, 3, presets::makeInitProgram (schema));
        expectWrites (3);
    }
    SECTION ("a rename made here is not another version")
    {
        const bool fromHost = GENERATE (false, true);
        if (fromHost)
            onHostThread ([&] { rig.proc.changeProgramName (3, "Renamed"); });
        else
            REQUIRE (pm.renameProgram (3, "Renamed") == juce::String());
        REQUIRE (bankIn (schema, file).programs[3].meta.name == "Renamed");
        expectWrites (3);
    }
    SECTION ("a rename of a slot that holds another version by now is refused, and the slot is shown as it is (R43)")
    {
        const int slot = GENERATE (3, 6); // linked to the current program, and not
        const bool fromHost = GENERATE (false, true);
        writeSlot (schema, file, slot, programNamed (schema, "Theirs", 0.9f));
        const auto bytes = bytesOf (file);
        const auto generation = pm.bankGeneration();
        int told = 0;
        struct Told final : juce::ChangeListener
        {
            int& count;
            explicit Told (int& c) : count (c) {}
            void changeListenerCallback (juce::ChangeBroadcaster*) override { ++count; }
        } listener (told);
        pm.changes().addChangeListener (&listener);
        if (fromHost)
            onHostThread ([&] { rig.proc.changeProgramName (slot, "Renamed"); });
        else
            CHECK (pm.renameProgram (slot, "Renamed") == presets::kRenameSlotHoldsAnother);
        pm.changes().removeChangeListener (&listener);
        CHECK (bytesOf (file) == bytes);
        CHECK (rig.proc.getProgramName (slot) == "Theirs"); // what the host is told
        CHECK (pm.bankGeneration() != generation);
        CHECK (told == (fromHost ? 0 : 1)); // observers are told on the message thread only
        CHECK (pm.currentName() == "Mine");
        CHECK (pm.isModified() == (slot == 3)); // as after a refresh (R44)
        // The next rename is an informed one; it does not make the slot this instance's version.
        REQUIRE (pm.renameProgram (slot, "Renamed") == juce::String());
        CHECK (bankIn (schema, file).programs[static_cast<size_t> (slot)].meta.name == "Renamed");
        if (slot == 3)
        {
            turnKnob (rig, 0.5f);
            expectOther ("Renamed");
        }
    }
    SECTION ("a program in no slot has nowhere to be written")
    {
        pm.initialise();
        CHECK (pm.checkSaveInPlace().answer == Answer::NoSlot);
        pm.showFactoryBankFirstProgram();
        CHECK (pm.checkSaveInPlace().answer == Answer::NoSlot);
    }
    SECTION ("a restored session: only when it came back unchanged and equal to its slot")
    {
        const bool edited = GENERATE (false, true);
        if (edited)
            turnKnob (rig, 0.5f);
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        pm.pollRequests();
        REQUIRE (pm.linkedIndex() == 3);
        REQUIRE (pm.isModified() == edited);
        if (edited)
            expectOther ("Mine");
        else
            expectWrites (3);
    }
    SECTION ("the file cannot be read")
    {
        REQUIRE (file.replaceWithText ("{ damaged"));
        const auto answer = pm.checkSaveInPlace();
        CHECK (answer.answer == Answer::CannotRead);
        CHECK (answer.error.isNotEmpty());
    }
    SECTION ("a program chosen to be replaced must be the one the user was asked about")
    {
        const auto asked = pm.slotProgram (6); // the question: replace "Other"?
        REQUIRE (asked.has_value());
        if (inUser)
        {
            CHECK (pm.userSlotProgram (6)->meta.name == "Other");
            writeSlot (schema, file, 6, programNamed (schema, "Came later", 0.9f));
            const auto bytes = bytesOf (file);
            CHECK (pm.replaceInUser (6, asked, "Mine") == presets::kSlotHoldsAnother);
            CHECK (bytesOf (file) == bytes);
            CHECK (pm.userSlotMeta (6).name == "Came later"); // shown now, for a new question
            CHECK (pm.replaceInUser (6, asked, "Mine") == presets::kSlotHoldsAnother); // the old answer stays refused
            CHECK (pm.replaceInUser (6, {}, "Mine") == presets::kSlotHoldsAnother);
            CHECK (bytesOf (file) == bytes);
            CHECK (pm.replaceInUser (6, pm.userSlotProgram (6), "Mine") == juce::String());
            CHECK (bankIn (schema, file).programs[6].meta.name == "Mine");
            CHECK (pm.linkedIndex() == 6);
        }
    }
}

// ---- R43 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void twoInstances()
{
    RigT one, two;
    two.presets().setLocations (one.presets().getLocations());
    const auto& schema = one.presets().getSchema();
    const auto file = userFile (one);
    writeSlot (schema, file, 0, programNamed (schema, "Zero", 0.2f));
    REQUIRE (one.presets().showUser() == juce::String());
    REQUIRE (two.presets().showUser() == juce::String());
    turnKnob (one, 0.4f);
    turnKnob (two, 0.6f);
    const auto soundOne = soundOf (one), soundTwo = soundOf (two);

    SECTION ("both aim at the first empty slot they see: two slots")
    {
        REQUIRE (one.presets().firstEmptySlot() == 1);
        REQUIRE (two.presets().firstEmptySlot() == 1);
        int a = 1, b = 1;
        REQUIRE (one.presets().storeInUser (a, "From one") == juce::String());
        REQUIRE (two.presets().storeInUser (b, "From two") == juce::String());
        CHECK (a == 1);
        CHECK (b == 2);
        CHECK (two.presets().linkedIndex() == 2);
        const auto bank = bankIn (schema, file);
        CHECK (bank.programs[0].meta.name == "Zero");
        CHECK (bank.programs[1].meta.name == "From one");
        CHECK (sameSound (schema, bank.programs[1].values, soundOne));
        CHECK (bank.programs[2].meta.name == "From two");
        CHECK (sameSound (schema, bank.programs[2].values, soundTwo));
    }
    SECTION ("saving by turns keeps every program")
    {
        for (int k = 0; k < 4; ++k)
        {
            int a = -1, b = -1;
            REQUIRE (one.presets().storeInUser (a, "One " + juce::String (k)) == juce::String());
            REQUIRE (two.presets().storeInUser (b, "Two " + juce::String (k)) == juce::String());
            CHECK (a == 1 + 2 * k);
            CHECK (b == 2 + 2 * k);
        }
        const auto bank = bankIn (schema, file);
        for (size_t k = 0; k < 4; ++k)
        {
            CHECK (bank.programs[1 + 2 * k].meta.name == "One " + juce::String (static_cast<int> (k)));
            CHECK (bank.programs[2 + 2 * k].meta.name == "Two " + juce::String (static_cast<int> (k)));
        }
    }
    SECTION ("a host's rename, on its own thread, changes one slot")
    {
        int a = -1;
        REQUIRE (one.presets().storeInUser (a, "From one") == juce::String());
        onHostThread ([&] { two.proc.changeProgramName (0, "Renamed"); });
        auto bank = bankIn (schema, file);
        CHECK (bank.programs[0].meta.name == "Renamed");
        CHECK (bank.programs[1].meta.name == "From one");
        CHECK (two.presets().programName (0) == "Renamed");
        // And the other instance's program is still seen as a change of the file.
        two.presets().refreshUserBank();
        CHECK (two.presets().programName (1) == "From one");
        // The other way round: a store after the other's rename.
        int b = -1;
        REQUIRE (one.presets().storeInUser (b, "Later") == juce::String());
        bank = bankIn (schema, file);
        CHECK (bank.programs[0].meta.name == "Renamed");
        CHECK (bank.programs[2].meta.name == "Later");
    }
    SECTION ("storeInBankFile changes one slot of a bank file, User too")
    {
        const auto other = bankFileNamed (one, "Shared");
        writeSlot (schema, other, 9, programNamed (schema, "Nine", 0.9f));
        REQUIRE (one.presets().storeInBankFile (other, 1, "From one") == juce::String());
        REQUIRE (two.presets().storeInBankFile (other, 2, "From two") == juce::String());
        REQUIRE (one.presets().storeInBank (3, "Again") == juce::String());
        const auto bank = bankIn (schema, other);
        CHECK (bank.programs[1].meta.name == "From one");
        CHECK (bank.programs[2].meta.name == "From two");
        CHECK (bank.programs[3].meta.name == "Again");
        CHECK (bank.programs[9].meta.name == "Nine");
        REQUIRE (one.presets().storeInBankFile (file, 5, "In user") == juce::String());
        CHECK (one.presets().isUserBankShown());
        CHECK (bankIn (schema, file).programs[0].meta.name == "Zero");
        CHECK (bankIn (schema, file).programs[5].meta.name == "In user");
    }
    SECTION ("the other instance filled the bank: nothing is written")
    {
        auto full = bankIn (schema, file);
        for (size_t i = 0; i < full.programs.size(); ++i)
            full.programs[i] = programNamed (schema, "F" + juce::String (static_cast<int> (i)), 0.5f);
        writeBank (schema, file, full);
        const auto bytes = bytesOf (file);
        int slot = one.presets().firstEmptySlot();
        REQUIRE (slot == 1);
        CHECK (one.presets().storeInUser (slot, "No room") == presets::kUserBankFull);
        CHECK (slot == 1);
        CHECK (bytesOf (file) == bytes);
        CHECK (one.presets().firstEmptySlot() == -1); // shown now
        CHECK (one.presets().isModified());
    }
}

// ---- R44 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void refreshing()
{
    RigT one, two;
    two.presets().setLocations (one.presets().getLocations());
    auto& pm = two.presets();
    const auto& schema = pm.getSchema();
    const bool inUser = GENERATE (true, false);
    const auto file = inUser ? userFile (one) : bankFileNamed (one, "Live");
    INFO ((inUser ? "User" : "a bank file"));
    writeSlot (schema, file, 4, programNamed (schema, "Four", 0.4f));
    REQUIRE (one.presets().loadBankFile (file) == juce::String());
    REQUIRE (pm.loadBankFile (file) == juce::String());
    REQUIRE (pm.selectProgram (4));
    REQUIRE_FALSE (pm.refreshUserBank()); // nothing changed since
    const auto epoch = pm.programEpoch();
    const auto generation = pm.bankGeneration();
    const auto sound = soundOf (two);

    const auto sameProgram = [&]
    {
        CHECK (pm.programEpoch() == epoch);
        CHECK (soundOf (two) == sound);
        CHECK (pm.linkedIndex() == 4);
        CHECK_FALSE (pm.isDetached());
        CHECK (pm.currentName() == "Four");
    };

    SECTION ("another slot: shown after the refresh, the program is as it was")
    {
        turnKnob (one, 0.9f);
        REQUIRE (one.presets().storeInBank (7, "Seven") == juce::String());
        CHECK (pm.programName (7) == "Init"); // memory, until the refresh
        CHECK (pm.refreshUserBank());
        CHECK (pm.programName (7) == "Seven");
        CHECK (pm.bankGeneration() != generation);
        sameProgram();
        CHECK_FALSE (pm.isModified());
        const auto after = pm.bankGeneration();
        CHECK_FALSE (pm.refreshUserBank());
        CHECK (pm.bankGeneration() == after);
    }
    SECTION ("the slot of the unchanged program was replaced: marked changed")
    {
        turnKnob (one, 0.9f);
        REQUIRE (one.presets().storeInBank (4, "Other") == juce::String());
        CHECK (pm.refreshUserBank());
        sameProgram();
        CHECK (pm.isModified());
    }
    SECTION ("before a store as well")
    {
        turnKnob (one, 0.9f);
        REQUIRE (one.presets().storeInBank (7, "Seven") == juce::String());
        REQUIRE (pm.storeInBank (8, "Eight") == juce::String());
        CHECK (pm.programName (7) == "Seven");
    }
    SECTION ("the host and the editor are told with no lock held")
    {
        struct Listener final : juce::AudioProcessorListener, juce::ChangeListener
        {
            struct Result
            {
                std::atomic<bool> writerFree { false }, namesRead { false };
            };
            PresetManager& manager;
            std::vector<std::thread> threads; // joined when no lock can be held any more: a blocked one is free by then
            int told = 0, unlocked = 0;
            explicit Listener (PresetManager& m) : manager (m) {}
            ~Listener() override
            {
                for (auto& t : threads)
                    t.join();
            }
            Listener (const Listener&) = delete;
            Listener& operator= (const Listener&) = delete;
            void ask()
            {
                ++told;
                const auto r = std::make_shared<Result>();
                threads.emplace_back ([r, &m = manager] {
                    if (m.writerLock().tryEnter())
                    {
                        r->writerFree = true;
                        m.writerLock().exit();
                    }
                    juce::ignoreUnused (m.currentName()); // takes the small lock
                    r->namesRead = true;
                });
                const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (5);
                while (! r->namesRead && std::chrono::steady_clock::now() < until)
                    std::this_thread::yield();
                unlocked += r->namesRead && r->writerFree ? 1 : 0;
            }
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override { ask(); }
            void changeListenerCallback (juce::ChangeBroadcaster*) override { ask(); }
        };
        turnKnob (one, 0.9f);
        REQUIRE (one.presets().storeInBank (4, "Other") == juce::String());
        Listener listener (pm);
        two.proc.addListener (&listener);
        pm.changes().addChangeListener (&listener);
        CHECK (pm.refreshUserBank());
        two.proc.removeListener (&listener);
        pm.changes().removeChangeListener (&listener);
        CHECK (listener.told >= 2);
        CHECK (listener.unlocked == listener.told);
    }
}

// ---- R45 -------------------------------------------------------------------------------------------------------------
/** Every kind of write into User, each refused with the file's bytes as they were. */
template <class RigT>
void everyWriteRefused (RigT& rig, const juce::File& file, const juce::String& reason)
{
    auto& pm = rig.presets();
    const auto bytes = bytesOf (file);
    const auto names = entriesOf (file.getParentDirectory());
    const auto before = stateText (rig);
    const auto refused = [&] (const char* what, const std::function<juce::String()>& write)
    {
        INFO (what);
        const auto answer = write();
        CHECK (answer.isNotEmpty());
        if (reason.isNotEmpty())
            CHECK (answer.contains (reason));
        CHECK (bytesOf (file) == bytes);
        CHECK (entriesOf (file.getParentDirectory()) == names);
        CHECK (stateText (rig) == before);
    };
    int slot = -1;
    refused ("storeInUser, first empty", [&] { return pm.storeInUser (slot, "X"); });
    CHECK (slot == -1);
    refused ("storeInUser, a slot", [&] { int s = 9; return pm.storeInUser (s, "X"); });
    refused ("replaceInUser", [&] { return pm.replaceInUser (0, pm.userSlotProgram (0), "X"); });
    refused ("storeInBankFile", [&] { return pm.storeInBankFile (file, 0, "X"); });
    if (pm.isUserBankShown())
    {
        refused ("storeInBank", [&] { return pm.storeInBank (0, "X"); });
        refused ("storeInBank, own version", [&] { return pm.storeInBank (0, "X", {}, StoreOver::OwnVersion); });
        refused ("renameProgram", [&] { return pm.renameProgram (0, "X"); });
        refused ("a host's rename", [&] {
            onHostThread ([&] { rig.proc.changeProgramName (0, "X"); });
            return juce::String (reason.isEmpty() ? "-" : reason); // a host gets no answer: the bytes and names are checked
        });
    }
}

template <class RigT>
void unreadable()
{
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    const auto file = userFile (rig);
    const bool shownBefore = GENERATE (true, false); // it goes bad while shown, or is found bad
    INFO ((shownBefore ? "shown before" : "never shown"));
    writeSlot (schema, file, 0, programNamed (schema, "Zero", 0.2f));
    if (shownBefore)
    {
        REQUIRE (pm.showUser() == juce::String());
        turnKnob (rig, 0.5f);
    }
    const auto cannotBeRead = [&]
    {
        pm.refreshUserBank();
        CHECK (pm.userBankState() == UserBankState::Unreadable);
        CHECK (pm.userBankError().startsWith (file.getFileName() + ": "));
        CHECK (pm.firstEmptySlot() == -1);
        CHECK_FALSE (pm.isUserSlotEmpty (1));
        if (! shownBefore)
        {
            const auto before = stateText (rig);
            CHECK (pm.showUser() == pm.userBankError());
            CHECK (stateText (rig) == before);
        }
    };

    SECTION ("damaged")
    {
        REQUIRE (file.replaceWithText ("{ \"format\": "));
        cannotBeRead();
        everyWriteRefused (rig, file, {});
    }
    SECTION ("a newer format")
    {
        auto text = juce::String (bytesOf (file));
        REQUIRE (text.contains ("\"format\": 1"));
        REQUIRE (file.replaceWithText (text.replaceFirstOccurrenceOf ("\"format\": 1", "\"format\": 2")));
        cannotBeRead();
        everyWriteRefused (rig, file, {});
    }
    SECTION ("empty")
    {
        REQUIRE (file.replaceWithText (""));
        cannotBeRead();
        everyWriteRefused (rig, file, {});
    }
#if ! JUCE_WINDOWS
    SECTION ("no permission to read")
    {
        struct NoPermission
        {
            std::filesystem::path p;
            explicit NoPermission (const juce::File& f) : p (fsPath (f)) { std::filesystem::permissions (p, std::filesystem::perms::none); }
            ~NoPermission()
            {
                std::error_code ec;
                std::filesystem::permissions (p, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
            }
            NoPermission (const NoPermission&) = delete;
            NoPermission& operator= (const NoPermission&) = delete;
        };
        const auto bytes = bytesOf (file);
        {
            const NoPermission none (file);
            if (bytesOf (file) == bytes)
                WARN ("permissions do not stop a read here (a user with root rights)");
            else
            {
                cannotBeRead();
                everyWriteRefused (rig, file, {});
            }
        }
        CHECK (bytesOf (file) == bytes);
    }
#endif
    SECTION ("a link")
    {
        const auto real = rig.temp.dir.getChildFile ("Elsewhere").getChildFile ("real.bank");
        REQUIRE (real.getParentDirectory().createDirectory());
        REQUIRE (file.copyFileTo (real));
        REQUIRE (file.deleteFile());
        const bool dangling = GENERATE (false, true);
        if (! makeLink (file, fsPath (dangling ? rig.temp.dir.getChildFile ("nowhere") : real)))
            WARN ("links cannot be made here");
        else
        {
            const auto bytes = bytesOf (real);
            cannotBeRead();
            CHECK (pm.userBankError().contains ("is a link"));
            everyWriteRefused (rig, file, "link");
            CHECK (isLink (file));
            CHECK (bytesOf (real) == bytes);
            CHECK_FALSE (rig.temp.dir.getChildFile ("nowhere").exists());
        }
    }
    SECTION ("a cloud service's placeholder stands for it")
    {
        REQUIRE (file.deleteFile());
        REQUIRE (file.getSiblingFile ("." + file.getFileName() + ".icloud").replaceWithText ("x"));
        cannotBeRead();
        everyWriteRefused (rig, file, {});
        CHECK_FALSE (file.exists());
    }
    SECTION ("readable again: as before")
    {
        const auto bytes = bytesOf (file);
        REQUIRE (file.replaceWithText ("{ damaged"));
        cannotBeRead();
        REQUIRE (file.replaceWithData (bytes.data(), bytes.size()));
        CHECK (pm.refreshUserBank());
        CHECK (pm.userBankState() == UserBankState::Ready);
        CHECK (pm.userBankError().isEmpty());
        int slot = -1;
        CHECK (pm.storeInUser (slot, "Back") == juce::String());
        CHECK (slot == 1);
        CHECK (bankIn (schema, file).programs[0].meta.name == "Zero");
    }
    SECTION ("a read-only file is readable, and a store says what is wrong")
    {
        struct ReadOnly
        {
            juce::File f;
            explicit ReadOnly (const juce::File& file) : f (file) { f.setReadOnly (true, false); }
            ~ReadOnly() { f.setReadOnly (false, false); }
            ReadOnly (const ReadOnly&) = delete;
            ReadOnly& operator= (const ReadOnly&) = delete;
        };
        const ReadOnly scope (file);
        if (file.hasWriteAccess())
            WARN ("read-only does not stop a write here (a user with root rights)");
        else
        {
            pm.refreshUserBank();
            CHECK (pm.userBankState() == UserBankState::Ready);
            const auto bytes = bytesOf (file);
            int slot = -1;
            CHECK (pm.storeInUser (slot, "X") == "The file is read-only (" + file.getFileName() + ")");
            CHECK (bytesOf (file) == bytes);
        }
    }
}

// ---- R47 -------------------------------------------------------------------------------------------------------------
template <class RigT>
void programNumbers (const Bank& factory)
{
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    writeSlot (schema, userFile (rig), 5, programNamed (schema, "User five", 0.5f));
    writeSlot (schema, bankFileNamed (rig, "Live"), 5, programNamed (schema, "Live five", 0.8f));
    const auto ask = [&] (int program) // from the host's thread, applied by the message thread's poll
    {
        onHostThread ([&] { rig.proc.setCurrentProgram (program); });
        pm.pollRequests();
    };

    SECTION ("Factory")
    {
        ask (5);
        CHECK (pm.currentName() == factory.programs[5].meta.name);
        CHECK (rig.proc.getProgramName (5) == factory.programs[5].meta.name);
        CHECK (pm.isFactoryBank());
    }
    SECTION ("a bank file")
    {
        REQUIRE (pm.loadBankFile (bankFileNamed (rig, "Live")) == juce::String());
        ask (5);
        CHECK (pm.currentName() == "Live five");
        CHECK (rig.proc.getProgramName (5) == "Live five");
    }
    SECTION ("User; an empty slot is a blank program; the disk is not read")
    {
        REQUIRE (pm.showUser() == juce::String());
        writeSlot (schema, userFile (rig), 5, programNamed (schema, "Newer", 0.9f));
        ask (5);
        CHECK (pm.currentName() == "User five");
        CHECK (rig.proc.getProgramName (5) == "User five");
        ask (6);
        CHECK (rig.proc.getProgramName (6) == "Init");
        CHECK (rig.proc.getCurrentProgram() == 6);
        CHECK (pm.currentName() == "Init");
        CHECK (pm.linkedIndex() == 6);
        CHECK_FALSE (pm.isDetached());
        CHECK_FALSE (pm.isModified());
        CHECK (sameSound (schema, soundOf (rig), presets::makeInitProgram (schema).values));
        CHECK (pm.checkSaveInPlace().answer == Answer::Writes); // an empty slot takes an edit with one click
    }
}

// ---- R22, R28 and "Song reopened" ------------------------------------------------------------------------------------
template <class RigT>
void sessions()
{
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    const auto file = userFile (rig);
    writeSlot (schema, file, 10, programNamed (schema, "Mine", 0.3f));
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.selectProgram (10));
    juce::MemoryBlock state;

    const auto restoreInto = [&state] (RigT& other)
    {
        other.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        CHECK (other.presets().bankStatus() == BankStatus::Pending);
        other.presets().pollRequests();
    };

    SECTION ("the properties of 0.10.x, no more and no fewer")
    {
        const auto info = pm.createSessionInfo();
        juce::StringArray names;
        for (int i = 0; i < info.getNumProperties(); ++i)
            names.add (info.getPropertyName (i).toString());
        CHECK (names.joinIntoString (",") == "bankKind,bank,bankName,program,name,category,author,modified");
        CHECK (info.getNumChildren() == 0);
        CHECK (info["bankKind"].toString() == "user");
        CHECK (info["bank"].toString() == file.getFileName());
        CHECK (info["bankName"].toString() == "User");
        CHECK (static_cast<int> (info["program"]) == 10);
        CHECK (info["name"].toString() == "Mine");
        CHECK_FALSE (static_cast<bool> (info["modified"]));
    }

    RigT other;
    other.presets().setLocations (pm.getLocations());
    auto& po = other.presets();

    SECTION ("B3 holds the same sound: unchanged")
    {
        rig.proc.getStateInformation (state);
        restoreInto (other);
        CHECK (po.isUserBankShown());
        CHECK (po.linkedIndex() == 10);
        CHECK_FALSE (po.isDetached());
        CHECK_FALSE (po.isModified());
        CHECK (po.checkSaveInPlace().answer == Answer::Writes);
    }
    SECTION ("B3 holds something else: changed, and Save asks")
    {
        rig.proc.getStateInformation (state);
        writeSlot (schema, file, 10, programNamed (schema, "Mine", 0.9f));
        restoreInto (other);
        CHECK (po.linkedIndex() == 10);
        CHECK (po.isModified());
        CHECK (sameSound (schema, soundOf (other), soundOf (rig)));
        CHECK (po.checkSaveInPlace().answer == Answer::OtherVersion);
    }
    SECTION ("saved with unsaved changes: Save asks")
    {
        turnKnob (rig, 0.5f);
        rig.proc.getStateInformation (state);
        restoreInto (other);
        CHECK (po.linkedIndex() == 10);
        CHECK (po.isModified());
        CHECK (po.checkSaveInPlace().answer == Answer::OtherVersion);
    }
    SECTION ("B3 is empty, or there is no file: an empty User bank, never a missing one; one click into B3")
    {
        rig.proc.getStateInformation (state);
        const bool noFile = GENERATE (false, true);
        if (noFile)
            REQUIRE (file.deleteFile());
        else
            writeSlot (schema, file, 10, presets::makeInitProgram (schema));
        restoreInto (other);
        CHECK (po.bankStatus() == BankStatus::User);
        CHECK (po.isUserBankShown());
        CHECK (po.bankName() == "User");
        CHECK (po.linkedIndex() == 10);
        CHECK_FALSE (po.isDetached());
        CHECK (po.isModified());
        CHECK (sameSound (schema, soundOf (other), soundOf (rig)));
        CHECK (po.checkSaveInPlace().answer == Answer::Writes);
        CHECK (file.exists() != noFile); // opening a song creates no file
        REQUIRE (po.storeInBank (10, "Mine", po.programEpoch(), StoreOver::OwnVersion) == juce::String());
        CHECK (bankIn (schema, file).programs[10].meta.name == "Mine");
    }
    SECTION ("User cannot be read: in no slot, the song's sound")
    {
        rig.proc.getStateInformation (state);
        REQUIRE (file.replaceWithText ("{ damaged"));
        restoreInto (other);
        CHECK (po.isDetached());
        CHECK (po.isModified());
        CHECK (po.userBankState() == UserBankState::Unreadable);
        CHECK (sameSound (schema, soundOf (other), soundOf (rig)));
        CHECK (bytesOf (file) == "{ damaged");
    }
    SECTION ("another bank file that is not there is still reported missing")
    {
        const auto live = bankFileNamed (rig, "Live");
        writeSlot (schema, live, 3, programNamed (schema, "Three", 0.3f));
        REQUIRE (pm.loadBankFile (live) == juce::String());
        REQUIRE (pm.selectProgram (3));
        rig.proc.getStateInformation (state);
        REQUIRE (live.deleteFile());
        restoreInto (other);
        CHECK (po.bankStatus() == BankStatus::Missing);
        CHECK (po.isDetached());
    }
}
} // namespace vs::tsupport::userbank
