// The reported tail outside the bank (docs/architecture.md 8.23, "Gates"): user-built tables with short release parameters
// sound no longer than the reported tail (below -80 dBFS with the mean of 10 ms windows removed, from the end of the tail on),
// and a voice whose wave lane loops is free soon after its note-off (the idle rule of 8.23). The bank's own check is in
// BankTests.cpp (the level rule's loop).
#include <catch2/catch_test_macros.hpp>

#include "BankSound.h"

#include <string>
#include <vector>

using namespace bsbank;

namespace
{
std::vector<std::string> lines (std::initializer_list<const char*> l) { return { l.begin(), l.end() }; }

/** A1 Init (osc 1 pulse) with every release parameter at 0 and `table` as the Lower table. */
std::unique_ptr<Rig> initWith (const std::vector<std::string>& table)
{
    auto rig = std::make_unique<Rig> (0, false);
    for (int n = 1; n <= 3; ++n)
        rig->set ("lower.osc" + juce::String (n) + ".release", 0.0f);
    if (! table.empty())
        REQUIRE (rig->presets().setTable (0, table).isEmpty());
    return rig;
}

struct TailRun
{
    double reported = 0.0, sounds = 0.0;
};

/** `notes` held 1 s at velocity 127, then the reported tail and 1 s more: the reported tail and the time the output last
    sounds above -80 dBFS (mean removed) after the note-off. */
TailRun play (Rig& rig, std::initializer_list<int> notes)
{
    rig.render (kBlock, {}); // the table is committed by the first block
    TailRun r;
    r.reported = rig.proc.getTailLengthSeconds();
    Performance perf;
    for (int n : notes)
        addNote (perf, 0.05, 1.05, n, 127);
    finish (perf);
    const auto out = rig.render (perf.lastOff + at (r.reported + 1.0), perf.midi);
    r.sounds = lastSoundingSeconds (out, perf.lastOff);
    return r;
}
} // namespace

TEST_CASE ("B-Side tail: user-built tables with short release parameters sound no longer than the reported tail", "[bside][tail]")
{
    struct Case
    {
        const char* what;
        std::vector<std::string> table;
        const char* extraId; // a parameter to set, or nullptr
        float extraValue;
    };
    const Case cases[] {
        { "a long table release (adsr release d)", lines ({ "bside-table 1", "[wave1]", "    adsr 0 0 f d, wave pulse+gate +0", "    end" }), nullptr, 0.0f },
        { "a release section that writes a longer release", lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "release:", "    adsr 0 0 f b", "    end" }),
          nullptr, 0.0f },
        { "a looping table (no release label, never ends)",
          lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "vib:", "    pitch +0.2", "    pitch -0.2", "    jump vib", "[pulse1]", "    set 5%" }), nullptr, 0.0f },
        { "an oscillator the table alone enables (parameter Off, its release 9)", lines ({ "bside-table 1", "[wave2]", "    wave saw+gate +0", "    end" }),
          "lower.osc2.release", 9.0f },
        { "release 0 (no table)", {}, nullptr, 0.0f },
    };
    for (const auto& c : cases)
    {
        auto rig = initWith (c.table);
        if (c.extraId != nullptr)
            rig->set (c.extraId, c.extraValue);
        const auto r = play (*rig, { 48, 55, 60 });
        INFO (c.what << ": reported " << r.reported << " s, sounds until " << r.sounds << " s after the note-off");
        CHECK (r.sounds > 0.0);
        CHECK (r.sounds <= r.reported);
    }
}

TEST_CASE ("B-Side tail: a voice whose wave lane loops is free after its note-off once its envelopes are at 0", "[bside][tail]")
{
    auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "vib:", "    pitch +0.2", "    pitch -0.2", "    jump vib" }));
    Performance perf;
    addNote (perf, 0.05, 0.35, 60, kVelocity);
    finish (perf);
    // the envelope (release 0) is at 0 within 50 ms of the note-off; the voice then leaves within the 500 ms rule
    rig->render (perf.lastOff + at (0.8), perf.midi);
    int active = 0;
    const auto& part = rig->proc.getLowerPart();
    for (int i = 0; i < bs::Part::kVoices; ++i)
        active += part.getVoice (i).active ? 1 : 0;
    CHECK (active == 0);
}
