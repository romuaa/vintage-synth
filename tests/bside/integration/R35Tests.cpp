// R35 (docs/ui/save-design.md; bug B-12) for the chip synth, whose programs carry patch tables: a program chosen from
// inside a parameter notification of another program's apply wins, and the apply it is nested in commits none of its
// tables. One thread: a listener on the processor makes the nested choice.

#include <catch2/catch_test_macros.hpp>

#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace
{
struct R35TempDir
{
    juce::File dir;
    R35TempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_r35_test_" + juce::Uuid().toString())) {}
    ~R35TempDir() { dir.deleteRecursively(); }
};

struct R35Rig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    R35TempDir temp;

    R35Rig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};

/** Runs `during` once, from the first parameter notification after it is set. */
struct R35FirstWrite final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    std::function<void()> during;
    explicit R35FirstWrite (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~R35FirstWrite() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override
    {
        if (during)
            std::exchange (during, nullptr)();
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};

std::vector<std::string> tableOf (const vs::presets::Program& p, int tone)
{
    return static_cast<size_t> (tone) < p.data.size() ? p.data[static_cast<size_t> (tone)] : std::vector<std::string>();
}
} // namespace

TEST_CASE ("R35: a program chosen from inside an apply's notification gets its own tables and the outer program's are not committed (B-Side)",
           "[presets][save-rules][r35]")
{
    R35Rig rig;
    auto& pm = rig.presets();
    const auto factory = bs::makeBSideFactoryBank (pm.getSchema());
    REQUIRE (pm.getSchema().numTones() >= 1);
    // Three factory programs whose first tables differ from each other: the start, the outer and the nested program.
    std::vector<int> picked;
    for (int s = 0; s < pm.bankSize() && picked.size() < 3; ++s)
    {
        bool distinct = true;
        for (const int q : picked)
            distinct = distinct && tableOf (factory.programs[static_cast<size_t> (s)], 0) != tableOf (factory.programs[static_cast<size_t> (q)], 0);
        if (distinct)
            picked.push_back (s);
    }
    REQUIRE (picked.size() == 3);
    const int start = picked[0], outer = picked[1], nested = picked[2];
    INFO ("start " << start << ", outer " << outer << ", nested " << nested);

    REQUIRE (pm.selectProgram (start));
    std::vector<std::uint32_t> generations;
    for (int t = 0; t < pm.getSchema().numTones(); ++t)
        generations.push_back (pm.tableGeneration (t));

    R35FirstWrite probe (rig.proc);
    probe.during = [&rig, nested] { rig.proc.setCurrentProgram (nested); };
    CHECK (pm.selectProgram (outer));
    REQUIRE (probe.during == nullptr);

    const auto& want = factory.programs[static_cast<size_t> (nested)];
    CHECK (pm.linkedIndex() == nested);
    CHECK_FALSE (pm.isDetached());
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == want.meta.name);
    CHECK (pm.getGate().holdDepth() == 0);
    for (int t = 0; t < pm.getSchema().numTones(); ++t)
    {
        INFO ("tone " << t);
        CHECK (pm.currentTable (t) == tableOf (want, t));
        CHECK (pm.tableError (t).isEmpty());
        CHECK (pm.tableGeneration (t) == generations[static_cast<size_t> (t)] + 1u); // the nested apply's commit only
    }
    const auto captured = pm.captureProgram();
    int differing = 0;
    for (size_t i = 0; i < want.values.size(); ++i)
        if (! pm.getSchema().isExcluded (static_cast<int> (i)) && std::abs (captured.values[i] - want.values[i]) > 1.0e-4f * (1.0f + std::abs (want.values[i])))
            ++differing;
    CHECK (differing == 0);
}
