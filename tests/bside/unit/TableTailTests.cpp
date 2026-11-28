// The reported tail's per-table quantities (docs/architecture.md 8.23, "Per table, computed once"; program/TableTail.h):
// the largest adsr release per wave lane, the adsr writes (changes of rate) after the note-off, "rates recur", "writes a
// waveform", the bound on the work, and the word they are published in.

#include "bside/program/TableReader.h"
#include "bside/program/TableTail.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>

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
    CHECK_FALSE (t.wave[2].writesWave); // a pitch only: the oscillator follows its parameter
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
    t.wave[0] = { 15, 255, true, false };
    t.wave[1] = { -1, 0, false, true };
    t.wave[2] = { 0, 7, false, false };
    const auto u = unpackTableTail (packTableTail (t));
    for (int n = 0; n < 3; ++n)
    {
        CHECK (u.wave[n].maxRelease == t.wave[n].maxRelease);
        CHECK (u.wave[n].adsrAfterNoteOff == t.wave[n].adsrAfterNoteOff);
        CHECK (u.wave[n].ratesRecur == t.wave[n].ratesRecur);
        CHECK (u.wave[n].writesWave == t.wave[n].writesWave);
    }
}
