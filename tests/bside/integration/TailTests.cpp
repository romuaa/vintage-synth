// The reported tail outside the bank (docs/architecture.md 8.23, "Gates"): user-built tables with short release parameters
// sound no longer than the reported tail (below -80 dBFS with the mean of 10 ms windows removed, from the end of the tail on),
// and a voice whose wave lane loops is free soon after its note-off (the idle rule of 8.23); the four cases of the independent
// review (a lane with rows but no waveform, carried repeat counters, firstwave, rates that recur) and the 30 s backstop. The
// bank's own check is in BankTests.cpp (the level rule's loop).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "BankSound.h"

#include "bside/chip/ChipTypes.h"

#include <algorithm>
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

// ---- the four cases of the independent review and the recurring branch (docs/architecture.md 8.23, after the review) -----

namespace
{
/** 8.23's E for one oscillator at release R with A changes of rate after the note-off, at the 50 Hz system's clock. */
double ruleE (int release, int changes)
{
    const double period = static_cast<double> (vs::bside::chip::kRatePeriods[static_cast<size_t> (release)]) + 1.0;
    return (756.0 * period + 32768.0 * (1.0 + changes)) / 985248.0;
}

/** The reported tail of 8.23 for one oscillator that sets E (effects off). */
double ruleTail (int release, int changes) { return std::max (0.3, ruleE (release, changes)) + bs::BSideProcessor::kLeaveTailSeconds; }

/** Free tick rate at `cycles` chip cycles per tick (multiplier 8). */
void freeTicks (Rig& rig, double cycles)
{
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.mult", 8.0f);
    rig.set ("lower.tick.free_hz", static_cast<float> (985248.0 / (8.0 * cycles)));
}

/** A release section whose loop writes two release rates for ever (the reviewer's stall case). */
std::vector<std::string> stallTable()
{
    return lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "release:", "r:", "    adsr 0 f f 0", "    adsr 0 f f a", "    jump r" });
}

/** The reviewer's carried case: tick 1 leaves the release row's repeat counter at 1; after a later note-off the repeat falls
    through into a loop over two rates. */
std::vector<std::string> carriedLoopTable()
{
    return lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "release:", "    adsr 0 f f 0, repeat done 1", "loop:", "    adsr 0 f f 0",
                    "    adsr 0 f f a", "    jump loop", "done:", "    end" });
}

/** One key held from 0.05 s to `offAt`, then `after` s: the time the output last sounds after the note-off. */
double soundsAfter (Rig& rig, double offAt, double after)
{
    rig.render (kBlock, {});
    Performance perf;
    addNote (perf, 0.05, offAt, 60, 127);
    finish (perf);
    const auto out = rig.render (perf.lastOff + at (after), perf.midi);
    return lastSoundingSeconds (out, perf.lastOff);
}
} // namespace

TEST_CASE ("B-Side tail: an oscillator whose parameter is Off counts when its wave lane has rows, even without a waveform", "[bside][tail]")
{
    // [wave2] only raises the gate: the engine counts the oscillator as active (ProgramEngine::oscActive), its envelope moves
    // the held output with osc 2's release parameter (12) although the parameter's waveform is Off. Before the review the
    // tail counted only lanes that write a waveform: 0.82 s reported, 3.0 s sounding.
    auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "[wave2]", "    gate on", "    end" }));
    rig->set ("lower.osc2.release", 12.0f);
    const auto r = play (*rig, { 48, 55, 60 });
    INFO ("reported " << r.reported << " s, sounds until " << r.sounds << " s after the note-off");
    CHECK (r.sounds > 2.5);
    CHECK (r.sounds <= r.reported);
    CHECK (r.reported == Catch::Approx (ruleTail (12, 0)).margin (1e-9));
}

TEST_CASE ("B-Side tail: the changes of rate a carried repeat counter and firstwave's first burst add are in the reported tail", "[bside][tail]")
{
    SECTION ("a repeat counter carried into the release section: three changes of rate, not one")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "release:", "    adsr 0 f f 0, repeat done 1", "    adsr 0 f f 5",
                                      "    adsr 0 f f 9", "    end", "done:", "    end" }));
        rig->render (kBlock, {});
        CHECK (rig->proc.getTailLengthSeconds() == Catch::Approx (ruleTail (9, 3)).margin (1e-9));
    }
    SECTION ("firstwave: row 0 runs at tick 1, after the note-off of a note released before it: one change of rate")
    {
        auto rig = initWith (lines ({ "bside-table 1", "[restart]", "mode classic", "firstwave pulse", "[wave1]", "    adsr 0 0 f c, wave pulse+gate +0", "    end" }));
        rig->render (kBlock, {});
        CHECK (rig->proc.getTailLengthSeconds() == Catch::Approx (ruleTail (12, 1)).margin (1e-9));
    }
}

