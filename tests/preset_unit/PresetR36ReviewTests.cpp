// Independent review of R36 (docs/ui/save-design.md; bug B-5), Vintage. The main risk of R36 is a false mark: every
// session reopened in a user bank is compared with its slot, so an untouched song that came back marked would be seen by
// every user. These tests take the real plugin path: a processor's getStateInformation, a FRESH processor (prepared, at
// its own sample rate) restoring it on a host thread, one audio block, then the message-thread poll that reads the bank.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PresetTestHelpers.h"
#include "common/presets/PresetFiles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
double r36rBound (const ParamSpec& s) { return std::ldexp (1.0, -16) * std::max (std::abs (static_cast<double> (s.lo)), std::abs (static_cast<double> (s.hi))); }

double r36rUlpOfRange (const ParamSpec& s)
{
    const float m = std::max (std::abs (s.lo), std::abs (s.hi));
    return static_cast<double> (std::nextafter (m, std::numeric_limits<float>::infinity())) - static_cast<double> (m);
}

juce::MemoryBlock r36rState (PresetRig& rig)
{
    juce::MemoryBlock mb;
    rig.proc.getStateInformation (mb);
    return mb;
}

/** A fresh, prepared processor whose preset folders are `root`. */
std::unique_ptr<PresetRig> r36rFresh (double rate, const juce::File& root)
{
    auto r = std::make_unique<PresetRig> (rate);
    r->presets().setLocations ({ root });
    r->prepare();
    return r;
}

/** As a host opens a song: the state restored on the host's thread, one audio block, then the plugin's poll. */
void r36rOpen (PresetRig& rig, const juce::MemoryBlock& state)
{
    std::thread host ([&rig, &state] { rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize())); });
    host.join();
    REQUIRE (rig.presets().bankStatus() == BankStatus::Pending);
    rig.render (rig.maxBlock, {}, rig.maxBlock);
    rig.presets().pollRequests();
    REQUIRE (rig.presets().bankStatus() == BankStatus::User);
}

/** Selects every slot of the bank shown in `origin` and reopens its session in `trips` fresh processors in a row (each
    saves the state the next one opens). Every reopen must be unchanged and linked to the slot. */
void r36rEverySlotReopensUnchanged (PresetRig& origin, double rate, int trips)
{
    auto& pm = origin.presets();
    const auto root = pm.getLocations().root;
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        INFO ("slot " << slot << " at " << rate << " Hz");
        REQUIRE (pm.selectProgram (slot));
        REQUIRE_FALSE (pm.isModified());
        auto state = r36rState (origin);
        for (int trip = 1; trip <= trips; ++trip)
        {
            INFO ("round trip " << trip);
            auto fresh = r36rFresh (rate, root);
            r36rOpen (*fresh, state);
            CHECK_FALSE (fresh->presets().isModified());
            CHECK_FALSE (fresh->presets().isDetached());
            CHECK (fresh->presets().linkedIndex() == slot);
            state = r36rState (*fresh);
        }
    }
}

juce::File r36rBanks (PresetRig& rig) { return rig.presets().getLocations().banks(); }
} // namespace

// Every parameter a program stores, computed from the schema: the bound is at least 32 times the largest last-digit gap
// found between systems (T-23: 2 ulp of the range's larger end), below half a step of every stepped parameter, and at
// most 2^-14 of the travel of every continuous one (an edit a user can make with a control is never hidden).
TEST_CASE ("R36 review: the bound per parameter of the Vintage schema", "[presets][save-rules][r36]")
{
    PresetRig rig;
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
    CHECK (checked > 100);
}

// Prints the tightest cases of the bound (run by name: it reports, it does not check).
TEST_CASE ("R36 review: print the tightest bounds (Vintage)", "[.][r36-review-print]")
{
    PresetRig rig;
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
    }
    std::printf ("Vintage: fewest ulp(M) in the bound %g (%s); largest bound of a stepped parameter %g of a step (%s); "
                 "largest bound of a continuous one %g of its travel (%s)\n",
                 minUlps, minUlpsId.toRawUTF8(), maxStep, maxStepId.toRawUTF8(), maxTravel, maxTravelId.toRawUTF8());
    SUCCEED();
}

// The main risk: an untouched song marked. Every factory program, in a user bank the plugin itself saved and then loaded
// from its file, reopened in three fresh processors in a row, at four sample rates.
TEST_CASE ("R36 review: every factory program in a bank saved by the plugin reopens unchanged in fresh processors", "[presets][save-rules][r36]")
{
    const double rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    PresetRig origin (rate);
    origin.prepare();
    auto& pm = origin.presets();
    const auto f = r36rBanks (origin).getChildFile ("Factory Copy.vsbank");
    REQUIRE (pm.saveBankCopy (f, "Factory Copy").isEmpty());
    REQUIRE (pm.loadBankFile (f).isEmpty());
    REQUIRE (pm.bankStatus() == BankStatus::User);
    r36rEverySlotReopensUnchanged (origin, rate, rate > 47000.0 && rate < 49000.0 ? 3 : 1);
}

