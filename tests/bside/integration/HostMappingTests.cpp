// The host mapping (source/bside/engine/HostMapping.h; docs/architecture.md 9.9.4.0): the pure function the editor's
// pictures compute with, hostInputsAtRest, equals what the processor's own voice gets, Part::hostInputsForVoice, bit for
// bit in every field, for a voice at rest (the smoothing settled, no glide, bend or wheel; in Unison every voice, with
// unison.detune at 0).
//
// The two sides share hostInputs (Part::hostFor calls it); what this test compares is everything around it:
// - the settled smoothed values, all 17 (Part::continuousValues; Part::followParams builds its goals on its own),
//   against continuousAtTarget: catches two entries swapped (velVolume / vibratoRate, osc2.pw / osc3.pw) or one lost
//   (chip.variation zeroed), also in the values the mapping does not read;
// - the part's pitch base at rest against the note, plus the test detune in some sets (catches hostFor dropping it);
// - the note and velocity the voice passes (catches a wrong velocity: "filter.cutoff" differs);
// - non-finite float parameters (NaN, +Inf, -Inf) in some sets: both sides must turn them into the same values.
// The order of operations inside hostInputs is guarded by the bit dump (bside_render "[.bside-bitdump]", before and
// after a change).
#include <catch2/catch_test_macros.hpp>

#include "PartTestSupport.h"
#include "bside/engine/HostMapping.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <type_traits>

using namespace bs_part_test;
namespace engine = vs::bside::engine;

namespace
{
/** Every parameter of the part at a random value of its range (seeded mt19937, mapped by hand so the sets are the same
    with every standard library); every fourth set puts each value at its minimum or maximum instead. With `nonFinite`
    each float member is NaN, +Inf or -Inf with a chance of one in two. In Unison, unison.detune is 0 (its voices are
    detuned by design otherwise, never at rest). */
bs::PartParams randomParams (std::mt19937& rng, bool edges, bool nonFinite)
{
    auto unit = [&rng] { return static_cast<double> (rng()) / 4294967296.0; };
    auto pickInt = [&] (int mn, int mx) {
        if (edges)
            return (rng() & 1u) != 0 ? mx : mn;
        return mn + static_cast<int> (rng() % static_cast<std::uint32_t> (mx - mn + 1));
    };
    auto pickFloat = [&] (float mn, float mx) {
        if (nonFinite && (rng() & 1u) != 0)
        {
            const std::uint32_t k = rng() % 3u;
            return k == 0 ? std::numeric_limits<float>::quiet_NaN()
                          : (k == 1 ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity());
        }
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
        p.unisonDetune = 0.0f;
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
    int sets = 0, voicesCompared = 0, unisonSets = 0, nonFiniteSets = 0, detunedSets = 0;
    for (int set = 0; set < 1000; ++set)
    {
        const bool nonFinite = set % 5 == 4;
        const bs::PartParams p = randomParams (rng, set % 4 == 3, nonFinite);
        const int note = static_cast<int> (rng() % 128u);
        const float velocity = static_cast<float> (1 + rng() % 127u) / 127.0f;
        // the test detune in every seventh set: a pitch base other than the note, exactly note + detune at rest
        const double detune = set % 7 == 6 ? -2.0 + 4.0 * static_cast<double> (rng()) / 4294967296.0 : 0.0;
        const bool unison = p.assignMode == 1;
        unisonSets += unison ? 1 : 0;
        nonFiniteSets += nonFinite ? 1 : 0;
        detunedSets += detune < 0.0 || detune > 0.0 ? 1 : 0;

        // a fresh part in the new parameters (reset: smoothing at its values, structure, allocator), one note, then
        // 10 ms: control points pass and the smoothing settles at followParams' goals, no glide (the allocator was
        // reset), no bend or wheel
        rig.set (p);
        rig.part->setTestDetune (detune);
        rig.part->reset();
        rig.run (480, { on (0, note, velocity) });
        INFO ("set " << set << ", note " << note << ", velocity " << velocity << ", test detune " << detune
                     << (unison ? ", Unison" : "") << (nonFinite ? ", non-finite values" : ""));

        // the 17 settled values against continuousAtTarget, every one (also those the mapping does not read)
        const auto atTarget = engine::continuousAtTarget (p);
        const auto settled = rig.part->continuousValues();
        std::ostringstream cdiff;
        cdiff.precision (17);
        for (std::size_t k = 0; k < atTarget.v.size(); ++k)
            if (! sameBits (atTarget.v[k], settled.v[k]))
                cdiff << "continuous value " << k << ": " << atTarget.v[k] << " vs " << settled.v[k] << "\n";
        INFO ("continuousAtTarget vs Part::continuousValues:\n" << cdiff.str());
        REQUIRE (cdiff.str().empty());

        // every voice of the note (one, or the unison count)
        const auto expected = detune < 0.0 || detune > 0.0
                                  ? engine::hostInputs (p, atTarget, static_cast<double> (note) + detune, note, static_cast<double> (velocity))
                                  : engine::hostInputsAtRest (p, note, static_cast<double> (velocity));
        int voices = 0;
        for (int i = 0; i < bs::Part::kVoices; ++i)
        {
            if (! rig.part->getVoice (i).active || rig.part->getVoice (i).note != note)
                continue;
            ++voices;
            const auto diff = differences (expected, rig.part->hostInputsForVoice (i));
            INFO ("voice " << i << ", hostInputsAtRest vs hostInputsForVoice:\n" << diff);
            REQUIRE (diff.empty());
        }
        const int wantVoices = unison ? bs::map::kUnisonVoiceCounts[static_cast<std::size_t> (std::clamp (p.unisonVoices, 0, 3))] : 1;
        REQUIRE (voices == wantVoices);
        voicesCompared += voices;
        ++sets;
    }
    CHECK (sets == 1000);
    // coverage: the special cases really ran
    CHECK (unisonSets > 100);
    CHECK (nonFiniteSets == 200);
    CHECK (detunedSets > 100);
    CHECK (voicesCompared > 1500);
    std::printf ("host mapping: %d sets, %d voices compared (%d Unison sets, %d with non-finite values, %d with a test detune)\n",
                 sets, voicesCompared, unisonSets, nonFiniteSets, detunedSets);
}