TEST_CASE ("B-Side tail: rates that recur after the note-off: the synth's tail is the 30 s rule plus E, the shell reports its cap", "[bside][tail]")
{
    for (const auto& table : { stallTable(), carriedLoopTable() })
    {
        auto rig = initWith (table);
        rig->render (kBlock, {});
        INFO ("synth's tail " << rig->proc.synthTailSeconds() << " s");
        CHECK (rig->proc.synthTailSeconds() >= bs::Part::kIdleAfterNoteOffSeconds + ruleE (10, 0) + bs::BSideProcessor::kLeaveTailSeconds - 1e-9);
        CHECK (rig->proc.getTailLengthSeconds() == Catch::Approx (30.0).margin (1e-9));
    }
}

TEST_CASE ("B-Side tail: rates that recur after the note-off sound until the 30 s rule, within the synth's tail", "[bside][tail][slow]")
{
    // the reviewer's two tables at Free ticks of 1024 and 4096 cycles; osc 1 decay 15, so the note-off finds the envelope high
    struct Case
    {
        const char* what;
        std::vector<std::string> table;
        double cycles, offAt;
    };
    const Case cases[] { { "a release-section loop over two rates", stallTable(), 1024.0, 0.3023 },
                         { "a carried repeat counter into such a loop", carriedLoopTable(), 4096.0, 0.3013 } };
    for (const auto& c : cases)
    {
        auto rig = initWith (c.table);
        rig->set ("lower.osc1.decay", 15.0f);
        freeTicks (*rig, c.cycles);
        const double sounds = soundsAfter (*rig, c.offAt, 31.5);
        INFO (c.what << ": synth's tail " << rig->proc.synthTailSeconds() << " s, reported " << rig->proc.getTailLengthSeconds() << " s, sounds until " << sounds
                     << " s after the note-off");
        CHECK (sounds > 29.0); // the envelope stalls until the 30 s rule
        CHECK (sounds <= rig->proc.synthTailSeconds());
    }
}

namespace
{
/** A finite release section that alternates two rates 2 x 256 x 101 times (51 712 changes of rate after the note-off). */
std::vector<std::string> manyChangesTable()
{
    return lines ({ "bside-table 1", "[wave1]", "    wave pulse+gate +0", "    end", "release:", "o:", "r:", "    adsr 0 f f 0", "    adsr 0 f f a", "    repeat r 255",
                    "    repeat o 100", "    end" });
}
} // namespace

TEST_CASE ("B-Side tail: more than 255 changes of rate count as rates that recur, the shell reports its cap", "[bside][tail]")
{
    auto rig = initWith (manyChangesTable());
    rig->render (kBlock, {});
    INFO ("synth's tail " << rig->proc.synthTailSeconds() << " s");
    CHECK (rig->proc.synthTailSeconds() >= bs::Part::kIdleAfterNoteOffSeconds + ruleE (10, 0) + bs::BSideProcessor::kLeaveTailSeconds - 1e-9);
    CHECK (rig->proc.getTailLengthSeconds() == Catch::Approx (30.0).margin (1e-9));
}

TEST_CASE ("B-Side tail: a finite alternation of more than 255 changes of rate sounds within the synth's tail", "[bside][tail][slow]")
{
    // about 51 700 ticks of alternating writes at Free ticks of 1024 cycles (about 54 s): the 30 s rule ends it
    auto rig = initWith (manyChangesTable());
    rig->set ("lower.osc1.decay", 15.0f);
    freeTicks (*rig, 1024.0);
    const double sounds = soundsAfter (*rig, 0.3023, 32.0);
    INFO ("synth's tail " << rig->proc.synthTailSeconds() << " s, reported " << rig->proc.getTailLengthSeconds() << " s, sounds until " << sounds
                         << " s after the note-off");
    CHECK (sounds > 29.0);
    CHECK (sounds <= rig->proc.synthTailSeconds());
    CHECK (rig->proc.getTailLengthSeconds() == Catch::Approx (30.0).margin (1e-9));
}

TEST_CASE ("B-Side tail: the 30 s rule ends a voice whose envelope is still above 0 at 30 s", "[bside][tail][slow]")
{
    // rates written in a loop after the note-off keep the rate counter from matching: the envelope stays above 0, so only the
    // 30 s rule (Part::kIdleAfterNoteOffSeconds) makes the voice idle; then it leaves (quiet, or the 500 ms rule and its fade)
    auto rig = initWith (stallTable());
    rig->set ("lower.osc1.decay", 15.0f);
    freeTicks (*rig, 1024.0);
    rig->render (kBlock, {});
    Performance perf;
    addNote (perf, 0.05, 0.3023, 60, 127);
    finish (perf);
    const auto& voice = rig->proc.getLowerPart().getVoice (0);
    rig->render (perf.lastOff + at (29.9), perf.midi);
    CHECK (voice.active);
    CHECK_FALSE (voice.idleSent);
    CHECK (voice.chain.chip().envelope (0) > 0);
    rig->render (at (0.2), {}); // 30.1 s after the note-off
    CHECK (voice.idleSent);
    rig->render (at (0.6), {}); // 30.7 s
    int active = 0;
    for (int i = 0; i < bs::Part::kVoices; ++i)
        active += rig->proc.getLowerPart().getVoice (i).active ? 1 : 0;
    CHECK (active == 0);
    const auto after = rig->render (at (0.5), {});
    CHECK (lastSoundingSeconds (after, 0) <= 0.0);
}
