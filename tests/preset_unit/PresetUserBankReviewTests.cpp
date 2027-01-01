// Independent review of the User bank in the manager (docs/ui/user-bank-design.md, R38 to R47), written from the
// contract.
#include "PresetTestHelpers.h"

#include "../support/UserBankScript.h"

#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <optional>
#include <utility>

using namespace vs::ptest;
namespace ub = vs::tsupport::userbank;
using vs::presets::BankStatus;
using vs::presets::PresetManager;
using vs::presets::StoreOver;
using vs::presets::UserBankState;
using Answer = PresetManager::SaveInPlace::Answer;

namespace
{
/** `f` runs between a save's capture of the sound and its read of the file, once. */
void onceBeforeTheRead (PresetManager& pm, std::function<void()> f)
{
    pm.setAfterCaptureHookForTest ([&pm, act = std::move (f)] {
        const auto now = act;
        pm.setAfterCaptureHookForTest ({});
        now();
    });
}
} // namespace

TEST_CASE ("User bank review: what happens to the file during the click decides, not what memory shows", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 0, ub::programNamed (schema, "Zero", 0.2f));
    ub::writeSlot (schema, file, 2, ub::programNamed (schema, "Two", 0.3f));
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.selectProgram (2));
    ub::turnKnob (rig, 0.8f);

    SECTION ("the free slot is taken: the next free one, and both programs are kept")
    {
        int slot = 1;
        onceBeforeTheRead (pm, [&] { ub::writeSlot (schema, file, 1, ub::programNamed (schema, "Theirs", 0.6f)); });
        REQUIRE (pm.storeInUser (slot, "Mine") == juce::String());
        CHECK (slot == 3);
        const auto b = ub::bankIn (schema, file);
        CHECK (b.programs[1].meta.name == "Theirs");
        CHECK (b.programs[2].meta.name == "Two");
        CHECK (b.programs[3].meta.name == "Mine");
    }
    SECTION ("the last free slot is before the one named: the search goes round")
    {
        auto full = ub::bankIn (schema, file);
        for (size_t i = 0; i < full.programs.size(); ++i)
            if (i != 4)
                full.programs[i] = ub::programNamed (schema, "F" + juce::String (static_cast<int> (i)), 0.5f);
        int slot = 9;
        onceBeforeTheRead (pm, [&] { ub::writeBank (schema, file, full); });
        REQUIRE (pm.storeInUser (slot, "Mine") == juce::String());
        CHECK (slot == 4);
    }
    SECTION ("own version is judged by the file: same size, one digit different")
    {
        onceBeforeTheRead (pm, [&] { ub::writeSlot (schema, file, 2, ub::programNamed (schema, "Twx", 0.3f)); });
        CHECK (pm.storeInBank (2, {}, pm.programEpoch(), StoreOver::OwnVersion) == vs::presets::kSlotHoldsAnother);
        CHECK (ub::bankIn (schema, file).programs[2].meta.name == "Twx");
        CHECK (pm.userSlotMeta (2).name == "Twx");
    }
    SECTION ("it became unreadable, a folder, or a link: refused, and nothing of it is changed")
    {
        const int kind = GENERATE (0, 1, 2);
        const auto real = rig.temp / "real.vsbank";
        onceBeforeTheRead (pm, [&] {
            if (kind == 0)
            {
                REQUIRE (file.replaceWithText ("{ damaged"));
                return;
            }
            REQUIRE (file.copyFileTo (real));
            REQUIRE (file.deleteFile());
            if (kind == 1)
                REQUIRE (file.createDirectory());
            else
                vs::tsupport::makeLink (file, vs::tsupport::fsPath (real));
        });
        int slot = -1;
        const auto before = pm.createSessionInfo();
        if (kind == 2 && ! vs::tsupport::makeLink (rig.temp / "probe", vs::tsupport::fsPath (real)))
            WARN ("links cannot be made here");
        else
        {
            CHECK (pm.storeInUser (slot, "Mine").isNotEmpty());
            CHECK (pm.userBankState() == UserBankState::Unreadable);
            CHECK (pm.createSessionInfo().isEquivalentTo (before));
            if (kind == 0)
                CHECK (readText (file) == "{ damaged");
            if (kind == 1)
                CHECK (file.isDirectory());
        }
    }
}

