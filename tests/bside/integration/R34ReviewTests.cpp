// Independent review of R34 (docs/ui/save-design.md; bug B-13) for the chip synth, whose programs carry patch tables:
// a program chosen by its number while a restore on another thread holds the writer lock gets the parameters, the
// tables and the name of one bank's slot. The tables are prepared under the writer lock since R34 (applyHeld).

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../../support/UserBank.h"
#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

namespace
{
struct R34TempDir
{
    juce::File dir;
    R34TempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_r34_test_" + juce::Uuid().toString())) {}
    ~R34TempDir() { dir.deleteRecursively(); }
};

struct R34Rig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    R34TempDir temp;

    R34Rig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};

bool r34WaitUntil (const std::function<bool()>& done)
{
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds (10);
    while (! done())
    {
        if (std::chrono::steady_clock::now() > limit)
            return false;
        std::this_thread::yield();
    }
    return true;
}

struct R34JoinOnExit
{
    std::thread& thread;
    std::function<void()> release;
    ~R34JoinOnExit()
    {
        if (release)
            release();
        if (thread.joinable())
            thread.join();
    }
};
} // namespace

TEST_CASE ("R34 review: a program chosen while a restore holds the writer lock gets one bank's tables (B-Side)", "[presets][save-rules][r34][b13-review]")
{
    const bool hostForm = GENERATE (false, true);
    INFO ((hostForm ? "a host's program change on the message thread" : "the user's choice"));
    R34Rig rig;
    auto& pm = rig.presets();
    const auto factory = bs::makeBSideFactoryBank (pm.getSchema());
    REQUIRE (pm.getSchema().numTones() >= 1);
    constexpr int kSlot = 5;
    // A factory program whose tables differ from those of slot kSlot: stored into kSlot of a user bank.
    int source = -1;
    for (int s = 0; s < pm.bankSize() && source < 0; ++s)
        if (s != kSlot && factory.programs[static_cast<size_t> (s)].data != factory.programs[static_cast<size_t> (kSlot)].data)
            source = s;
    REQUIRE (source >= 0);

    REQUIRE (pm.selectProgram (20));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);

    const auto file = (rig.temp.dir.getChildFile ("Banks")).getChildFile ("Mine.bsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Mine").isEmpty());
    REQUIRE (pm.selectProgram (source));
    REQUIRE (pm.storeInBank (kSlot, "Mine Five").isEmpty());
    REQUIRE (pm.selectProgram (3));
    REQUIRE (pm.programName (kSlot) == "Mine Five");

    std::atomic<bool> holding { false }, choosing { false }, hostTimedOut { false };
    std::thread host;
    R34JoinOnExit joiner { host, [&choosing] { choosing = true; } };
    host = std::thread ([&] {
        const juce::ScopedLock w (pm.writerLock());
        holding = true;
        if (! r34WaitUntil ([&choosing] { return choosing.load(); }))
            hostTimedOut = true;
        rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    });
    if (! r34WaitUntil ([&holding] { return holding.load(); }))
        FAIL ("the host thread did not take the writer lock within 10 s");
    choosing = true;
    if (hostForm)
        rig.proc.setCurrentProgram (kSlot);
    else
        REQUIRE (pm.selectProgram (kSlot));
    host.join();
    REQUIRE_FALSE (hostTimedOut.load());
    pm.pollRequests();

    CHECK (pm.isFactoryBank());
    CHECK (pm.linkedIndex() == kSlot);
    CHECK_FALSE (pm.isDetached());
    CHECK_FALSE (pm.isModified());
    CHECK (pm.currentName() == factory.programs[static_cast<size_t> (kSlot)].meta.name);
    const auto& data = factory.programs[static_cast<size_t> (kSlot)].data;
    for (int t = 0; t < pm.getSchema().numTones(); ++t)
    {
        INFO ("tone " << t);
        const auto expected = static_cast<size_t> (t) < data.size() ? data[static_cast<size_t> (t)] : std::vector<std::string>();
        CHECK (pm.currentTable (t) == expected);
        CHECK (pm.tableError (t).isEmpty());
    }
    const auto captured = pm.captureProgram();
    const auto& values = factory.programs[static_cast<size_t> (kSlot)].values;
    int differing = 0;
    for (size_t i = 0; i < values.size(); ++i)
        if (! pm.getSchema().isExcluded (static_cast<int> (i)) && std::abs (captured.values[i] - values[i]) > 1.0e-4f * (1.0f + std::abs (values[i])))
            ++differing;
    CHECK (differing == 0);
}
