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
        { "a lane that holds a row for 1 s after the note-off, then ends (narrow pulse)",
          lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0 ticks 100", "    pitch +12", "    end", "[pulse1]", "    set 5%" }), nullptr, 0.0f },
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

TEST_CASE ("B-Side tail: a voice whose wave lane loops is free 0.3 s after its note-off, its envelopes at 0, and not before", "[bside][tail]")
{
    // release 0: the envelope is at 0 within 50 ms of the note-off. The lane loops for ever: the idle rule waits for it until
    // Part::kLaneWaitSeconds (0.3 s) after the note-off (checked at the part's 1 ms control points), then the voice leaves when
    // quiet or by the 500 ms rule and its 3 ms fade. Both sides of the bound, at two block lengths.
    for (const int block : { 7, 512 })
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "vib:", "    pitch +0.2", "    pitch -0.2", "    jump vib" }));
        Performance perf;
        addNote (perf, 0.05, 0.35, 60, kVelocity);
        finish (perf);
        const auto& voice = rig->proc.getLowerPart().getVoice (0);
        rig->render (perf.lastOff + at (0.295), perf.midi, block);
        INFO ("block " << block);
        CHECK (voice.active);
        CHECK_FALSE (voice.idleSent); // envelope at 0, lane running: not yet
        rig->render (at (0.010), {}, block);
        CHECK (voice.idleSent); // 0.305 s after the note-off
        rig->render (at (0.510), {}, block);
        int active = 0;
        for (int i = 0; i < bs::Part::kVoices; ++i)
            active += rig->proc.getLowerPart().getVoice (i).active ? 1 : 0;
        CHECK (active == 0);
    }
}

TEST_CASE ("B-Side tail: the loudest looping case (16 keys, velocity 127, Model A, pulse width 0, release 0) ends within the reported tail",
           "[bside][tail]")
{
    // the worst DC sum measured in the diagnosis: on the engine before 8.23 its DC slope sounded for 0.81 s after the note-off,
    // the voices never idle
    auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "vib:", "    pitch +0.2", "    pitch -0.2", "    jump vib", "[pulse1]", "    set 0" }));
    rig->set ("lower.chip.model", 0.0f);
    rig->set ("lower.vel.volume", 0.0f);
    rig->render (kBlock, {});
    const double reported = rig->proc.getTailLengthSeconds();
    Performance perf;
    for (int k = 0; k < 16; ++k)
        addNote (perf, 0.05, 1.05, 36 + 3 * k, 127);
    finish (perf);
    const auto out = rig->render (perf.lastOff + at (reported + 1.0), perf.midi);
    const double sounds = lastSoundingSeconds (out, perf.lastOff);
    INFO ("reported " << reported << " s, sounds until " << sounds << " s after the note-off");
    CHECK (sounds > 0.3);
    CHECK (sounds <= reported);
}