TEST_CASE ("User bank review: a store and a host rename change the bytes of one program only", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    vs::presets::Bank b = vs::presets::makeInitBank (schema);
    b.name = "Evening set";
    b.author = "Someone";
    for (size_t i = 0; i < b.programs.size(); i += 2)
        b.programs[i] = randomProgram (schema, 500u + static_cast<unsigned> (i), "R" + juce::String (static_cast<int> (i)));
    ub::writeBank (schema, file, b);
    const auto before = ub::bankIn (schema, file);
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.selectProgram (4));
    size_t changed = 4;

    SECTION ("a store")
    {
        ub::turnKnob (rig, 0.9f);
        REQUIRE (pm.storeInBank (4, {}, pm.programEpoch(), StoreOver::OwnVersion) == juce::String());
    }
    SECTION ("a host's rename of another slot")
    {
        changed = 6;
        ub::onHostThread ([&] { rig.proc.changeProgramName (6, "From the host"); });
    }
    const auto after = ub::bankIn (schema, file);
    CHECK (after.name == "Evening set"); // the file keeps its own name
    CHECK (after.author == "Someone");
    CHECK (pm.bankName() == "User");
    for (size_t i = 0; i < before.programs.size(); ++i)
    {
        INFO ("slot " << i);
        CHECK ((vs::presets::toJson (schema, before.programs[i]) == vs::presets::toJson (schema, after.programs[i])) == (i != changed));
    }
}

TEST_CASE ("User bank review: an Init with one changed parameter takes a slot; the next save does not land on it", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    pm.initialise();
    ub::turnKnob (rig, 0.9f);
    int a = -1, b = -1;
    REQUIRE (pm.storeInUser (a) == juce::String()); // under its own name, "Init"
    CHECK (pm.userSlotMeta (a).name == "Init");
    CHECK_FALSE (pm.isUserSlotEmpty (a));
    REQUIRE (pm.storeInUser (b, "Next") == juce::String());
    CHECK (a == 0);
    CHECK (b == 1);
}

TEST_CASE ("User bank review: a program change never reads the disk, whatever became of the file", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const bool inUser = GENERATE (true, false);
    const auto file = inUser ? ub::userFile (rig) : ub::bankFileNamed (rig, "Live");
    ub::writeSlot (schema, file, 5, ub::programNamed (schema, "Five", 0.5f));
    REQUIRE (pm.loadBankFile (file) == juce::String());
    if (GENERATE (true, false))
        REQUIRE (file.deleteFile());
    else
        REQUIRE (file.replaceWithText ("{ damaged"));
    const auto generation = pm.bankGeneration();
    ub::onHostThread ([&] { rig.proc.setCurrentProgram (5); });
    pm.pollRequests();
    CHECK (pm.currentName() == "Five");
    pm.getGate().postMidiProgram (6);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 6);
    rig.proc.setCurrentProgram (5); // on the message thread
    CHECK (pm.currentName() == "Five");
    CHECK (pm.bankGeneration() == generation);
    CHECK (pm.bankStatus() == BankStatus::User);
}

