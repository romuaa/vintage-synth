// The host mapping (source/bside/engine/HostMapping.h; docs/architecture.md 9.9.4.0): the pure function the editor's
// pictures compute with, hostInputsAtRest, equals what the processor's own voice gets, Part::hostInputsForVoice, bit for
// bit in every field, for a voice at rest (the smoothing settled, no glide, bend, wheel or unison detune).
//
// The two sides share hostInputs (Part::hostFor calls it); what this test compares is everything around it: the
// settled smoothed values (Part::followParams and Part::reset build them on their own) against continuousAtTarget, the
// part's pitch base at rest against the note, the note and velocity the voice passes, the index order of
// ContinuousValues against Part::Smoothed. A mutation it catches: two entries of continuousAtTarget swapped (osc2.pw and
// osc3.pw: "osc[1].pulseWidth" differs). The order of operations inside hostInputs is guarded by the bit dump
// (bside_render "[.bside-bitdump]", before and after a change).
#include <catch2/catch_test_macros.hpp>

#include "PartTestSupport.h"
#include "bside/engine/HostMapping.h"

#include <bit>
#include <type_traits>
#include <cstdint>
#include <random>
#include <sstream>
#include <string>

using namespace bs_part_test;
namespace engine = vs::bside::engine;

namespace
{
/** Every parameter of the part at a random value of its range (seeded mt19937, mapped by hand so the sets are the same
    with every standard library); every fourth set puts each value at its minimum or maximum instead. Unison is
    replaced by Poly or Solo: its voices are detuned by design, never at rest. */
bs::PartParams randomParams (std::mt19937& rng, bool edges)
{
    auto unit = [&rng] { return static_cast<double> (rng()) / 4294967296.0; };
    auto pickInt = [&] (int mn, int mx) {
        if (edges)
            return (rng() & 1u) != 0 ? mx : mn;
        return mn + static_cast<int> (rng() % static_cast<std::uint32_t> (mx - mn + 1));
    };
    auto pickFloat = [&] (float mn, float mx) {
        if (edges)
            return (rng() & 1u) != 0 ? mx : mn;
        return static_cast<float> (static_cast<double> (mn) + (static_cast<double> (mx) - static_cast<double> (mn)) * unit());
    };
    using namespace bs; // the label arrays of BS_PART_PARAMS
    bs::PartParams p;
#define BS_RAND_FLOAT(member, id, name, mn, mx, def, kind) p.member = pickFloat (mn, mx);
#define BS_RAND_INT(member, id, name, mn, mx, def, kind) p.member = pickInt (mn, mx);
#define BS_RAND_CHOICE(member, id, name, labels, def) p.member = pickInt (0, static_cast<int> (labels.size()) - 1);
    BS_PART_PARAMS (BS_RAND_FLOAT, BS_RAND_CHOICE, BS_RAND_INT)
#undef BS_RAND_FLOAT
#undef BS_RAND_INT
#undef BS_RAND_CHOICE
    if (p.assignMode == 1)
        p.assignMode = (rng() & 1u) != 0 ? 0 : 2;
    return p;
}

template <typename T>
bool sameBits (T a, T b)
{
    if constexpr (std::is_same_v<T, double>)
        return std::bit_cast<std::uint64_t> (a) == std::bit_cast<std::uint64_t> (b);
    else if constexpr (std::is_same_v<T, float>)
        return std::bit_cast<std::uint32_t> (a) == std::bit_cast<std::uint32_t> (b);
    else
        return a == b;
}

/** The fields of `a` and `b` that differ in any bit, by name with both values ("" when every field is identical). */
std::string differences (const engine::HostInputs& a, const engine::HostInputs& b)
{
    std::ostringstream out;
    out.precision (17);
    auto check = [&out] (const std::string& name, auto x, auto y) {
        if (! sameBits (x, y))
            out << name << ": " << +x << " vs " << +y << "\n";
    };
    for (int n = 0; n < 3; ++n)
    {
        const auto& x = a.osc[n];
        const auto& y = b.osc[n];
        const std::string o = "osc[" + std::to_string (n) + "].";
        check (o + "semitones", x.semitones, y.semitones);
        check (o + "enabled", x.enabled, y.enabled);
        check (o + "waveBits", x.waveBits, y.waveBits);
        check (o + "sync", x.sync, y.sync);
        check (o + "ring", x.ring, y.ring);
        check (o + "pulseWidth", x.pulseWidth, y.pulseWidth);
        check (o + "attackDecay", x.attackDecay, y.attackDecay);
        check (o + "sustainRelease", x.sustainRelease, y.sustainRelease);
    }
    check ("filter.cutoff", a.filter.cutoff, b.filter.cutoff);
    check ("filter.resonance", a.filter.resonance, b.filter.resonance);
    check ("filter.routing", a.filter.routing, b.filter.routing);
    check ("filter.mode", a.filter.mode, b.filter.mode);
    check ("filter.osc3Off", a.filter.osc3Off, b.filter.osc3Off);
    check ("filter.volume", a.filter.volume, b.filter.volume);
    check ("macro.pulseWidthOffset", a.macro.pulseWidthOffset, b.macro.pulseWidthOffset);
    check ("macro.cutoffOffset", a.macro.cutoffOffset, b.macro.cutoffOffset);
    check ("macro.sweepDepth", a.macro.sweepDepth, b.macro.sweepDepth);
    return out.str();
}
} // namespace

TEST_CASE ("Host mapping: hostInputsAtRest equals the voice's host inputs bit for bit, 1000 random parameter sets",
           "[bside][part][hostmapping]")
{
    std::mt19937 rng (0x9904u);
    Rig rig ({ 48000.0, 2 }, bs::PartParams {}, 512);
    int compared = 0;
    for (int set = 0; set < 1000; ++set)
    {
        const bs::PartParams p = randomParams (rng, set % 4 == 3);
        const int note = static_cast<int> (rng() % 128u);
        const float velocity = static_cast<float> (1 + rng() % 127u) / 127.0f;

        // a fresh part in the new parameters (reset: smoothing at its values, structure, allocator), one note, then
        // 10 ms: control points pass, the smoothing has nothing to move, no glide (the allocator was reset), no bend
        rig.set (p);
        rig.part->reset();
        rig.run (480, { on (0, note, velocity) });

        int voice = -1;
        for (int i = 0; i < bs::Part::kVoices; ++i)
            if (rig.part->getVoice (i).active && rig.part->getVoice (i).note == note)
                voice = i;
        INFO ("set " << set << ", note " << note << ", velocity " << velocity);
        REQUIRE (voice >= 0);

        const auto expected = engine::hostInputsAtRest (p, note, static_cast<double> (velocity));
        const auto actual = rig.part->hostInputsForVoice (voice);
        const auto diff = differences (expected, actual);
        INFO ("hostInputsAtRest vs hostInputsForVoice:\n" << diff);
        REQUIRE (diff.empty());
        ++compared;
    }
    CHECK (compared == 1000);
}
