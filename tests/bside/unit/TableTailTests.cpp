// The reported tail's per-table quantities (docs/architecture.md 8.23, "Per table, computed once"; program/TableTail.h):
// the largest adsr release per wave lane, the adsr writes (changes of rate) after the note-off, "rates recur", "writes a
// waveform", "has rows", the repeat counters a lane carries into its release section, firstwave's first burst, the bound on
// the work, the word they are published in, and a fuzz against the real engine (8.23 after the independent review).

#include "bside/engine/ProgramEngine.h"
#include "bside/engine/ProgramSink.h"
#include "bside/program/TableReader.h"
#include "bside/program/TableTail.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace vs::bside::program;

namespace
{
TableTail tailOf (const std::string& text)
{
    const auto r = readTable (text);
    INFO (text << "\n" << r.message());
    REQUIRE (r.ok);
    return tableTail (r.program);
}

const std::string kHead = "bside-table 1\n";

/** Random tables of the fuzz (the reviewer ran 20 000; this many keep the [slow] test short). */
constexpr int kFuzzTables = 2000;
} // namespace

TEST_CASE ("table tail: an empty table contributes nothing and packs to 0", "[bside][table][tail]")
{
    const auto t = tableTail (emptyProgram());
    for (const auto& l : t.wave)
    {
        CHECK (l.maxRelease == -1);
        CHECK (l.adsrAfterNoteOff == 0);
        CHECK_FALSE (l.ratesRecur);
        CHECK_FALSE (l.writesWave);
        CHECK_FALSE (l.hasRows);
    }
    CHECK (packTableTail (t) == 0);
}

TEST_CASE ("table tail: the largest release of a lane's adsr rows, wherever they are", "[bside][table][tail]")
{
    const auto t = tailOf (kHead + "[wave1]\n    adsr 0 9 a 4, wave saw+gate +0\n    adsr 0 0 a c\n    adsr 0 0 a 2\n    end\n[wave3]\n    pitch +12\n");
    CHECK (t.wave[0].maxRelease == 12);
    CHECK (t.wave[0].writesWave);
    CHECK (t.wave[1].maxRelease == -1);
    CHECK (t.wave[2].maxRelease == -1);
    CHECK_FALSE (t.wave[2].writesWave); // a pitch only: no waveform written
    CHECK (t.wave[2].hasRows);          // but its oscillator is active (ProgramEngine::oscActive)
}

TEST_CASE ("table tail: without a release label, adsr writes from tick 1 on count, tick 0's do not", "[bside][table][tail]")
{
    // tick 0 only: a note-off can only come after it
    CHECK (tailOf (kHead + "[wave1]\n    adsr 0 9 a 9, wave pulse+gate +0\n    end\n").wave[0].adsrAfterNoteOff == 0);
    // tick 0, then two different releases at ticks 1 and 2
    CHECK (tailOf (kHead + "[wave1]\n    adsr 0 9 a 9, wave pulse+gate +0\n    adsr 0 9 a 4\n    adsr 0 9 a 6\n    end\n").wave[0].adsrAfterNoteOff == 2);
    // the same release written again is no change of rate
    CHECK (tailOf (kHead + "[wave1]\n    wave pulse+gate +0\n    adsr 0 9 a 4\n    adsr 0 0 0 4\n    end\n").wave[0].adsrAfterNoteOff == 1);
}

TEST_CASE ("table tail: with a release label, the release section's writes count from the note-off", "[bside][table][tail]")
{
    const auto t = tailOf (kHead + "[wave1]\n    adsr 0 0 f 2, wave pulse+gate +0\n    end\nrelease:\n    adsr 0 0 f c\n    end\n");
    CHECK (t.wave[0].maxRelease == 12);
    CHECK (t.wave[0].adsrAfterNoteOff == 1);
    CHECK_FALSE (t.wave[0].ratesRecur);
    // rows before the label do not run after the note-off
    CHECK (tailOf (kHead + "[wave1]\n    wave pulse+gate +0\n    adsr 0 0 f 1\n    adsr 0 0 f 3\n    end\nrelease:\n    gate off\n    end\n").wave[0].adsrAfterNoteOff == 0);
}