TEST_CASE ("User bank review: a 0.10.x song whose bank file is called User opens with its programs", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    auto b = vs::presets::makeInitBank (schema);
    b.name = "Evening set"; // 0.10.x showed the file's own name and saved it in the song
    b.programs[7] = ub::programNamed (schema, "Seven", 0.7f);
    ub::writeBank (schema, ub::userFile (rig), b);
    pm.applyProgram (b.programs[7], -1, false);
    auto info = pm.createSessionInfo();
    info.setProperty ("bankKind", "user", nullptr);
    info.setProperty ("bank", ub::userFile (rig).getFileName(), nullptr);
    info.setProperty ("bankName", "Evening set", nullptr);
    info.setProperty ("program", "7", nullptr);
    info.setProperty ("modified", "0", nullptr);
    pm.restoreSessionInfo (info);
    pm.pollRequests();
    CHECK (pm.isUserBankShown());
    CHECK (pm.bankName() == "User");
    CHECK (pm.linkedIndex() == 7);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.programName (7) == "Seven");
    CHECK (pm.checkSaveInPlace().answer == Answer::Writes);
}

TEST_CASE ("User bank review: a session restored while a store writes keeps its own link and has no origin", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 3, ub::programNamed (schema, "Three", 0.3f));
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.selectProgram (3));
    ub::turnKnob (rig, 0.5f); // the song: B3 with unsaved changes
    juce::MemoryBlock state;
    rig.proc.getStateInformation (state);
    ub::turnKnob (rig, 0.9f);
    bool restored = false; // (a hook that replaces itself would destroy its own captures)
    pm.setAfterWriteHookForTest ([&] {
        if (std::exchange (restored, true))
            return;
        ub::onHostThread ([&] { rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize())); });
    });
    int slot = -1;
    CHECK (PresetManager::isRestoredMeanwhile (pm.storeInUser (slot, "New")));
    CHECK (slot == -1);
    pm.pollRequests();
    CHECK (pm.linkedIndex() == 3);
    CHECK (pm.isModified());
    CHECK (pm.userSlotMeta (0).name == "New");
    CHECK (pm.checkSaveInPlace().answer == Answer::OtherVersion);
}

// ---- Findings of the review -----------------------------------------------------------------------------------------------------

// Section 6 and R45. The file is not there at the first look; then a cloud service puts its placeholder there (or the
// name is taken by a folder). FileStamp is the same for "nothing" and for those, so without a file every refresh reads.
TEST_CASE ("User bank review 1: a User file that appears but cannot be read is not shown as an empty User bank", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto file = ub::userFile (rig);
    pm.refreshUserBank();
    REQUIRE (pm.userBankState() == UserBankState::Absent);
    REQUIRE (file.getParentDirectory().createDirectory());
    if (GENERATE (true, false))
        REQUIRE (file.getSiblingFile ("." + file.getFileName() + ".icloud").replaceWithText ("x"));
    else
        REQUIRE (file.createDirectory());
    pm.refreshUserBank();
    CHECK (pm.userBankState() == UserBankState::Unreadable);
    CHECK (pm.firstEmptySlot() == -1);
    CHECK (pm.showUser().isNotEmpty());
    int slot = -1;
    CHECK (pm.storeInUser (slot, "X").isNotEmpty());
    CHECK (pm.userBankState() == UserBankState::Unreadable); // the refused save at least must tell the editor
}

// R45 and R37 (b): a link is refused before the store looks at the file behind it; the refusal itself must tell the editor.
TEST_CASE ("User bank review 1: a User file that became a link is unreadable from the refused store on", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 0, ub::programNamed (schema, "Zero", 0.2f));
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.userBankState() == UserBankState::Ready);
    const auto real = rig.temp / "real.vsbank";
    REQUIRE (file.copyFileTo (real));
    REQUIRE (file.deleteFile());
    if (! vs::tsupport::makeLink (file, vs::tsupport::fsPath (real)))
        WARN ("links cannot be made here");
    else
    {
        const auto bytes = readText (real);
        int slot = -1;
        CHECK ((GENERATE (true, false) ? pm.storeInUser (slot, "Mine") : pm.storeInBank (1, "Mine")).isNotEmpty());
        CHECK (pm.userBankState() == UserBankState::Unreadable);
        CHECK (pm.userBankError().contains ("is a link"));
        CHECK (pm.firstEmptySlot() == -1);
        CHECK (readText (real) == bytes);
    }
}

