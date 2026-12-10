// Independent review of R36 (docs/ui/save-design.md; bug B-5) for the chip synth, whose programs carry patch tables.
// Real plugin path: getStateInformation, a FRESH prepared processor restoring it on a host thread, one audio block,
// then the message-thread poll that reads the bank. The main risk is a false mark on an untouched song.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bside/PluginProcessor.h"
#include "common/presets/PresetFiles.h"
#include "common/presets/PresetFormat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace vs::presets;

namespace
{
struct R36rTempDir
{
    juce::File dir;
    R36rTempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_r36_review_" + juce::Uuid().toString())) {}
    ~R36rTempDir() { dir.deleteRecursively(); }
};

struct R36rRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    double rate;

    R36rRig (const juce::File& root, double sampleRate) : rate (sampleRate)
    {
        presets().setLocations ({ root });
        presets().getGate().setTimeouts (0, 0);
        proc.setNonRealtime (false);
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
    }
    PresetManager& presets() { return proc.getPresets(); }
    const Schema& schema() { return proc.getPresets().getSchema(); }

    void block()
    {
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        buffer.clear();
        proc.processBlock (buffer, midi);
    }

    juce::MemoryBlock state()
    {
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        return mb;
    }

    /** As a host opens a song: restored on the host's thread, one audio block, then the plugin's poll. */
    void open (const juce::MemoryBlock& s)
    {
        std::thread host ([this, &s] { proc.setStateInformation (s.getData(), static_cast<int> (s.getSize())); });
        host.join();
        REQUIRE (presets().bankStatus() == BankStatus::Pending);
        block();
        presets().pollRequests();
        REQUIRE (presets().bankStatus() == BankStatus::User);
    }
};

double r36rBound (const ParamSpec& s) { return std::ldexp (1.0, -16) * std::max (std::abs (static_cast<double> (s.lo)), std::abs (static_cast<double> (s.hi))); }

double r36rUlpOfRange (const ParamSpec& s)
{
    const float m = std::max (std::abs (s.lo), std::abs (s.hi));
    return static_cast<double> (std::nextafter (m, std::numeric_limits<float>::infinity())) - static_cast<double> (m);
}

/** Every slot of the bank shown in `origin`, chosen and reopened in `trips` fresh processors in a row. Returns how many
    of the slots chosen carried at least one table. */
int r36rEverySlot (R36rRig& origin, const juce::File& root, int trips)
{
    auto& pm = origin.presets();
    int withTables = 0;
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        INFO ("slot " << slot << " at " << origin.rate << " Hz");
        REQUIRE (pm.selectProgram (slot));
        REQUIRE_FALSE (pm.isModified());
        if (! pm.currentTable (0).empty() || ! pm.currentTable (1).empty())
            ++withTables;
        auto s = origin.state();
        for (int trip = 1; trip <= trips; ++trip)
        {
            INFO ("round trip " << trip);
            R36rRig fresh (root, origin.rate);
            fresh.open (s);
            CHECK (fresh.presets().tableError (0).isEmpty());
            CHECK (fresh.presets().tableError (1).isEmpty());
            CHECK_FALSE (fresh.presets().isModified());
            CHECK_FALSE (fresh.presets().isDetached());
            CHECK (fresh.presets().linkedIndex() == slot);
            s = fresh.state();
        }
    }
    return withTables;
}
} // namespace

TEST_CASE ("R36 review: the bound per parameter of the B-Side schema", "[presets][save-rules][r36]")
{
    R36rTempDir temp;
    R36rRig rig (temp.dir, 48000.0);
    const auto& schema = rig.schema();
    int checked = 0;
    for (int i = 0; i < schema.numParams(); ++i)
    {
        if (schema.isExcluded (i))
            continue;
        const auto& s = schema.spec (i);
        INFO (s.id << " " << s.lo << " ... " << s.hi);
        const double bound = r36rBound (s);
        CHECK (bound >= 32.0 * 2.0 * r36rUlpOfRange (s));
        if (s.discrete)
            CHECK (bound < 0.5);
        else
            CHECK (bound <= std::ldexp (static_cast<double> (s.hi) - static_cast<double> (s.lo), -14));
        ++checked;
    }
    CHECK (checked > 50);
}