TEST_CASE ("table tail: a loop after the note-off that writes two releases recurs; one release does not", "[bside][table][tail]")
{
    const auto two = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\n    end\nrelease:\nr:\n    adsr 0 0 f 9\n    adsr 0 0 f 0\n    jump r\n");
    CHECK (two.wave[0].ratesRecur);
    const auto one = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\nloop:\n    adsr 0 0 f 5\n    pitch +1\n    pitch -1\n    jump loop\n");
    CHECK_FALSE (one.wave[0].ratesRecur);
    CHECK (one.wave[0].adsrAfterNoteOff == 1);
    // a loop without adsr rows (a vibrato, an arpeggio) recurs in nothing
    const auto arp = tailOf (kHead + "[wave1]\n    wave pulse+gate +0 ticks 0\nloop:\n    pitch +0\n    pitch +4\n    pitch +7\n    jump loop\nrelease:\n    gate off\n    end\n");
    CHECK_FALSE (arp.wave[0].ratesRecur);
    CHECK (arp.wave[0].adsrAfterNoteOff == 0);
    // two releases in a repeat block that ends: counted, not recurring
    const auto rep = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\nr:\n    adsr 0 0 f 3\n    adsr 0 0 f 7\n    repeat r 2\n    end\n");
    CHECK_FALSE (rep.wave[0].ratesRecur);
    CHECK (rep.wave[0].adsrAfterNoteOff == 6);
}

TEST_CASE ("table tail: nested repeats beyond the tick bound end in the conservative answer, in bounded time", "[bside][table][tail]")
{
    // 255 x 255 x 255 ticks of a loop that writes one release: more than kMaxTicks, so the run is not resolved
    const std::string t = kHead + "[wave1]\n    wave pulse+gate +0\na:\n    pitch +0\nb:\n    pitch +1\nc:\n    adsr 0 0 f 4 ticks 255\n    repeat c 255\n    repeat b 255\n    repeat a 255\n    end\n";
    const auto start = std::chrono::steady_clock::now();
    const auto tail = tailOf (t);
    const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    CHECK (tail.wave[0].ratesRecur);
    CHECK (ms < 500.0);
}

TEST_CASE ("table tail: the word round-trips every field", "[bside][table][tail]")
{
    TableTail t;
    t.wave[0] = { 15, 255, true, false, true };
    t.wave[1] = { -1, 0, false, true, true };
    t.wave[2] = { 0, 7, false, false, false };
    const auto u = unpackTableTail (packTableTail (t));
    for (int n = 0; n < 3; ++n)
    {
        CHECK (u.wave[n].maxRelease == t.wave[n].maxRelease);
        CHECK (u.wave[n].adsrAfterNoteOff == t.wave[n].adsrAfterNoteOff);
        CHECK (u.wave[n].ratesRecur == t.wave[n].ratesRecur);
        CHECK (u.wave[n].writesWave == t.wave[n].writesWave);
        CHECK (u.wave[n].hasRows == t.wave[n].hasRows);
    }
}

TEST_CASE ("table tail: a lane with rows counts, whether or not it writes a waveform", "[bside][table][tail]")
{
    // the engine's own active rule (ProgramEngine::oscActive): a lane that only raises the gate makes its oscillator sound
    // with the parameter at Off, and the envelope then moves the held output (8.23 after the review, point 2)
    const auto t = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\n    end\n[wave2]\n    gate on\n    end\n");
    CHECK (t.wave[0].hasRows);
    CHECK (t.wave[1].hasRows);
    CHECK_FALSE (t.wave[1].writesWave);
    CHECK_FALSE (t.wave[2].hasRows);
    const auto u = unpackTableTail (packTableTail (t));
    CHECK (u.wave[1].hasRows);
    CHECK_FALSE (u.wave[2].hasRows);
}

