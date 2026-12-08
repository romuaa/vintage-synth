// The preset manager's rules of docs/architecture.md 6b.6 under sequences of actions drawn from fixed seeds
// (tests/support/ManagerSequence.h), Vintage Synth. The B-Side runs the same script
// (tests/bside/integration/ManagerSequenceTests.cpp).

#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"
#include "../support/ManagerSequence.h"
#include "vintage/presets/VintagePresets.h"

TEST_CASE ("Manager sequences: R1, R2, R10 and the host's program hold after every action (Vintage Synth)", "[presets][save-rules]")
{
    vs::ptest::PresetRig probe;
    const auto factory = vs::makeVintageFactoryBank (probe.schema());
    for (unsigned seed = 1; seed <= 2; ++seed)
        vs::tsupport::runManagerSequence<vs::ptest::PresetRig> (seed, 120, factory);
}

TEST_CASE ("Manager sequences, long: R1, R2, R10 and the host's program hold after every action (Vintage Synth)", "[presets][save-rules][slow]")
{
    vs::ptest::PresetRig probe;
    const auto factory = vs::makeVintageFactoryBank (probe.schema());
    for (unsigned seed = 1; seed <= 12; ++seed)
        vs::tsupport::runManagerSequence<vs::ptest::PresetRig> (seed, 300, factory);
}
