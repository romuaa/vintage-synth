// Independent review of the User bank in the manager for the chip synth: what only an instrument with tables has
// (docs/ui/user-bank-design.md R39 and R41; tables compare in canonical form, docs/ui/save-design.md R36).
#include <catch2/catch_test_macros.hpp>

#include "../../support/UserBankScript.h"
#include "bside/PluginProcessor.h"

namespace ub = vs::tsupport::userbank;
using vs::presets::PresetManager;
using vs::presets::StoreOver;
using Answer = PresetManager::SaveInPlace::Answer;

namespace
{
struct ReviewTempDir
{
    juce::File dir;
    ReviewTempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_userbank_review_" + juce::Uuid().toString())) {}
    ~ReviewTempDir() { dir.deleteRecursively(); }
};

struct ReviewRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    ReviewTempDir temp;

    ReviewRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
    }
    PresetManager& presets() { return proc.getPresets(); }
};

const std::vector<std::string> kTable { "bside-table 1", "[filter]", "    res 12" };
const std::vector<std::string> kSameTable { "bside-table 1", "[filter]", "  res   12" };
const std::vector<std::string> kOtherTable { "bside-table 1", "[filter]", "    res 11" };
} // namespace

TEST_CASE ("User bank review: a table alone fills a slot, and is part of the version (B-Side)", "[presets][user-bank][review]")
{
    ReviewRig rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    const auto file = ub::userFile (rig);
    pm.initialise();
    REQUIRE (pm.setTable (1, kTable) == juce::String());
    int slot = -1;
    REQUIRE (pm.storeInUser (slot) == juce::String()); // "Init", every parameter at its default, one table
    REQUIRE (slot == 0);
    CHECK_FALSE (pm.isUserSlotEmpty (0));
    CHECK (pm.firstEmptySlot() == 1);
    CHECK (pm.checkSaveInPlace().answer == Answer::Writes);

    auto stored = ub::bankIn (schema, file).programs[0];
    SECTION ("the same table in another layout is the same version")
    {
        stored.data[1] = kSameTable;
        ub::writeSlot (schema, file, 0, stored);
        CHECK (pm.checkSaveInPlace().answer == Answer::Writes);
        CHECK_FALSE (pm.isModified());
    }
    SECTION ("another table is another version, and the unchanged program is marked changed")
    {
        stored.data[1] = kOtherTable;
        ub::writeSlot (schema, file, 0, stored);
        CHECK (pm.checkSaveInPlace().answer == Answer::OtherVersion);
        CHECK (pm.isModified());
        CHECK (pm.storeInBank (0, {}, pm.programEpoch(), StoreOver::OwnVersion) == vs::presets::kSlotHoldsAnother);
        CHECK (ub::bankIn (schema, file).programs[0].data[1] == kOtherTable);
    }
    SECTION ("the table on the other part is another version")
    {
        std::swap (stored.data[0], stored.data[1]);
        ub::writeSlot (schema, file, 0, stored);
        CHECK (pm.checkSaveInPlace().answer == Answer::OtherVersion);
    }
}