TEST_CASE ("table tail: repeat counters carried into the release section are covered", "[bside][table][tail]")
{
    // tick 1 runs the release row once before any note-off: its counter becomes 1 and the lane ends at `done`. A note-off
    // after it jumps to the release row with that counter (ProgramEngine::noteOff keeps the counters): the repeat falls
    // through to three changes of rate. With the counter at 0 there is one.
    const auto exact = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\nrelease:\n    adsr 0 f f 0, repeat done 1\n    adsr 0 f f 5\n    adsr 0 f f 9\n    end\ndone:\n    end\n");
    CHECK (exact.wave[0].adsrAfterNoteOff == 3);
    CHECK_FALSE (exact.wave[0].ratesRecur);
    // the reviewer's case: the carried counter leads into a loop over two rates
    const auto loop = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\nrelease:\n    adsr 0 f f 0, repeat done 1\nloop:\n    adsr 0 f f 0\n    adsr 0 f f a\n    jump loop\ndone:\n    end\n");
    CHECK (loop.wave[0].ratesRecur);
    // counters of rows the release section cannot reach do not matter: a held loop of 200 counter states before the label
    const auto apart = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\nh:\n    pitch +1\n    repeat h 200\n    end\nrelease:\n    adsr 0 f f 3\n    end\n");
    CHECK_FALSE (apart.wave[0].ratesRecur);
    CHECK (apart.wave[0].adsrAfterNoteOff == 1);
    // more distinct carried states than kMaxCarriedStates: the conservative answer
    const auto many = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\nrelease:\nh:\n    adsr 0 f f 3\n    repeat h 200\n    end\n");
    CHECK (many.wave[0].ratesRecur);
}

TEST_CASE ("table tail: more than 255 changes of rate after the note-off are \"rates recur\", not 255 (8.23 point 5)", "[bside][table][tail]")
{
    // the reviewer's table: 2 x 256 x 101 changes, finite
    const auto many = tailOf (kHead + "[wave1]\n    wave pulse+gate +0\n    end\nrelease:\no:\nr:\n    adsr 0 f f 0\n    adsr 0 f f a\n    repeat r 255\n    repeat o 100\n    end\n");
    CHECK (many.wave[0].ratesRecur);
    CHECK (unpackTableTail (packTableTail (many)).wave[0].ratesRecur);
    // the boundary: a first write of rate 5, then pairs 0 / a; `repeat r 126` makes 127 passes, 1 + 2 x 127 = 255 changes
    const std::string head = kHead + "[wave1]\n    wave pulse+gate +0\n    end\nrelease:\n    adsr 0 f f 5\nr:\n    adsr 0 f f 0\n    adsr 0 f f a\n    repeat r 126\n";
    const auto exact = tailOf (head + "    end\n");
    CHECK (exact.wave[0].adsrAfterNoteOff == 255);
    CHECK_FALSE (exact.wave[0].ratesRecur);
    // one more change of rate (a last write of rate 3) makes 256
    const auto over = tailOf (head + "    adsr 0 f f 3\n    end\n");
    CHECK (over.wave[0].ratesRecur);
}

TEST_CASE ("table tail: firstwave's first burst can come after the note-off and counts", "[bside][table][tail]")
{
    // with firstwave (restart on) row 0 runs at tick 1: a note released before tick 1 hears row 0's change of rate
    const std::string rows = "[wave1]\n    adsr 0 0 f c, wave pulse+gate +0\n    end\n";
    CHECK (tailOf (kHead + "[restart]\nmode classic\nfirstwave pulse\n" + rows).wave[0].adsrAfterNoteOff == 1);
    CHECK (tailOf (kHead + rows).wave[0].adsrAfterNoteOff == 0);
}

// A build instrumented by AddressSanitizer (GCC defines the macro; Clang answers __has_feature). The sanitizer builds of
// this project always turn it on together with UBSan (scripts/preflight.sh, build.yml).
#if defined(__SANITIZE_ADDRESS__)
constexpr bool kSanitizerBuild = true;
#elif defined(__has_feature)
 #if __has_feature(address_sanitizer)
constexpr bool kSanitizerBuild = true;
 #else
constexpr bool kSanitizerBuild = false;
 #endif
#else
constexpr bool kSanitizerBuild = false;
#endif

