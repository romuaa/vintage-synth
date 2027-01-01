// The User bank (docs/ui/user-bank-design.md). The scripts are in tests/support/UserBankScript.h and run for B-Side
// too (tests/bside/integration/UserBankTests.cpp); what needs a table is at the end.
#include "PresetTestHelpers.h"

#include "../support/UserBankScript.h"
#include "vintage/presets/VintagePresets.h"

#include <catch2/catch_test_macros.hpp>

using namespace vs::ptest;
namespace ub = vs::tsupport::userbank;

TEST_CASE ("R38: User always exists; only a save creates its file", "[presets][user-bank][r38]")
{
    ub::userAlwaysExists<PresetRig>();
}

TEST_CASE ("R18: a free name in User", "[presets][user-bank][r18]")
{
    ub::freeNames<PresetRig>();
}

TEST_CASE ("R39: what an empty slot is, and next and previous skip it", "[presets][user-bank][r39]")
{
    ub::emptySlots<PresetRig>();
}

TEST_CASE ("R41: Save may overwrite an empty slot or this program's own version only", "[presets][user-bank][r41]")
{
    ub::versionsOfASlot<PresetRig>();
}

TEST_CASE ("R43: two instances on one folder keep each other's programs", "[presets][user-bank][r43]")
{
    ub::twoInstances<PresetRig>();
}

TEST_CASE ("R44: a refresh shows another instance's stores and leaves the program alone", "[presets][user-bank][r44]")
{
    ub::refreshing<PresetRig>();
}

TEST_CASE ("R45: a User bank that cannot be read is never written", "[presets][user-bank][r45]")
{
    ub::unreadable<PresetRig>();
}

TEST_CASE ("R47: program numbers address the bank of the current program", "[presets][user-bank][r47]")
{
    PresetRig rig;
    ub::programNumbers<PresetRig> (vs::makeVintageFactoryBank (rig.schema()));
}

TEST_CASE ("R22 and R28: a song with a User program, in each state of the bank", "[presets][user-bank][r22]")
{
    ub::sessions<PresetRig>();
}

TEST_CASE ("R39: a blank program with a table is not an empty slot", "[presets][user-bank][r39]")
{
    const auto schema = smallSchema (tableTestInstrument());
    auto p = vs::presets::makeInitProgram (schema);
    CHECK (vs::presets::isEmptyProgram (schema, p));
    p.data.assign (2, {});
    CHECK (vs::presets::isEmptyProgram (schema, p)); // two parts without a table
    p.data[1] = { "ok" };
    CHECK_FALSE (vs::presets::isEmptyProgram (schema, p));
}