// R41 and section 6, "File gone while the plugin runs". The slot holds another program in memory, which the next write
// puts back: both must call it another version, or the editor can neither save nor ask.
TEST_CASE ("User bank review 2: with the file gone, checkSaveInPlace and the store agree", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = GENERATE (true, false) ? ub::userFile (rig) : ub::bankFileNamed (rig, "Live");
    ub::writeSlot (schema, file, 3, ub::programNamed (schema, "Three", 0.3f));
    REQUIRE (pm.loadBankFile (file) == juce::String());
    REQUIRE (pm.selectProgram (3));
    ub::turnKnob (rig, 0.5f);
    ub::writeSlot (schema, file, 3, ub::programNamed (schema, "Theirs", 0.9f));
    pm.refreshUserBank();
    REQUIRE (pm.programName (3) == "Theirs");
    REQUIRE (file.deleteFile());
    const auto answer = pm.checkSaveInPlace();
    const auto stored = pm.storeInBank (3, {}, pm.programEpoch(), StoreOver::OwnVersion);
    CHECK (stored == vs::presets::kSlotHoldsAnother);
    CHECK ((answer.answer == Answer::Writes) == stored.isEmpty());
}

// R14 and R41. The user is asked about "Old Pad"; a refresh (every 2 s with an editor open) takes in another program;
// "Replace" must not write over that one. StoreOver::Shown compares with what the question named, not with memory.
TEST_CASE ("User bank review 3: Replace does not overwrite a program that arrived after the question", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.3f));
    pm.refreshUserBank();
    const auto asked = pm.userSlotProgram (6); // the question: replace "Old Pad"?
    REQUIRE (asked.has_value());
    REQUIRE (asked->meta.name == "Old Pad");
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Night Bus", 0.9f));
    pm.refreshUserBank(); // the editor's timer
    CHECK (pm.replaceInUser (6, asked, "Mine") == vs::presets::kSlotHoldsAnother);
    CHECK (ub::bankIn (schema, file).programs[6].meta.name == "Night Bus");
}

TEST_CASE ("User bank review 3: storeInBank over the program shown refuses a stale or missing expectation", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const bool inUser = GENERATE (true, false);
    const auto file = inUser ? ub::userFile (rig) : ub::bankFileNamed (rig, "Live");
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.3f));
    REQUIRE (pm.loadBankFile (file) == juce::String());
    const auto store = [&] (int slot, const std::optional<vs::presets::Program>& shown)
    { return pm.storeInBank (slot, "Mine", pm.programEpoch(), StoreOver::Shown, shown); };
    const auto asked = pm.slotProgram (6);
    REQUIRE (asked.has_value());

    SECTION ("unchanged: replaced")
    {
        CHECK (store (6, asked) == juce::String());
        CHECK (ub::bankIn (schema, file).programs[6].meta.name == "Mine");
    }
    SECTION ("replaced by another sound under the same name, and taken in by a refresh")
    {
        ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.9f));
        const bool refreshed = GENERATE (true, false);
        if (refreshed)
            pm.refreshUserBank();
        const auto bytes = readText (file);
        CHECK (store (6, asked) == vs::presets::kSlotHoldsAnother);
        CHECK (store (6, asked) == vs::presets::kSlotHoldsAnother); // also now that memory was refreshed by the refusal
        CHECK (readText (file) == bytes);
        CHECK (store (6, pm.slotProgram (6)) == juce::String()); // a new question
    }
    SECTION ("the file has gone: the bank in memory decides")
    {
        ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Night Bus", 0.9f));
        pm.refreshUserBank();
        REQUIRE (file.deleteFile());
        CHECK (store (6, asked) == vs::presets::kSlotHoldsAnother);
        CHECK_FALSE (file.exists());
    }
    SECTION ("nothing was passed: only an empty slot is written")
    {
        CHECK (store (6, {}) == vs::presets::kSlotHoldsAnother);
        CHECK (ub::bankIn (schema, file).programs[6].meta.name == "Old Pad");
        CHECK (store (7, {}) == juce::String());
    }
    SECTION ("what checkSaveInPlace found can be passed on")
    {
        REQUIRE (pm.selectProgram (6));
        ub::turnKnob (rig, 0.5f);
        ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Night Bus", 0.9f));
        const auto answer = pm.checkSaveInPlace();
        REQUIRE (answer.answer == Answer::OtherVersion);
        REQUIRE (answer.heldProgram.has_value());
        CHECK (answer.heldProgram->meta.name == "Night Bus");
        CHECK (store (6, answer.heldProgram) == juce::String());
    }
}