// Every factory program stored by Save into a slot of the user's bank (the captured sound, written and read back from
// the file), then reopened fresh.
TEST_CASE ("R36 review: every factory program stored into a user bank by Save reopens unchanged", "[presets][save-rules][r36]")
{
    PresetRig origin;
    origin.prepare();
    auto& pm = origin.presets();
    // Each factory program as the user hears it (chosen in the factory bank).
    std::vector<std::vector<float>> heard;
    std::vector<juce::String> names;
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        REQUIRE (pm.selectProgram (slot));
        heard.push_back (origin.raw());
        names.push_back (pm.currentName());
    }
    const auto f = r36rBanks (origin).getChildFile ("Mine.vsbank");
    REQUIRE (pm.createBankFile (f, "Mine", 0).isEmpty());
    REQUIRE (pm.bankStatus() == BankStatus::User);
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        INFO ("slot " << slot);
        // Set through the host API, as the editor would, then stored by Save.
        origin.setAll (heard[static_cast<size_t> (slot)]);
        REQUIRE (pm.storeInBank (slot, names[static_cast<size_t> (slot)]).isEmpty());
        REQUIRE_FALSE (pm.isModified());
        REQUIRE (pm.linkedIndex() == slot);
        const auto state = r36rState (origin);
        auto fresh = r36rFresh (48000.0, pm.getLocations().root);
        r36rOpen (*fresh, state);
        CHECK_FALSE (fresh->presets().isModified());
        CHECK (fresh->presets().linkedIndex() == slot);
    }
}

// The 0.10.0 bank files as the user has them: every slot of each, chosen and reopened in a fresh processor; and the
// 0.10.0 session s5 opened in a fresh prepared processor with an audio block before the poll.
TEST_CASE ("R36 review: the 0.10.0 bank files, every slot, and session s5 in a fresh processor (Vintage)", "[presets][save-rules][r36]")
{
    const auto dir = juce::File (VS_FIXTURE_DIR).getChildFile ("release-0.10.0").getChildFile ("vintage");
    PresetRig origin;
    origin.prepare();
    auto& pm = origin.presets();
    REQUIRE (r36rBanks (origin).createDirectory());
    for (const auto* name : { "factory_bank_copy.vsbank", "user_bank.vsbank" })
        REQUIRE (dir.getChildFile (name).copyFileTo (r36rBanks (origin).getChildFile (name)));

    SECTION ("every slot of factory_bank_copy")
    {
        REQUIRE (pm.loadBankFile (r36rBanks (origin).getChildFile ("factory_bank_copy.vsbank")).isEmpty());
        r36rEverySlotReopensUnchanged (origin, 48000.0, 1);
    }
    SECTION ("every slot of user_bank")
    {
        REQUIRE (pm.loadBankFile (r36rBanks (origin).getChildFile ("user_bank.vsbank")).isEmpty());
        r36rEverySlotReopensUnchanged (origin, 48000.0, 1);
    }
    SECTION ("session s5, twice reopened")
    {
        juce::MemoryBlock blob;
        REQUIRE (dir.getChildFile ("session_s5_user_bank.state").loadFileAsData (blob));
        auto first = r36rFresh (44100.0, pm.getLocations().root);
        r36rOpen (*first, blob);
        CHECK_FALSE (first->presets().isModified());
        CHECK (first->presets().linkedIndex() == 10);
        const auto again = r36rState (*first);
        auto second = r36rFresh (96000.0, pm.getLocations().root);
        r36rOpen (*second, again);
        CHECK_FALSE (second->presets().isModified());
        CHECK (second->presets().linkedIndex() == 10);
    }
}