TEST_CASE ("R36 review: print the tightest bounds (B-Side)", "[.][r36-review-print]")
{
    R36rTempDir temp;
    R36rRig rig (temp.dir, 48000.0);
    const auto& schema = rig.schema();
    double minUlps = 1e300, maxStep = 0.0, maxTravel = 0.0;
    juce::String minUlpsId, maxStepId, maxTravelId;
    for (int i = 0; i < schema.numParams(); ++i)
    {
        if (schema.isExcluded (i))
            continue;
        const auto& s = schema.spec (i);
        const double bound = r36rBound (s);
        const double ulps = bound / r36rUlpOfRange (s);
        if (ulps < minUlps)
            std::tie (minUlps, minUlpsId) = std::make_pair (ulps, s.id);
        if (s.discrete && bound > maxStep)
            std::tie (maxStep, maxStepId) = std::make_pair (bound, s.id);
        const double travel = bound / (static_cast<double> (s.hi) - static_cast<double> (s.lo));
        if (! s.discrete && travel > maxTravel)
            std::tie (maxTravel, maxTravelId) = std::make_pair (travel, s.id);
        std::printf ("  %-32s %12g ... %-12g %s bound %g\n", s.id.toRawUTF8(), static_cast<double> (s.lo), static_cast<double> (s.hi),
                     s.discrete ? "stepped   " : "continuous", bound);
    }
    std::printf ("B-Side: fewest ulp(M) in the bound %g (%s); largest bound of a stepped parameter %g of a step (%s); "
                 "largest bound of a continuous one %g of its travel (%s)\n",
                 minUlps, minUlpsId.toRawUTF8(), maxStep, maxStepId.toRawUTF8(), maxTravel, maxTravelId.toRawUTF8());
    SUCCEED();
}

// Every factory program (most carry tables), in a user bank the plugin itself saved and loaded from its file, reopened in
// fresh processors: three round trips at 48 kHz, one at 44.1 and 96 kHz.
TEST_CASE ("R36 review: every B-Side factory program in a bank saved by the plugin reopens unchanged in fresh processors", "[presets][save-rules][r36][slow]")
{
    const double rate = GENERATE (44100.0, 48000.0, 96000.0);
    R36rTempDir temp;
    R36rRig origin (temp.dir, rate);
    auto& pm = origin.presets();
    REQUIRE (pm.getLocations().banks().createDirectory());
    const auto f = pm.getLocations().banks().getChildFile ("Factory Copy.bsbank");
    REQUIRE (pm.saveBankCopy (f, "Factory Copy").isEmpty());
    REQUIRE (pm.loadBankFile (f).isEmpty());
    REQUIRE (pm.bankStatus() == BankStatus::User);
    const int withTables = r36rEverySlot (origin, temp.dir, rate > 47000.0 && rate < 49000.0 ? 3 : 1);
    CHECK (withTables > 10);
}

// The 0.10.0 bank files (with tables) as a user has them, every slot; and s5 in fresh processors twice.
TEST_CASE ("R36 review: the 0.10.0 bank files, every slot, and session s5 in fresh processors (B-Side)", "[presets][save-rules][r36][slow]")
{
    const auto dir = juce::File (BS_FIXTURE_DIR).getChildFile ("release-0.10.0").getChildFile ("bside");
    R36rTempDir temp;
    R36rRig origin (temp.dir, 48000.0);
    auto& pm = origin.presets();
    const auto banks = pm.getLocations().banks();
    REQUIRE (banks.createDirectory());
    for (const auto* name : { "factory_bank_copy.bsbank", "user_bank.bsbank" })
        REQUIRE (dir.getChildFile (name).copyFileTo (banks.getChildFile (name)));

    SECTION ("every slot of factory_bank_copy")
    {
        REQUIRE (pm.loadBankFile (banks.getChildFile ("factory_bank_copy.bsbank")).isEmpty());
        CHECK (r36rEverySlot (origin, temp.dir, 1) > 10);
    }
    SECTION ("every slot of user_bank")
    {
        REQUIRE (pm.loadBankFile (banks.getChildFile ("user_bank.bsbank")).isEmpty());
        r36rEverySlot (origin, temp.dir, 1);
    }
    SECTION ("session s5, twice reopened")
    {
        juce::MemoryBlock blob;
        REQUIRE (dir.getChildFile ("session_s5_user_bank.state").loadFileAsData (blob));
        R36rRig first (temp.dir, 44100.0);
        first.open (blob);
        CHECK_FALSE (first.presets().isModified());
        CHECK (first.presets().linkedIndex() == 10);
        const auto again = first.state();
        R36rRig second (temp.dir, 96000.0);
        second.open (again);
        CHECK_FALSE (second.presets().isModified());
        CHECK (second.presets().linkedIndex() == 10);
    }
}

