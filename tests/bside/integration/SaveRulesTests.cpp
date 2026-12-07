// R1 of docs/architecture.md 6b.6 for the chip synth: every action in the factory bank leaves the 64
// factory programs as they were. The script is shared with the Vintage Synth test
// (tests/support/FactoryBankScript.h; the other rules live in tests/preset_unit/PresetSaveRulesTests.cpp
// and run on the shared manager).

#include <catch2/catch_test_macros.hpp>

#include "../../support/FactoryBankScript.h"
#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"

namespace
{
struct SaveRulesTempDir
{
    juce::File dir;
    SaveRulesTempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_saverules_test_" + juce::Uuid().toString())) {}
    ~SaveRulesTempDir() { dir.deleteRecursively(); }
};

struct SaveRulesRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    SaveRulesTempDir temp;

    SaveRulesRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0); // nothing runs on another thread unless a test starts it
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};
} // namespace

TEST_CASE ("R1: every action in the factory bank leaves the 64 factory programs as they were (B-Side)", "[presets][save-rules]")
{
    SaveRulesRig rig;
    vs::tsupport::runFactoryBankScript (rig, bs::makeBSideFactoryBank (rig.presets().getSchema()));
}