// T-23 on another system: the session's values and the slot's values each moved 8 ulp of the range's larger end, in
// opposite directions (16 ulp apart, eight times the largest gap measured between systems): no mark, for every
// parameter at once.
TEST_CASE ("R36 review: values 16 ulp of the range apart on every parameter give no mark", "[presets][save-rules][r36]")
{
    PresetRig origin;
    origin.prepare();
    auto& pm = origin.presets();
    const auto& schema = origin.schema();
    const auto f = r36rBanks (origin).getChildFile ("Shift.vsbank");
    REQUIRE (pm.saveBankCopy (f, "Shift").isEmpty());
    REQUIRE (pm.loadBankFile (f).isEmpty());
    const int slot = 12;
    REQUIRE (pm.selectProgram (slot));
    const auto state = r36rState (origin);

    // The session's values as they come back in a fresh processor, then the slot rewritten 16 ulp(M) away from them.
    auto probe = r36rFresh (48000.0, pm.getLocations().root);
    r36rOpen (*probe, state);
    REQUIRE_FALSE (probe->presets().isModified());
    const auto restored = probe->raw();

    std::string data;
    REQUIRE (readPresetFile (f, schema.instrument().fileCap(), true, data).isEmpty());
    auto parsed = parseBank (schema, data);
    REQUIRE (parsed.ok);
    int moved = 0;
    for (int i = 0; i < schema.numParams(); ++i)
    {
        const auto& s = schema.spec (i);
        if (s.discrete || schema.isExcluded (i))
            continue;
        const double gap = 16.0 * r36rUlpOfRange (s);
        const double r = static_cast<double> (restored[static_cast<size_t> (i)]);
        const double v = r + gap <= static_cast<double> (s.hi) ? r + gap : r - gap;
        parsed.value.programs[static_cast<size_t> (slot)].values[static_cast<size_t> (i)] = static_cast<float> (v);
        ++moved;
    }
    REQUIRE (moved > 50);
    const auto text = toJson (schema, parsed.value);
    REQUIRE (f.replaceWithData (text.data(), text.size()));

    auto fresh = r36rFresh (48000.0, pm.getLocations().root);
    r36rOpen (*fresh, state);
    CHECK_FALSE (fresh->presets().isModified());
    CHECK (fresh->presets().linkedIndex() == slot);
}

// R36's step: a restore on another thread racing the poll that reads the bank gets its own comparison, never the
// other's mark. A session whose slot does not hold its sound (`dirty`) is pending; while the poll reads its bank, a host
// thread restores a clean session of the same slot. Whatever the order, the clean session ends unchanged. Also shows
// that the poll's `writer` scope cannot deadlock with a host thread that restores and saves state in a loop.
TEST_CASE ("R36 review: a clean session restored while the poll compares a dirty one ends unchanged", "[presets][save-rules][r36]")
{
    PresetRig rig;
    rig.prepare();
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto f = r36rBanks (rig).getChildFile ("Race.vsbank");
    REQUIRE (pm.saveBankCopy (f, "Race").isEmpty());
    REQUIRE (pm.loadBankFile (f).isEmpty());
    REQUIRE (pm.selectProgram (7));
    const auto clean = r36rState (rig);

    // The dirty session: the same information, one stored parameter far from the slot's value.
    int param = -1;
    for (int i = 0; i < schema.numParams() && param < 0; ++i)
        if (! schema.isExcluded (i) && ! schema.spec (i).discrete)
            param = i;
    REQUIRE (param >= 0);
    const auto& s = schema.spec (param);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (clean.getData(), static_cast<int> (clean.getSize()));
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    for (int c = 0; c < tree.getNumChildren(); ++c)
        if (auto child = tree.getChild (c); child.hasType ("PARAM") && child.getProperty ("id").toString() == s.id)
        {
            const double v = static_cast<double> (child.getProperty ("value"));
            const double mid = 0.5 * (static_cast<double> (s.lo) + static_cast<double> (s.hi));
            child.setProperty ("value", v < mid ? static_cast<double> (s.hi) : static_cast<double> (s.lo), nullptr);
        }
    juce::MemoryBlock dirty;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), dirty);

    int cleanLast = 0;
    for (int round = 0; round < 200; ++round)
    {
        INFO ("round " << round);
        rig.proc.setStateInformation (dirty.getData(), static_cast<int> (dirty.getSize()));
        REQUIRE (pm.bankStatus() == BankStatus::Pending);
        std::thread host ([&] {
            juce::MemoryBlock scratch;
            rig.proc.getStateInformation (scratch);
            rig.proc.setStateInformation (clean.getData(), static_cast<int> (clean.getSize()));
            rig.proc.getStateInformation (scratch);
        });
        pm.pollRequests();
        host.join();
        pm.pollRequests(); // the clean session's own lookup, if the first poll was dropped or came before it
        REQUIRE (pm.bankStatus() == BankStatus::User);
        CHECK_FALSE (pm.isModified());
        CHECK (pm.linkedIndex() == 7);
        ++cleanLast;
    }
    CHECK (cleanLast == 200);

    // The dirty session alone is marked (the race above did not pass only because nothing ever marks).
    rig.proc.setStateInformation (dirty.getData(), static_cast<int> (dirty.getSize()));
    pm.pollRequests();
    CHECK (pm.isModified());
}