// T-23 on another system, for the chip synth: the slot's values 16 ulp of the range's larger end away from the values a
// fresh processor restores (tick.free_hz included, whose conversion uses the maths library), its tables kept: no mark.
// A table changed by one value in the same slot: the mark.
TEST_CASE ("R36 review: B-Side values 16 ulp of the range apart give no mark; one table value changed gives the mark", "[presets][save-rules][r36]")
{
    R36rTempDir temp;
    R36rRig origin (temp.dir, 48000.0);
    auto& pm = origin.presets();
    const auto& schema = origin.schema();
    REQUIRE (pm.getLocations().banks().createDirectory());
    const auto f = pm.getLocations().banks().getChildFile ("Shift.bsbank");
    REQUIRE (pm.saveBankCopy (f, "Shift").isEmpty());
    REQUIRE (pm.loadBankFile (f).isEmpty());
    int slot = -1;
    for (int s = 0; s < pm.bankSize() && slot < 0; ++s)
    {
        REQUIRE (pm.selectProgram (s));
        if (! pm.currentTable (0).empty())
            slot = s;
    }
    REQUIRE (slot >= 0);
    const auto session = origin.state();

    R36rRig probe (temp.dir, 48000.0);
    probe.open (session);
    REQUIRE_FALSE (probe.presets().isModified());
    std::vector<float> restored;
    for (int i = 0; i < schema.numParams(); ++i)
        restored.push_back (probe.proc.getState().getRawParameterValue (schema.spec (i).id)->load());

    std::string data;
    REQUIRE (readPresetFile (f, schema.instrument().fileCap(), true, data).isEmpty());
    auto parsed = parseBank (schema, data);
    REQUIRE (parsed.ok);
    auto& program = parsed.value.programs[static_cast<size_t> (slot)];
    bool changeTable = false;
    SECTION ("values apart, tables kept: no mark")
    {
        int moved = 0;
        for (int i = 0; i < schema.numParams(); ++i)
        {
            const auto& s = schema.spec (i);
            if (s.discrete || schema.isExcluded (i))
                continue;
            const double gap = 16.0 * r36rUlpOfRange (s);
            const double r = static_cast<double> (restored[static_cast<size_t> (i)]);
            program.values[static_cast<size_t> (i)] = static_cast<float> (r + gap <= static_cast<double> (s.hi) ? r + gap : r - gap);
            ++moved;
        }
        REQUIRE (moved > 5);
    }
    SECTION ("one table line changed: the mark")
    {
        changeTable = true;
        auto& lines = program.data[0];
        bool done = false;
        // The last line that holds a digit: one digit changed (0 <-> 1) keeps it a table that checks out in most cases.
        for (auto it = lines.rbegin(); it != lines.rend() && ! done; ++it)
            for (auto& c : *it)
                if (c >= '0' && c <= '8' && ! done)
                {
                    c = static_cast<char> (c + 1);
                    done = true;
                }
        REQUIRE (done);
        REQUIRE (validateTableLines (schema.instrument(), lines).isEmpty());
    }
    const auto text = toJson (schema, parsed.value);
    REQUIRE (f.replaceWithData (text.data(), text.size()));

    R36rRig fresh (temp.dir, 48000.0);
    fresh.open (session);
    CHECK (fresh.presets().isModified() == changeTable);
    CHECK (fresh.presets().linkedIndex() == slot);
}
