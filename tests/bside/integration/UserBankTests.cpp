// The User bank of the chip synth (docs/ui/user-bank-design.md): the scripts of tests/support/UserBankScript.h, which
// the Vintage Synth tests run as well.
#include <catch2/catch_test_macros.hpp>

#include "../../support/UserBankScript.h"
#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"

namespace ub = vs::tsupport::userbank;

namespace
{
struct UserBankTempDir
{
    juce::File dir;
    UserBankTempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_userbank_test_" + juce::Uuid().toString())) {}
    ~UserBankTempDir() { dir.deleteRecursively(); }
};

struct UserBankRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    UserBankTempDir temp;

    UserBankRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0); // nothing runs on another thread unless a test starts it
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};
} // namespace

TEST_CASE ("R38: User always exists; only a save creates its file (B-Side)", "[presets][user-bank][r38]")
{
    ub::userAlwaysExists<UserBankRig>();
}

TEST_CASE ("R18: a free name in User (B-Side)", "[presets][user-bank][r18]")
{
    ub::freeNames<UserBankRig>();
}

TEST_CASE ("R39: what an empty slot is, and next and previous skip it (B-Side)", "[presets][user-bank][r39]")
{
    ub::emptySlots<UserBankRig>();
}

TEST_CASE ("R41: Save may overwrite an empty slot or this program's own version only (B-Side)", "[presets][user-bank][r41]")
{
    ub::versionsOfASlot<UserBankRig>();
}

TEST_CASE ("R43: two instances on one folder keep each other's programs (B-Side)", "[presets][user-bank][r43]")
{
    ub::twoInstances<UserBankRig>();
}

TEST_CASE ("R44: a refresh shows another instance's stores and leaves the program alone (B-Side)", "[presets][user-bank][r44]")
{
    ub::refreshing<UserBankRig>();
}

TEST_CASE ("R45: a User bank that cannot be read is never written (B-Side)", "[presets][user-bank][r45]")
{
    ub::unreadable<UserBankRig>();
}

TEST_CASE ("R47: program numbers address the bank of the current program (B-Side)", "[presets][user-bank][r47]")
{
    UserBankRig rig;
    ub::programNumbers<UserBankRig> (bs::makeBSideFactoryBank (rig.presets().getSchema()));
}

TEST_CASE ("R22 and R28: a song with a User program, in each state of the bank (B-Side)", "[presets][user-bank][r22]")
{
    ub::sessions<UserBankRig>();
}