TEST_CASE ("table tail: the worst cases of the work with a release label stay bounded", "[bside][table][tail]")
{
    // (a) a held run of 65 280 ticks through more counter states than are kept, each tick a burst of 40 rows; (b) 63 carried
    // states, then release runs of 65 280 ticks each until the budget is spent
    std::string burst;
    for (int k = 0; k < 40; ++k)
        burst += "    adsr 0 0 f 3, pitch +1, pitch +2, gate on ticks 0\n";
    std::string a = kHead, b = kHead;
    for (int lane = 1; lane <= 3; ++lane) // all three wave lanes
    {
        const std::string head = "[wave" + std::to_string (lane) + "]\n    wave pulse+gate +0\n";
        a += head + "x:\n    pitch +0\ny:\n" + burst + "    adsr 0 0 f 4\n    repeat y 255\n    repeat x 254\n    end\nrelease:\n    pitch +1\n    jump y\n";
        b += head + "m:\n    pitch +0\n    repeat m 62\n    end\nrelease:\nx:\n    pitch +0\ny:\n" + burst + "    adsr 0 0 f 4\n    repeat y 255\n    repeat x 254\n    jump m\n";
    }
    for (const auto& text : { a, b })
    {
        const auto r = readTable (text);
        INFO (r.message());
        REQUIRE (r.ok);
        double worst = 0.0;
        TableTail tail;
        for (int i = 0; i < 3; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            tail = tableTail (r.program);
            worst = std::max (worst, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count());
        }
        std::printf ("table tail work: %.2f ms\n", worst);
        CHECK (tail.wave[0].ratesRecur);
        // The time bound is measured in builds without a sanitizer only (as the allocation bound of FuzzTests.cpp):
        // an instrumented build on a shared CI runner took 600 to 970 ms for work that takes 20 to 30 ms here, so
        // there the clock measures the runner. The work itself is bounded by tableTail's own budget in every build.
        if (! kSanitizerBuild)
            CHECK (worst < 500.0);
    }
}

namespace
{
/** The reviewer's fuzz (tests/bside/review/TailReviewTests.cpp, [.tail-review-fuzz]) against the real engine. */
struct Recorder final : vs::bside::engine::ProgramSink
{
    struct EnvWrite
    {
        int osc;
        std::uint8_t sr;
    };
    std::vector<EnvWrite> envWrites;
    bool touched[3] {}; // an envelope or control write that is not all zero, per oscillator
    void frequency (std::uint64_t, int, double) noexcept override {}
    void pulseWidth (std::uint64_t, int, double) noexcept override {}
    void control (std::uint64_t, int osc, std::uint8_t v) noexcept override { touched[osc] = touched[osc] || v != 0; }
    void envelope (std::uint64_t, int osc, std::uint8_t ad, std::uint8_t sr) noexcept override
    {
        envWrites.push_back ({ osc, sr });
        touched[osc] = touched[osc] || ad != 0 || sr != 0;
    }
    void cutoff (std::uint64_t, double) noexcept override {}
    void resonanceRouting (std::uint64_t, std::uint8_t) noexcept override {}
    void modeVolume (std::uint64_t, std::uint8_t) noexcept override {}
    void clearEnvelopeTimers (std::uint64_t) noexcept override {}
    void resetChip (std::uint64_t) noexcept override {}
};

struct EngineRun
{
    int changes[3] {};                 // changes of the release nibble after the note-off (against the rate in force then)
    int maxRelease[3] { -1, -1, -1 };  // the largest release nibble written after the note-off
    bool touched[3] {};
};

/** Note-on, `ticksBefore` more ticks, a note-off one cycle before the next tick, then up to `ticksAfter` ticks. */
EngineRun runEngine (const Program& prog, int ticksBefore, int ticksAfter, vs::bside::engine::RestartPolicy policy, bool hostOn)
{
    using namespace vs::bside::engine;
    ProgramEngine e;
    e.prepare ({});
    e.setTickPeriod (256);
    HostInputs h;
    for (auto& o : h.osc)
    {
        o.enabled = hostOn;
        o.waveBits = hostOn ? std::uint8_t { 0x40 } : std::uint8_t { 0 };
        o.attackDecay = 0x00;
        o.sustainRelease = hostOn ? std::uint8_t { 0xf0 } : std::uint8_t { 0 };
    }
    e.setHost (h);
    Recorder rec;
    e.noteOn (0, prog, policy, false, rec);
    for (int i = 0; i < ticksBefore; ++i)
        e.runTick (rec);
    int rate[3] { 0, 0, 0 };
    for (const auto& w : rec.envWrites)
        rate[w.osc] = w.sr & 15;
    const std::size_t mark = rec.envWrites.size();
    e.noteOff (e.nextTickCycle() - 1, rec);
    for (int i = 0; i < ticksAfter && e.anyWaveLaneRunning() && rec.envWrites.size() < 100000; ++i)
        e.runTick (rec);
    EngineRun r;
    for (std::size_t i = mark; i < rec.envWrites.size(); ++i)
    {
        const auto& w = rec.envWrites[i];
        const int nib = w.sr & 15;
        if (nib != rate[w.osc])
            ++r.changes[w.osc];
        rate[w.osc] = nib;
        r.maxRelease[w.osc] = std::max (r.maxRelease[w.osc], nib);
    }
    for (int n = 0; n < 3; ++n)
        r.touched[n] = rec.touched[n];
    return r;
}

/** A random table text: wave lanes with adsr, pitch, wave and gate rows, labels, jumps, repeats, ends, ticks, release
    labels in some lanes only, sometimes a restart section with firstwave (the reviewer's generator). */
std::string randomTable (std::mt19937& rng)
{
    auto pick = [&] (int n) { return static_cast<int> (rng() % static_cast<unsigned> (n)); };
    std::string t = "bside-table 1\n";
    if (pick (4) == 0)
        t += "[restart]\nmode classic\nfirstwave pulse\n";
    const char* hex = "0123456789abcdef";
    for (int lane = 0; lane < 3; ++lane)
    {
        if (pick (10) < 3)
            continue;
        t += "[wave" + std::to_string (lane + 1) + "]\n";
        const int rows = 1 + pick (10);
        const int releaseRow = pick (2) == 0 ? pick (rows) : -1;
        auto label = [&] (int k) { return k == releaseRow ? std::string ("release") : "l" + std::to_string (k); };
        for (int r = 0; r < rows; ++r)
        {
            t += label (r) + ":\n";
            std::string row;
            const int cmds = 1 + pick (3);
            for (int c = 0; c < cmds; ++c)
            {
                if (! row.empty())
                    row += ", ";
                switch (pick (5))
                {
                    case 0:
                    case 1: row += std::string ("adsr 0 0 f ") + hex[pick (16)]; break;
                    case 2: row += "pitch +" + std::to_string (pick (12)); break;
                    case 3: row += "wave pulse+gate +0"; break;
                    default: row += pick (2) == 0 ? "gate off" : "gate on"; break;
                }
            }
            const int flow = pick (10);
            if (flow == 0)
                row += ", jump " + label (pick (rows));
            else if (flow == 1)
                row += ", repeat " + label (pick (rows)) + " " + std::to_string (1 + pick (4));
            else if (flow == 2 && r == rows - 1)
                row += ", end";
            else if (pick (3) == 0)
                row += " ticks " + std::to_string (pick (4));
            t += "    " + row + "\n";
        }
    }
    return t;
}
} // namespace