// R43: a host's rename reads the file and checks the slot. Here the slot holds another instance's program by now: the
// host's new name, meant for "Old Pad", must not be put on it, and the host sees the real one.
TEST_CASE ("User bank review 4: a host's rename does not rename another instance's program", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.3f));
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.selectProgram (GENERATE (6, 0)));
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Night Bus", 0.9f));
    ub::onHostThread ([&] { rig.proc.changeProgramName (6, "Slow Pad"); });
    CHECK (ub::bankIn (schema, file).programs[6].meta.name == "Night Bus");
    CHECK (rig.proc.getProgramName (6) == "Night Bus");
}

// R44: a refresh compares the current program with its slot without holding a lock. When another program was chosen
// meanwhile, the result belongs to the one before and must not mark the new one changed. The comparison of two tables
// calls the instrument, which is where this test chooses the other program.
TEST_CASE ("User bank review 6: a program chosen while a refresh compares is not marked changed", "[presets][user-bank][review]")
{
    PresetRig rig; // its own manager stays idle: the one below, with tables, is under test
    std::function<void()> duringCompare;
    auto instrument = tableTestInstrument();
    instrument.canonicaliseTable = [&duringCompare, plain = instrument.canonicaliseTable] (const std::vector<std::string>& lines)
    {
        if (const auto f = std::exchange (duringCompare, {}))
            f();
        return plain (lines);
    };
    const auto schema = vs::presets::Schema::fromProcessor (rig.proc, { "lower.", "upper." },
                                                            { "master.volume", "master.limiter", "master.limiter.ceiling" }, instrument);
    REQUIRE (schema.isValid());
    PresetManager pm (rig.proc.getState(), schema, vs::presets::makeInitBank (schema), rig.presets().getGate(), { rig.temp.dir });
    const auto withTable = [&] (const juce::String& name, const std::string& line)
    {
        auto p = vs::presets::makeInitProgram (schema);
        p.meta.name = name;
        p.data = { { line }, {} };
        return p;
    };
    auto b = vs::presets::makeInitBank (schema);
    b.programs[4] = withTable ("Four", "ok four");
    b.programs[5] = withTable ("Five", "ok five");
    const auto file = pm.userBankFile();
    ub::writeBank (schema, file, b);
    REQUIRE (pm.showUser() == juce::String());
    REQUIRE (pm.selectProgram (4));
    REQUIRE_FALSE (pm.isModified());
    b.programs[4] = withTable ("Four", "ok replaced elsewhere");
    ub::writeBank (schema, file, b);

    SECTION ("nothing else happens: marked")
    {
        CHECK (pm.refreshUserBank());
        CHECK (pm.isModified());
    }
    SECTION ("another program is chosen during the comparison: not marked")
    {
        bool chosen = false;
        duringCompare = [&] { chosen = pm.selectProgram (5); };
        CHECK (pm.refreshUserBank());
        REQUIRE (chosen);
        CHECK (pm.linkedIndex() == 5);
        CHECK (pm.currentName() == "Five");
        CHECK_FALSE (pm.isModified());
    }
}
