// The preset manager's rules of docs/architecture.md 6b.6 under sequences of actions drawn from fixed seeds
// (tests/support/ManagerSequence.h), B-Side. The Vintage Synth runs the same script
// (tests/preset_unit/PresetManagerSequenceTests.cpp).

#include <catch2/catch_test_macros.hpp>

#include "../../support/ManagerSequence.h"
#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"

namespace
{
struct SequenceTempDir
{
    juce::File dir;
    SequenceTempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_sequence_test_" + juce::Uuid().toString())) {}
    ~SequenceTempDir() { dir.deleteRecursively(); }
};

struct SequenceRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    SequenceTempDir temp;

    SequenceRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0); // nothing runs on another thread unless a test starts it
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};
} // namespace

TEST_CASE ("Manager sequences: R1, R2, R10 and the host's program hold after every action (B-Side)", "[presets][save-rules]")
{
    SequenceRig probe;
    const auto factory = bs::makeBSideFactoryBank (probe.presets().getSchema());
    vs::tsupport::runManagerSequence<SequenceRig> (101, 150, factory);
}

TEST_CASE ("Manager sequences, long: R1, R2, R10 and the host's program hold after every action (B-Side)", "[presets][save-rules][slow]")
{
    SequenceRig probe;
    const auto factory = bs::makeBSideFactoryBank (probe.presets().getSchema());
    for (unsigned seed = 101; seed <= 108; ++seed)
        vs::tsupport::runManagerSequence<SequenceRig> (seed, 250, factory);
}