TEST_CASE ("table tail: never below what the real engine writes after a note-off (random tables, fixed seed)", "[bside][table][tail][slow]")
{
    using vs::bside::engine::RestartPolicy;
    std::mt19937 rng (20261128u);
    int accepted = 0, underCount = 0, underRelease = 0, missedRows = 0;
    for (int iter = 0; iter < kFuzzTables; ++iter)
    {
        const std::string text = randomTable (rng);
        const auto r = readTable (text);
        if (! r.ok)
            continue;
        ++accepted;
        const auto tail = tableTail (r.program);
        // writes and gates: with every host oscillator off, an oscillator the engine writes is one whose lane has rows
        const auto quiet = runEngine (r.program, 1, 64, RestartPolicy::clean, false);
        for (int n = 0; n < 3; ++n)
            if (quiet.touched[n] && ! tail.wave[n].hasRows)
                ++missedRows;
        for (int before : { 0, 1, 2, 3, 5, 8, 13, 30 })
            for (auto policy : { RestartPolicy::clean, RestartPolicy::authentic })
            {
                const auto run = runEngine (r.program, before, 70000, policy, true);
                for (int n = 0; n < 3; ++n)
                {
                    const auto& l = tail.wave[n];
                    if (run.maxRelease[n] > std::max<int> (l.maxRelease, 0) && r.program.lanes[n].numRows > 0)
                        ++underRelease;
                    if (! l.ratesRecur && run.changes[n] > l.adsrAfterNoteOff && underCount++ < 4)
                        std::printf ("UNDERCOUNT lane %d: engine %d, analysis %d, ticks before the note-off %d\n%s\n", n + 1, run.changes[n],
                                     l.adsrAfterNoteOff, before, text.c_str());
                }
            }
    }
    INFO ("accepted " << accepted << "; undercounted changes " << underCount << "; undercounted release " << underRelease << "; missed rows " << missedRows);
    CHECK (accepted > kFuzzTables / 2);
    CHECK (underRelease == 0);
    CHECK (underCount == 0);
    CHECK (missedRows == 0);
}
