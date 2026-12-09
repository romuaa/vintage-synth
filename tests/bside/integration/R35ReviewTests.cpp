// Independent review of R35 (bug B-12) for the chip synth: a table edit as the nested partial action (it does not stop the
// apply, whose own tables then replace it), a session restored from inside an apply (its tables, the apply's never
// committed), and a tone apply stopped by a nested program (the tone's table is not committed). One thread.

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
struct R35ReviewTempDir
{
    juce::File dir;
    R35ReviewTempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_r35_review_" + juce::Uuid().toString())) {}
    ~R35ReviewTempDir() { dir.deleteRecursively(); }
};

struct R35ReviewRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    R35ReviewTempDir temp;

    R35ReviewRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};

/** Runs `during` once, from the `at`-th parameter report the host gets after it is set. */
struct R35ReviewNth final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    int count = 0;
    int at = 1;
    std::function<void()> during;
    explicit R35ReviewNth (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~R35ReviewNth() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override
    {
        ++count;
        if (during && count == at)
            std::exchange (during, nullptr)();
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};

std::vector<std::string> reviewTableOf (const vs::presets::Program& p, int tone)
{
    return static_cast<size_t> (tone) < p.data.size() ? p.data[static_cast<size_t> (tone)] : std::vector<std::string>();
}

/** Three factory programs whose tables differ in both tones from each other, and that have a table in tone 0. */
std::vector<int> reviewPick (const vs::presets::Bank& factory, int bankSize)
{
    std::vector<int> picked;
    for (int s = 0; s < bankSize && picked.size() < 3; ++s)
    {
        const auto& p = factory.programs[static_cast<size_t> (s)];
        bool ok = ! reviewTableOf (p, 0).empty();
        for (const int q : picked)
            for (int t = 0; t < 2; ++t)
                ok = ok && reviewTableOf (p, t) != reviewTableOf (factory.programs[static_cast<size_t> (q)], t);
        if (ok)
            picked.push_back (s);
    }
    return picked;
}

void reviewCheckProgram (vs::presets::PresetManager& pm, const vs::presets::Program& want)
{
    for (int t = 0; t < pm.getSchema().numTones(); ++t)
    {
        INFO ("tone " << t);
        CHECK (pm.currentTable (t) == reviewTableOf (want, t));
    }
    const auto captured = pm.captureProgram();
    int differing = 0;
    for (size_t i = 0; i < want.values.size(); ++i)
        if (! pm.getSchema().isExcluded (static_cast<int> (i)) && std::abs (captured.values[i] - want.values[i]) > 1.0e-4f * (1.0f + std::abs (want.values[i])))
            ++differing;
    CHECK (differing == 0);
    CHECK (pm.getGate().holdDepth() == 0);
}
} // namespace

TEST_CASE ("R35 review: a table edit from inside an apply's report is replaced by the apply's own table (B-Side)", "[presets][save-rules][r35]")
{
    R35ReviewRig rig;
    auto& pm = rig.presets();
    const auto factory = bs::makeBSideFactoryBank (pm.getSchema());
    const auto picked = reviewPick (factory, pm.bankSize());
    REQUIRE (picked.size() == 3);
    const int start = picked[0], outer = picked[1], other = picked[2];
    REQUIRE (pm.selectProgram (start));
    const auto generation0 = pm.tableGeneration (0);
    R35ReviewNth probe (rig.proc);
    probe.at = 2;
    juce::String setTableResult = "not run";
    probe.during = [&pm, &setTableResult, &factory, other] { setTableResult = pm.setTable (0, reviewTableOf (factory.programs[static_cast<size_t> (other)], 0)); };
    CHECK (pm.selectProgram (outer));
    REQUIRE (probe.during == nullptr);
    CHECK (setTableResult.isEmpty());
    CHECK (pm.linkedIndex() == outer);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == factory.programs[static_cast<size_t> (outer)].meta.name);
    reviewCheckProgram (pm, factory.programs[static_cast<size_t> (outer)]);
    CHECK (pm.tableGeneration (0) == generation0 + 2u); // the edit's commit, then the apply's
}

TEST_CASE ("R35 review: a session restored from inside an apply's report keeps its tables (B-Side)", "[presets][save-rules][r35]")
{
    R35ReviewRig rig;
    auto& pm = rig.presets();
    const auto factory = bs::makeBSideFactoryBank (pm.getSchema());
    const auto picked = reviewPick (factory, pm.bankSize());
    REQUIRE (picked.size() == 3);
    const int start = picked[0], outer = picked[1], saved = picked[2];
    REQUIRE (pm.selectProgram (saved));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (start));
    std::vector<std::uint32_t> generations;
    for (int t = 0; t < pm.getSchema().numTones(); ++t)
        generations.push_back (pm.tableGeneration (t));
    R35ReviewNth probe (rig.proc);
    probe.at = 3;
    probe.during = [&rig, &session] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); };
    CHECK (pm.selectProgram (outer));
    REQUIRE (probe.during == nullptr);
    CHECK (pm.linkedIndex() == saved);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == factory.programs[static_cast<size_t> (saved)].meta.name);
    reviewCheckProgram (pm, factory.programs[static_cast<size_t> (saved)]);
    for (int t = 0; t < pm.getSchema().numTones(); ++t)
        CHECK (pm.tableGeneration (t) == generations[static_cast<size_t> (t)] + 1u); // the restore's commit only
}

TEST_CASE ("R35 review: a tone's apply stopped by a nested program commits no table of the tone (B-Side)", "[presets][save-rules][r35]")
{
    R35ReviewRig rig;
    auto& pm = rig.presets();
    const auto factory = bs::makeBSideFactoryBank (pm.getSchema());
    const auto picked = reviewPick (factory, pm.bankSize());
    REQUIRE (picked.size() == 3);
    const int start = picked[0], toneFrom = picked[1], nested = picked[2];
    REQUIRE (pm.selectProgram (start));
    R35ReviewNth probe (rig.proc);
    probe.at = 1;
    probe.during = [&rig, nested] { rig.proc.setCurrentProgram (nested); };
    REQUIRE (pm.applyToneFromSlot (toneFrom, 0, 0).isEmpty());
    REQUIRE (probe.during == nullptr);
    CHECK (pm.linkedIndex() == nested);
    CHECK_FALSE (pm.isModified());
    reviewCheckProgram (pm, factory.programs[static_cast<size_t> (nested)]);
}
