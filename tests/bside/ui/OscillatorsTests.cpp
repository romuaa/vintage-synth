// The Oscillators page (docs/architecture.md 9.9.3.1) and its two pictures: the oscillator scope (9.9.4.1, ChipScopeModel)
// and the loudness envelope (9.9.4.2, ChipEnvelopeModel), the tests 9.9.10 gives step E3.
//
// Every "picture equals the sound" test compares with a path the picture does not use:
//   (a) the scope chip's registers after the note-on against the processor's own voice at rest (bs::Part, the voice's
//       ChipVoice::chip()), every wave, both resolutions, both models and clocks;
//   (b) Triangle, Saw and Pulse without sync or ring against the contract's closed form, written from the contract's
//       formulas (the pitch-to-register rule of 8.4.6, the period 2^24 / F, the settling time of 4 periods of the
//       slowest oscillator, t_k = floor (k x 2 x period / 512), acc = acc0 + F x t mod 2^24 from the power-on value);
//   (c) combined waves against wave::shape (combined::fittedTables (model), bits, index) at the same accumulators (and
//       those accumulators against the closed form where nothing pulls the top bit down);
//   the envelope against the processor's voice at the same times after the note-on, and each segment's chip duration
//   against the nominal times of 8.7 (map::envNominalMs) within the rate periods' known spread.
// Then the page: the handles' gestures (secondary bindings, stepped values), the time labels, follow (an input's host
// write recomputes the picture, an unrelated write does not), the inactive rules, and the layout goldens (written by
// LayoutGoldenTests.cpp: golden/oscillators_*).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../../support/ui/NullGraphicsContext.h"
#include "../integration/PartTestSupport.h"
#include "BSideEditorRig.h"
#include "bside/chip/CombinedWaveforms.h"
#include "bside/chip/Waveforms.h"
#include "bside/engine/HostMapping.h"
#include "bside/params/PartMappings.h"
#include "bside/ui/OscillatorsPage.h"
#include "bside/ui/models/ChipEnvelopeModel.h"
#include "bside/ui/models/ChipScopeModel.h"

#include <chrono>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <random>

namespace
{
namespace chip = vs::bside::chip;
using bs::ui::model::ChipEnvelopeModel;
using bs::ui::model::ChipScopeModel;
using Catch::Approx;

constexpr std::uint32_t kClocks[2] { 985248u, 1022727u }; // the contract's Part::kClockHz, written out (8.4.2)

/** One oscillator's members of PartParams by index. */
struct Osc
{
    int *wave, *coarse, *attack, *decay, *sustain, *release, *sync, *ring;
    float *fine, *pw;
};
Osc oscOf (bs::PartParams& p, int n)
{
    switch (n)
    {
        case 0: return { &p.osc1Wave, &p.osc1Coarse, &p.osc1Attack, &p.osc1Decay, &p.osc1Sustain, &p.osc1Release, &p.osc1Sync, &p.osc1Ring, &p.osc1Fine, &p.osc1Pw };
        case 1: return { &p.osc2Wave, &p.osc2Coarse, &p.osc2Attack, &p.osc2Decay, &p.osc2Sustain, &p.osc2Release, &p.osc2Sync, &p.osc2Ring, &p.osc2Fine, &p.osc2Pw };
        default: return { &p.osc3Wave, &p.osc3Coarse, &p.osc3Attack, &p.osc3Decay, &p.osc3Sustain, &p.osc3Release, &p.osc3Sync, &p.osc3Ring, &p.osc3Fine, &p.osc3Pw };
    }
}

/** The processor's own voice for a held note 60 at velocity 1, at rest (a fresh part in these parameters, 100 ms of
    silence, the note, 10 ms: the smoothing has settled, no glide, bend or wheel). */
struct VoiceRig
{
    std::unique_ptr<bs_part_test::Rig> owned;
    bs_part_test::Rig& rig;
    int voice = -1;
    std::uint64_t noteOnCycle = 0;

    VoiceRig (const bs::PartParams& p, int clock) : owned (std::make_unique<bs_part_test::Rig> (bs_part_test::HostConfig { 48000.0, 2 }, p, 512, clock)), rig (*owned)
    {
        start();
    }
    /** The same on a part prepared once (its chip clock fixed): the new parameters, then Part::reset (structure,
        smoothing at the values, every voice idle and reset into the structure), as HostMappingTests.cpp does. */
    VoiceRig (bs_part_test::Rig& shared, const bs::PartParams& p) : rig (shared)
    {
        rig.set (p);
        rig.part->reset();
        start();
    }
    void start()
    {
        rig.run (4800);
        rig.run (1, { bs_part_test::on (0, 60, 1.0f) }, 1);
        for (int i = 0; i < bs::Part::kVoices; ++i)
            if (rig.part->getVoice (i).active)
                voice = i;
        REQUIRE (voice >= 0);
        const auto& e = rig.part->getVoice (voice).engine;
        noteOnCycle = e.nextTickCycle() - e.tickIndex() * e.tickPeriod(); // tick 0 runs at the note-on cycle
    }
    const chip::Chip& chip() const { return rig.part->getVoice (voice).chain.chip(); }

    /** The voice's envelope n at `cycles` after the note-on: rendered in small blocks up to the last sample boundary
        before it, then a copy of the voice's chip advanced the remaining cycles (no write happens in between at rest). */
    std::optional<int> envelopeAt (int n, std::uint64_t cycles)
    {
        const std::uint64_t target = noteOnCycle + cycles;
        if (target < chip().cycle())
            return std::nullopt; // already rendered past (the first cycles after the note-on)
        while (chip().cycle() + 64 < target)
            rig.run (static_cast<int> (std::clamp<std::uint64_t> ((target - chip().cycle()) / 32, 1, 512)), {}, 512);
        REQUIRE (chip().cycle() <= target);
        chip::Chip copy = chip();
        copy.advanceCycles (target - copy.cycle());
        return copy.envelope (n);
    }
};

/** A parameter set that exercises the mapping: wave `w` on oscillator n, the others in other waves, tuning, widths,
    the pulse width offset and envelope bytes that differ per oscillator. `variant` changes the sources' settings. */
bs::PartParams mappingParams (int n, int w, int resolution, int model, int variant)
{
    bs::PartParams p;
    p.chipResolution = resolution;
    p.chipModel = model;
    p.macroPwOffset = variant % 2 == 0 ? -13.7f : 21.3f;
    for (int k = 0; k < 3; ++k)
    {
        auto o = oscOf (p, k);
        *o.wave = (w + 2 * k + variant) % 9;
        *o.coarse = (k * 7 + variant * 5) % 49 - 24;
        *o.fine = -63.3f + 41.9f * static_cast<float> (k + variant);
        *o.pw = 12.5f + 23.1f * static_cast<float> (k);
        *o.attack = (3 + k + variant) % 16;
        *o.decay = (7 + 2 * k) % 16;
        *o.sustain = (11 + k * 3 + variant) % 16;
        *o.release = (5 + k) % 16;
        *o.sync = (variant + k) % 3 == 0 ? 1 : 0;
        *o.ring = (variant + k) % 2 == 0 ? 1 : 0;
    }
    *oscOf (p, n).wave = w;
    return p;
}

// ---- The contract's formulas, written from the specification (not from the model) ----

/** 8.4.6: the frequency register of `semitones` (Authentic: rounded half up, 1 ... 65535; Smooth: up to 12 kHz). */
double registerFor (double semitones, std::uint32_t clockHz, bool authentic)
{
    const double hz = 440.0 * std::exp2 ((semitones - 69.0) / 12.0);
    const double reg = hz * 16777216.0 / static_cast<double> (clockHz);
    if (authentic)
        return std::clamp (std::floor (reg + 0.5), 1.0, 65535.0);
    return std::clamp (reg, 0.0, std::min (12000.0 * 16777216.0 / static_cast<double> (clockHz), 524287.0));
}
/** The chip's increment (32.32) for that register (Authentic: whole; Smooth: rounded to the 32-bit fraction). */
std::uint64_t incrementFor (double reg, bool authentic)
{
    if (authentic)
        return static_cast<std::uint64_t> (reg) << 32;
    return static_cast<std::uint64_t> (std::llround (reg * 4294967296.0));
}
/** Oscillator n's pitch at rest for note 60 (base + coarse + fine, as the host mapping adds them). */
double semitonesOf (bs::PartParams& p, int n)
{
    auto o = oscOf (p, n);
    return 60.0 + static_cast<double> (*o.coarse) + static_cast<double> (bs::map::fineSemitones (*o.fine));
}
/** The 12-bit pulse width the chip compares with: width + offset, clamped, Authentic rounded half up, Smooth floored. */
std::uint16_t pulseWidthFor (bs::PartParams& p, int n, bool authentic)
{
    const double v = std::clamp (static_cast<double> (bs::map::pulseWidthRegister (*oscOf (p, n).pw))
                                     + static_cast<double> (bs::map::pwOffsetRegister (p.macroPwOffset)),
                                 0.0, 4095.0);
    return static_cast<std::uint16_t> (authentic ? std::floor (v + 0.5) : std::floor (static_cast<float> (v)));
}

/** An envelope level of the picture as the chip's counter (level = counter / 255). */
int counterOf (float level) { return static_cast<int> (std::lround (level * 255.0f)); }
bool sameFloat (float a, float b) { return std::memcmp (&a, &b, sizeof (float)) == 0; }
template <std::size_t N>
bool sameFloats (const std::array<float, N>& a, const std::array<float, N>& b) { return std::memcmp (a.data(), b.data(), N * sizeof (float)) == 0; }

constexpr std::uint64_t kPhaseMask = (std::uint64_t { 1 } << 56) - 1;
constexpr std::uint64_t kPowerOnPhase = std::uint64_t { 0x555555 } << 32;

/** The closed form: oscillator phase (56 bits) `cycles` after the note-on from the power-on accumulator. */
std::uint32_t accAfter (std::uint64_t inc, std::uint64_t cycles) { return static_cast<std::uint32_t> (((kPowerOnPhase + inc * cycles) & kPhaseMask) >> 32); }

struct Expected
{
    std::uint64_t settle = 0;
    std::array<std::uint64_t, 512> at {}; // cycles after the note-on of read k
};
/** Settling: 4 periods (2^24 / F each) of the slowest oscillator with a frequency, rounded up; reads every 2 periods / 512. */
Expected timesFor (std::uint64_t incN, std::uint64_t slowestInc)
{
    Expected e;
    e.settle = (4 * (std::uint64_t { 1 } << 56) + slowestInc - 1) / slowestInc;
    for (int k = 0; k < 512; ++k)
        e.at[static_cast<size_t> (k)] = e.settle + static_cast<std::uint64_t> (std::floor (static_cast<long double> (k) * 2.0L * 72057594037927936.0L / 512.0L / static_cast<long double> (incN)));
    return e;
}
} // namespace

// =================================================================================================
// Oscillator scope (9.9.4.1)
// =================================================================================================

TEST_CASE ("Oscillator scope (a): the scope chip's registers after the note-on equal the processor's voice at rest, every wave, both resolutions", "[bside][ui][oscillators][scope]")
{
    int compared = 0;
    for (int clock = 0; clock < 2; ++clock)
        for (int resolution = 0; resolution < 2; ++resolution)
            for (int w = 0; w < 9; ++w)
            {
                const int n = (w + clock) % 3;
                const int model = (w + resolution) % 2;
                const auto p = mappingParams (n, w, resolution, model, w + clock);
                ChipScopeModel scope;
                scope.update (p, kClocks[clock], n);
                VoiceRig voice (p, clock);
                const auto& s = scope.noteOnState();
                const auto& c = voice.chip();
                INFO ("clock " << clock << ", resolution " << resolution << ", model " << model << ", wave " << w << " on oscillator " << n + 1);
                for (int k = 0; k < 3; ++k)
                {
                    INFO ("oscillator " << k + 1);
                    CHECK (s.osc[static_cast<size_t> (k)].increment == c.increment (k)); // frequency, with its rounding and limits
                    CHECK (s.osc[static_cast<size_t> (k)].pulseWidth == c.pulseWidth (k)); // pulse width with the offset
                    for (int r = 0; r < chip::reg::oscStride; ++r)
                    {
                        const auto address = static_cast<std::uint8_t> (k * chip::reg::oscStride + r);
                        INFO ("register " << int (address));
                        CHECK (s.registers[address] == c.registerValue (address)); // frequency, width, control, envelope bytes
                    }
                }
                const float voicePw = c.pulseWidthSmooth (n), scopePw = scope.pulseWidth();
                CHECK (std::memcmp (&voicePw, &scopePw, sizeof (float)) == 0); // Smooth: the continuous width
                ++compared;
            }
    CHECK (compared == 36);
}

TEST_CASE ("Oscillator scope (b): Triangle, Saw and Pulse without sync or ring equal the closed form from the register", "[bside][ui][oscillators][scope]")
{
    int cases = 0;
    for (int resolution = 0; resolution < 2; ++resolution)
        for (int model = 0; model < 2; ++model)
            for (int w : { 1, 2, 3 })
                for (int pitch = 0; pitch < 4; ++pitch)
                {
                    const bool authentic = resolution == 1;
                    const int clock = (pitch + model) % 2;
                    bs::PartParams p;
                    p.chipResolution = resolution;
                    p.chipModel = model;
                    p.macroPwOffset = -7.3f;
                    p.osc1Wave = w;
                    p.osc1Coarse = std::array<int, 4> { -24, 0, 12, 24 }[static_cast<size_t> (pitch)];
                    p.osc1Fine = std::array<float, 4> { 37.0f, 0.0f, -81.4f, 99.0f }[static_cast<size_t> (pitch)];
                    p.osc1Pw = 31.0f;
                    // In two of the pitches a slower oscillator 2 plays (Saw, two octaves lower): the settling time is its.
                    const bool slowerSource = pitch % 2 == 1;
                    p.osc2Wave = slowerSource ? 2 : 0;
                    p.osc2Coarse = -24;
                    p.osc2Fine = -50.0f;

                    // the expectation, from the contract
                    const std::uint64_t inc = incrementFor (registerFor (semitonesOf (p, 0), kClocks[clock], authentic), authentic);
                    std::uint64_t slowest = inc;
                    if (slowerSource)
                        slowest = std::min (slowest, incrementFor (registerFor (semitonesOf (p, 1), kClocks[clock], authentic), authentic));
                    const auto e = timesFor (inc, slowest);
                    const std::uint16_t pw = pulseWidthFor (p, 0, authentic);

                    ChipScopeModel scope;
                    scope.update (p, kClocks[clock], 0);
                    INFO ("resolution " << resolution << ", model " << model << ", wave " << w << ", pitch " << pitch << " (clock " << clock << ")");
                    REQUIRE (scope.increment() == inc);
                    REQUIRE (scope.settleCycles() == e.settle);
                    int mismatches = 0, highs = 0;
                    for (int k = 0; k < ChipScopeModel::kPoints; ++k)
                    {
                        const auto i = static_cast<size_t> (k);
                        const std::uint32_t acc = accAfter (inc, e.at[i]);
                        const auto index = static_cast<std::uint16_t> ((acc >> 12) & 0xfffu);
                        std::uint16_t want = 0;
                        if (w == 1)
                            want = chip::wave::triangle (index);
                        else if (w == 2)
                            want = chip::wave::saw (index);
                        else // the pulse rule: high while bits 23..12 of the accumulator one cycle earlier are >= the width
                            want = ((accAfter (inc, e.at[i] - 1) >> 12) & 0xfffu) >= pw ? std::uint16_t { 0xfff } : std::uint16_t { 0 };
                        highs += want == 0xfff ? 1 : 0;
                        if (scope.outputs()[i] != want && ++mismatches <= 3)
                            FAIL_CHECK ("read " << k << ": " << scope.outputs()[i] << ", the closed form says " << want);
                    }
                    CHECK (mismatches == 0);
                    if (w == 3)
                        CHECK ((highs > 100 && highs < 412)); // a real pulse at about 31 % - 7.3 %, not a flat line
                    ++cases;
                }
    CHECK (cases == 48);
}

TEST_CASE ("Oscillator scope (c): combined waves equal the model's tables at the same accumulators, both models", "[bside][ui][oscillators][scope]")
{
    for (int resolution = 0; resolution < 2; ++resolution)
        for (int model = 0; model < 2; ++model)
            for (int w : { 5, 6, 7, 8 })
            {
                const bool authentic = resolution == 1;
                const auto chipModel = model == 0 ? chip::Model::A : chip::Model::B;
                bs::PartParams p;
                p.chipResolution = resolution;
                p.chipModel = model;
                p.osc1Wave = 0; // oscillator 2 alone: its own period is the settling time's
                p.osc2Wave = w;
                p.osc2Coarse = -5 + 3 * w;
                p.osc2Fine = 13.0f;
                p.osc2Pw = 62.0f;
                const std::uint8_t bits = static_cast<std::uint8_t> (vs::bside::engine::hostmap_detail::kWaveBits[static_cast<size_t> (w)] >> 4);
                const bool withPulse = (bits & chip::wave::kPulse) != 0;
                // Model A pulls the top bit of a combination with the saw down (8.15.2 (c) step 4): its accumulators are
                // not the closed form, and the test takes the chip's own (the contract: "at the same accumulators").
                const bool pulled = chipModel == chip::Model::A && (bits & chip::wave::kSaw) != 0;
                const std::uint64_t inc = incrementFor (registerFor (semitonesOf (p, 1), kClocks[0], authentic), authentic);
                const auto e = timesFor (inc, inc);
                const std::uint16_t pw = pulseWidthFor (p, 1, authentic);

                ChipScopeModel scope;
                scope.update (p, kClocks[0], 1);
                INFO ("resolution " << resolution << ", model " << model << ", wave " << w);
                REQUIRE (scope.increment() == inc);
                const auto& tables = chip::combined::fittedTables (chipModel);
                int mismatches = 0, distinct = 0;
                std::uint16_t last = 0xffff;
                for (int k = 0; k < ChipScopeModel::kPoints; ++k)
                {
                    const auto i = static_cast<size_t> (k);
                    if (! pulled)
                    {
                        CHECK (scope.accumulatorAt (k) == accAfter (inc, e.at[i]));
                        CHECK (scope.accumulatorBefore (k) == accAfter (inc, e.at[i] - 1));
                    }
                    const std::uint32_t acc = scope.accumulatorAt (k);
                    const auto index = chip::wave::index (acc, static_cast<std::uint8_t> (bits << 4), 0);
                    std::uint16_t want = chip::wave::shape (tables, bits, index, 0);
                    if (withPulse && ((scope.accumulatorBefore (k) >> 12) & 0xfffu) < pw)
                        want = 0;
                    distinct += want != last ? 1 : 0;
                    last = want;
                    if (scope.outputs()[i] != want && ++mismatches <= 3)
                        FAIL_CHECK ("read " << k << ": " << scope.outputs()[i] << ", the table says " << want);
                }
                CHECK (mismatches == 0);
                // The shape moves (combined waves are quiet but not flat), except Model A's Saw+Pulse and Tri+Saw+Pulse: the
                // pull-down keeps the accumulator in its lower half, where those tables give silence (the chip's own sound).
                if (! (pulled && withPulse))
                    CHECK (distinct > 8);
            }
}

TEST_CASE ("Oscillator scope: noise is the same picture every time; Off reads a held output; sync restarts the wave", "[bside][ui][oscillators][scope]")
{
    bs::PartParams p;
    p.osc1Wave = 4; // Noise
    ChipScopeModel a, b;
    a.update (p, kClocks[0], 0);
    b.update (p, kClocks[0], 0);
    a.update (p, kClocks[0], 0); // a second computation on the same model starts from power-on again
    CHECK (a.outputs() == b.outputs());
    int changes = 0;
    for (int k = 1; k < ChipScopeModel::kPoints; ++k)
        changes += a.outputs()[static_cast<size_t> (k)] != a.outputs()[static_cast<size_t> (k - 1)] ? 1 : 0;
    CHECK (changes > 16); // a noise shift at every rise of accumulator bit 19: 16 per period, 32 in the picture

    // Off and nobody's source: no frequency, 512 reads of the same held output.
    ChipScopeModel off;
    off.update (bs::PartParams {}, kClocks[0], 2);
    CHECK (off.increment() == 0);
    for (int k = 0; k < ChipScopeModel::kPoints; ++k)
        CHECK (off.outputs()[static_cast<size_t> (k)] == off.outputs()[0]);

    // Off but the sync source of an active oscillator: the engine gives it its frequency, so it is read over its period.
    bs::PartParams s;
    s.osc1Wave = 2;
    s.osc1Sync = 1; // oscillator 1 synced to oscillator 3
    s.osc3Coarse = -5;
    ChipScopeModel source;
    source.update (s, kClocks[0], 2);
    CHECK (source.increment() > 0);

    // Saw synced to a slower oscillator 3: the reads hold the sync resets (a jump down that the free saw does not have).
    s.osc1Coarse = 7;
    ChipScopeModel synced, free;
    synced.update (s, kClocks[0], 0);
    s.osc1Sync = 0;
    free.update (s, kClocks[0], 0);
    CHECK (synced.increment() == free.increment());
    CHECK (synced.outputs() != free.outputs());
}

namespace
{
/** The scope against the processor's own voice: the voice's chip (rendered by the part up to the note-on), stepped one
    cycle at a time with the normative stepCycle (the scope uses the advanceCycles fast path), read at the scope's own
    times after the voice's note-on. Then the part's real render is carried on to the last read, and its chip, stepped to
    the same cycle, must be in the same state (nothing wrote to it meanwhile: at rest a tick writes nothing). */
struct ScopeVsVoice
{
    int mismatches = 0, firstBad = -1, maxDiff = 0;
    bool comparable = true, sameStateAfterRender = true;
};

ScopeVsVoice scopeAgainstVoice (bs_part_test::Rig& part, const bs::PartParams& p, int n)
{
    ScopeVsVoice r;
    ChipScopeModel scope;
    scope.update (p, kClocks[part.clock], n);
    VoiceRig voice (part, p);
    chip::Chip c = voice.chip();
    const std::uint64_t first = voice.noteOnCycle + scope.settleCycles();
    if (c.cycle() > first)
    {
        r.comparable = false; // rendered past the first read (a settling time shorter than one host sample)
        return r;
    }
    while (c.cycle() < first)
        c.stepCycle();
    std::uint64_t at = first;
    for (int k = 0; k < ChipScopeModel::kPoints; ++k)
    {
        const std::uint64_t target = first + scope.readOffset (k);
        for (; at < target; ++at)
            c.stepCycle();
        const int got = c.output (n), want = scope.outputs()[static_cast<size_t> (k)];
        if (got != want)
        {
            if (r.firstBad < 0)
                r.firstBad = k;
            ++r.mismatches;
            r.maxDiff = std::max (r.maxDiff, std::abs (got - want));
        }
    }
    while (voice.chip().cycle() + 64 < at)
        voice.rig.run (static_cast<int> (std::clamp<std::uint64_t> ((at - voice.chip().cycle()) / 32, 1, 512)), {}, 512);
    chip::Chip v = voice.chip();
    if (v.cycle() <= c.cycle())
    {
        while (v.cycle() < c.cycle())
            v.stepCycle();
        r.sameStateAfterRender = v.state() == c.state();
    }
    return r;
}

/** Random parameters (seeded): every wave, sync and ring at random, widths at 0, 100 or anywhere, the offset at random. */
bs::PartParams randomScopeParams (std::mt19937& rng, int n, int w, int model, int resolution)
{
    auto pick = [&rng] (int lo, int hi) { return std::uniform_int_distribution<int> (lo, hi) (rng); };
    auto pickf = [&rng] (float lo, float hi) { return std::uniform_real_distribution<float> (lo, hi) (rng); };
    bs::PartParams p;
    p.chipModel = model;
    p.chipResolution = resolution;
    p.macroPwOffset = pick (0, 3) == 0 ? 0.0f : pickf (-50.0f, 50.0f);
    for (int k = 0; k < 3; ++k)
    {
        auto o = oscOf (p, k);
        *o.wave = pick (0, 8);
        *o.coarse = pick (-24, 24);
        *o.fine = pick (0, 2) == 0 ? 0.0f : pickf (-100.0f, 100.0f);
        const int pwKind = pick (0, 4);
        *o.pw = pwKind == 0 ? 0.0f : (pwKind == 1 ? 100.0f : pickf (0.0f, 100.0f));
        *o.sync = pick (0, 1);
        *o.ring = pick (0, 1);
    }
    *oscOf (p, n).wave = w;
    return p;
}
} // namespace

TEST_CASE ("Oscillator scope: the samples equal the processor voice's chip stepped cycle by cycle (sync, ring, both models), random sets", "[bside][ui][oscillators][scope][slow]")
{
    std::mt19937 rng (12345);
    bs_part_test::Rig parts[2] { { { 48000.0, 2 }, bs::PartParams {}, 512, 0 }, { { 48000.0, 2 }, bs::PartParams {}, 512, 1 } };
    int cases = 0, bad = 0, notComparable = 0, stateDiffs = 0, withSync = 0, withRing = 0;
    for (int clock = 0; clock < 2; ++clock)
        for (int resolution = 0; resolution < 2; ++resolution)
            for (int model = 0; model < 2; ++model)
                for (int n = 0; n < 3; ++n)
                    for (int w = 0; w < 9; ++w)
                        for (int variant = 0; variant < 2; ++variant)
                        {
                            auto p = randomScopeParams (rng, n, w, model, resolution);
                            auto o = oscOf (p, n);
                            withSync += *o.sync;
                            withRing += *o.ring;
                            const auto r = scopeAgainstVoice (parts[clock], p, n);
                            ++cases;
                            if (! r.comparable)
                            {
                                ++notComparable;
                                continue;
                            }
                            stateDiffs += r.sameStateAfterRender ? 0 : 1;
                            if (r.mismatches > 0 && ++bad <= 6)
                                FAIL_CHECK ("clock " << clock << ", resolution " << resolution << ", model " << model << ", oscillator " << n + 1 << ", wave " << w
                                                     << ": " << r.mismatches << " reads differ, the first " << r.firstBad << ", by up to " << r.maxDiff << " | waves "
                                                     << p.osc1Wave << p.osc2Wave << p.osc3Wave << " sync " << p.osc1Sync << p.osc2Sync << p.osc3Sync << " ring "
                                                     << p.osc1Ring << p.osc2Ring << p.osc3Ring);
                        }
    std::printf ("scope against the voice: %d sets, %d differ, %d not comparable, %d state differences after the render\n", cases, bad, notComparable, stateDiffs);
    CHECK (bad == 0);
    CHECK (stateDiffs == 0);
    CHECK (notComparable < cases / 20);
    CHECK (withSync > 50); // the sweep covers sync and ring on the drawn oscillator
    CHECK (withRing > 50);
}

TEST_CASE ("Oscillator scope: edge sets against the voice (widths at the ends, sync to a faster and a slower source, ring by every wave, every restart policy)", "[bside][ui][oscillators][scope]")
{
    int bad = 0, total = 0;
    bs_part_test::Rig parts[2] { { { 48000.0, 2 }, bs::PartParams {}, 512, 0 }, { { 48000.0, 2 }, bs::PartParams {}, 512, 1 } };
    for (int policy = 0; policy < 3; ++policy)
        for (int model = 0; model < 2; ++model)
            for (int srcWave = 0; srcWave < 9; ++srcWave)
                for (int edge = 0; edge < 4; ++edge)
                {
                    bs::PartParams p;
                    p.restartPolicy = policy;
                    p.chipModel = model;
                    p.osc1Wave = edge < 2 ? 3 : 1; // Pulse, or Triangle (ring)
                    p.osc1Pw = edge == 0 ? 0.0f : 100.0f;
                    p.macroPwOffset = edge == 0 ? -50.0f : 50.0f;
                    p.osc1Sync = edge % 2;
                    p.osc1Ring = edge >= 2 ? 1 : 0;
                    p.osc3Wave = srcWave;
                    p.osc3Coarse = edge == 1 ? 7 : -5;
                    const auto r = scopeAgainstVoice (parts[model], p, 0);
                    ++total;
                    if ((! r.comparable || r.mismatches != 0 || ! r.sameStateAfterRender) && ++bad <= 6)
                        FAIL_CHECK ("policy " << policy << ", model " << model << ", source wave " << srcWave << ", edge " << edge << ": " << r.mismatches
                                              << " reads differ" << (r.comparable ? "" : " (not comparable)"));
                }
    CHECK (bad == 0);
    CHECK (total == 216);
}

// =================================================================================================
// Loudness envelope (9.9.4.2)
// =================================================================================================

TEST_CASE ("Loudness envelope: the drawn levels equal the processor's voice at the same times after the note-on", "[bside][ui][oscillators][envelope]")
{
    struct Settings
    {
        int a, d, s, r, osc;
    };
    for (const auto& set : { Settings { 3, 5, 8, 4, 0 }, Settings { 0, 9, 0, 2, 1 }, Settings { 6, 2, 12, 7, 2 }, Settings { 1, 1, 15, 1, 0 },
                             Settings { 9, 8, 4, 9, 1 } })
    {
        bs::PartParams p;
        p.restartPolicy = 0; // Clean, as the picture's run
        p.chipModel = set.osc % 2;
        for (int k = 0; k < 3; ++k)
            *oscOf (p, k).wave = 0;
        auto o = oscOf (p, set.osc);
        *o.wave = 2;
        *o.attack = set.a;
        *o.decay = set.d;
        *o.sustain = set.s;
        *o.release = set.r;
        ChipEnvelopeModel env;
        env.update (p, set.osc);
        INFO ("attack " << set.a << ", decay " << set.d << ", sustain " << set.s << ", release " << set.r << ", oscillator " << set.osc + 1);
        CHECK (env.counterBeforeNoteOn() == 0);
        const auto& seg = env.segments();
        const auto& shape = env.shape();
        REQUIRE (seg.decayReached);
        REQUIRE (seg.releaseReached);
        // the drawn levels at the segment ends
        CHECK (counterOf (shape.attack[0]) == 0);
        CHECK (counterOf (shape.attack[256]) == 255);
        CHECK (counterOf (shape.decay[256]) == set.s * 17);
        CHECK (sameFloat (shape.sustain, shape.decay[256]));
        CHECK (sameFloat (shape.release[0], shape.decay[256]));
        CHECK (counterOf (shape.release[256]) == 0);

        // the processor's voice, at the same times after its note-on: every attack and decay point
        VoiceRig voice (p, 0);
        int mismatches = 0, skipped = 0;
        for (int i = 0; i <= 256; i += 8)
        {
            const auto t = seg.attackEnd * static_cast<std::uint64_t> (i) / 256;
            const auto got = voice.envelopeAt (set.osc, t);
            if (! got.has_value())
            {
                ++skipped; // the first cycles after the note-on, already rendered
                continue;
            }
            if (*got != counterOf (shape.attack[static_cast<size_t> (i)]) && ++mismatches <= 3)
                FAIL_CHECK ("attack point " << i << " at " << t << " cycles: voice " << *got << ", drawn " << shape.attack[static_cast<size_t> (i)] * 255.0f);
        }
        for (int i = 0; i <= 256; i += 8)
        {
            const auto t = seg.attackEnd + (seg.decayEnd - seg.attackEnd) * static_cast<std::uint64_t> (i) / 256;
            const auto got = voice.envelopeAt (set.osc, t);
            REQUIRE (got.has_value());
            if (*got != counterOf (shape.decay[static_cast<size_t> (i)]) && ++mismatches <= 3)
                FAIL_CHECK ("decay point " << i << " at " << t << " cycles: voice " << *got << ", drawn " << shape.decay[static_cast<size_t> (i)] * 255.0f);
        }
        CHECK (mismatches == 0);
        CHECK (skipped <= 1); // the segment ends (points 256) are among the points compared
    }
}

TEST_CASE ("Loudness envelope: each segment's chip duration lies within the known spread of the nominal times", "[bside][ui][oscillators][envelope]")
{
    // From 8.15.4: a counter step every rate period (kRatePeriods, cycles); the attack is 255 steps, a decay or release
    // from full level 756 periods (the exponential divider); the nominal times of 8.7 are 2 ms ... 8 s (x 3 for decay and
    // release). Against them the rate periods run 1 % ... 16 % long at the 50 Hz system's clock (setting 0's 9 cycles
    // per step is the outlier): the known spread is -5 % ... +20 %. The segments are also within a few periods of the
    // exact step counts (the pipelines add a few cycles; Clean cleared the rate counter at the note-on).
    for (int s = 0; s < 16; ++s)
    {
        INFO ("setting " << s);
        const double clock = 985248.0;
        const double period = chip::kRatePeriods[static_cast<size_t> (s)];
        bs::PartParams p;
        p.osc1Wave = 1;
        p.osc1Attack = s;
        p.osc1Decay = s;
        p.osc1Sustain = 0;
        p.osc1Release = 0;
        ChipEnvelopeModel full;
        full.update (p, 0);
        const auto& seg = full.segments();
        REQUIRE (full.clockHz() == 985248u);
        // the decay alone (after attack 0), so that the attack's 8 s and the decay's 24 s stay inside the 24 s gate cap
        p.osc1Attack = 0;
        ChipEnvelopeModel decayOnly;
        decayOnly.update (p, 0);
        const auto& dseg = decayOnly.segments();
        CHECK (dseg.decayReached);
        const double attackMs = static_cast<double> (seg.attackEnd) / clock * 1000.0;
        const double decayMs = static_cast<double> (dseg.decayEnd - dseg.attackEnd) / clock * 1000.0;
        const double nominalA = bs::map::envNominalMs (bs::map::EnvStage::Attack, s), nominalD = bs::map::envNominalMs (bs::map::EnvStage::Decay, s);
        CHECK (attackMs / nominalA > 0.95);
        CHECK (attackMs / nominalA < 1.20);
        CHECK (decayMs / nominalD > 0.95);
        CHECK (decayMs / nominalD < 1.20);
        CHECK (static_cast<double> (seg.attackEnd) >= 254.0 * period);
        CHECK (static_cast<double> (seg.attackEnd) <= 256.0 * period + 16.0);
        CHECK (static_cast<double> (dseg.decayEnd - dseg.attackEnd) >= 755.0 * period);
        CHECK (static_cast<double> (dseg.decayEnd - dseg.attackEnd) <= 757.0 * period + 16.0);

        p.osc1Sustain = 15;
        p.osc1Release = s;
        ChipEnvelopeModel rel;
        rel.update (p, 0);
        const auto& r = rel.segments();
        const double releaseMs = static_cast<double> (r.releaseEnd - r.gateOff) / clock * 1000.0;
        const double nominalR = bs::map::envNominalMs (bs::map::EnvStage::Release, s);
        CHECK (r.decayEnd - r.attackEnd < 8); // sustain 15 holds the full level: no decay
        CHECK (releaseMs / nominalR > 0.95);
        CHECK (releaseMs / nominalR < 1.20 + 32768.0 / clock * 1000.0 / nominalR); // + one turn of the rate counter at the change of rate
        CHECK (counterOf (rel.shape().release[0]) == 255);
    }
}

TEST_CASE ("Loudness envelope: the release from the gate-off follows the processor's voice within the rate counter's phase", "[bside][ui][oscillators][envelope]")
{
    // The picture clears the gate the cycle the decay reaches the sustain level; a voice's note-off falls on a sample. In
    // between both hold the sustain level and only the rate counter's phase differs, so the release from the voice's
    // note-off is the picture's within one rate period of the decay plus one of the release (release >= decay: no wrap).
    for (const auto& [a, d, s, r] : { std::array<int, 4> { 2, 3, 15, 5 }, std::array<int, 4> { 0, 1, 9, 6 }, std::array<int, 4> { 4, 4, 15, 8 } })
    {
        bs::PartParams p;
        p.osc1Wave = 1;
        p.osc1Attack = a;
        p.osc1Decay = d;
        p.osc1Sustain = s;
        p.osc1Release = r;
        ChipEnvelopeModel env;
        env.update (p, 0);
        const auto& seg = env.segments();
        INFO ("attack " << a << ", decay " << d << ", sustain " << s << ", release " << r);

        VoiceRig voice (p, 0);
        // hold until after the picture's gate-off, then the note-off at a block start
        (void) voice.envelopeAt (0, seg.gateOff + 2000);
        const std::uint64_t offCycle = voice.chip().cycle(); // the note-off acts at the start of the next block's first sample
        voice.rig.run (16, { bs_part_test::off (0, 60) }, 16);
        REQUIRE (voice.chip().envelope (0) <= s * 17);
        // find the voice's release end (counter 0) by stepping copies of its chip
        chip::Chip c = voice.chip();
        std::uint64_t steps = 0;
        while (c.envelope (0) != 0 && steps < 40'000'000)
        {
            c.advanceCycles (64);
            steps += 64;
        }
        REQUIRE (c.envelope (0) == 0);
        const auto voiceRelease = static_cast<double> (c.cycle() - offCycle);
        const auto drawnRelease = static_cast<double> (seg.releaseEnd - seg.gateOff);
        const double tolerance = chip::kRatePeriods[static_cast<size_t> (d)] + chip::kRatePeriods[static_cast<size_t> (r)] + 2 * 985248.0 / 96000.0 * 16 + 64;
        CHECK (std::abs (voiceRelease - drawnRelease) <= tolerance);
    }
}

// =================================================================================================
// The page
// =================================================================================================

namespace
{
using namespace bs::itest;

juce::MouseEvent mouseEvent (juce::Component& c, juce::Point<float> pos, int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pos,
                             now, clicks, false);
}
struct HandleMouse
{
    vs::ui::GraphHandle& h;
    juce::Point<float> local (juce::Point<float> parentPoint) const { return parentPoint - h.getBounds().getPosition().toFloat(); }
    void down (juce::Point<float> p) { h.mouseDown (mouseEvent (h, local (p))); }
    void drag (juce::Point<float> p) { h.mouseDrag (mouseEvent (h, local (p))); }
    void up (juce::Point<float> p) { h.mouseUp (mouseEvent (h, local (p))); }
};

float snapped (float v) { return std::round (std::clamp (v, 0.0f, 1.0f) * 15.0f) / 15.0f; }

/** The scope samples the page should show now: a fresh model on the processor's parameters as the editor mirrors them. */
std::array<float, 512> expectedScope (EditorRig& rig, int part, int osc)
{
    const auto params = bs::ui::PartParamReader (rig.editor->getMirror(), part).read();
    const int clock = rig.param (bs::kChipClockId).getValue() >= 0.5f ? 1 : 0;
    ChipScopeModel m;
    m.update (params, kClocks[clock], osc);
    return m.samples();
}
} // namespace

TEST_CASE ("Oscillators page: the pictures show the engine's results for the processor's parameters", "[ui][editor][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.set ("lower.osc1.wave", 7.0f); // Saw+Pulse
    rig.set ("lower.osc1.sync", 1.0f);
    rig.set ("lower.osc3.wave", 1.0f);
    rig.set ("lower.osc3.coarse", -12.0f);
    rig.set ("lower.chip.model", 0.0f);
    rig.tick();
    showPage (rig, 0, 0);
    auto& page = rig.editor->getOscillatorsPage (0);
    for (int n = 0; n < 3; ++n)
    {
        INFO ("oscillator " << n + 1);
        const auto& st = page.getStrip (n);
        CHECK (sameFloats (st.scopeModel.samples(), expectedScope (rig, 0, n)));
        CHECK (st.scope->getDescription() == st.scopeCaption);
        CHECK (st.scope->getTitle() == "Lower Oscillator " + juce::String (n + 1) + " wave");
    }
    CHECK (page.getStrip (0).scopeCaption == "Saw+Pulse, width " + juce::String (page.getStrip (0).scopeModel.pulseWidth() / 4095.0f * 100.0f, 1) + " %");
    CHECK (page.getStrip (1).scopeCaption == "Off: silent (its pitch can still drive sync or ring)");
    CHECK (page.getStrip (2).scopeCaption == "Triangle");
    CHECK (bs::ui::OscillatorsPage::captionFor (3, 2047.5f) == "Pulse, width 50.0 %");
    // The engine's full scale is 4095 (map::kPulseWidthMax): 3999.7 is 97.67 % of it (97.65 % of 4096 would say "97.6").
    CHECK (bs::ui::OscillatorsPage::captionFor (3, 3999.7f) == "Pulse, width 97.7 %");
    CHECK (bs::ui::OscillatorsPage::captionFor (0, 0.0f, 2) == "Off here: the table sets this oscillator's wave at each note");
}

TEST_CASE ("Oscillators page: a host write of a scope input recomputes the pictures, an unrelated write does not", "[ui][editor][follow][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int part = 0; part < 2; ++part)
    {
        auto& page = rig.editor->getOscillatorsPage (part);
        const auto pre = juce::String (part == 0 ? "lower." : "upper.");
        rig.tick();
        std::vector<juce::String> inputs;
        for (int n = 1; n <= 3; ++n)
            for (const char* s : { "wave", "coarse", "fine", "pw", "sync", "ring" })
                inputs.push_back (pre + "osc" + juce::String (n) + "." + s);
        for (const char* s : { "macro.pw_offset", "chip.model", "chip.resolution" })
            inputs.push_back (pre + s);
        inputs.push_back (bs::kChipClockId);
        for (const auto& id : inputs)
        {
            auto& p = rig.param (id);
            const int before = page.scopeComputations();
            hostWrite (p, p.getValue() > 0.5f ? 0.2f : 0.8f);
            rig.tick();
            INFO (id << " (part " << part << ")");
            CHECK (page.scopeComputations() == before + 1);
            for (int n = 0; n < 3; ++n)
                CHECK (sameFloats (page.getStrip (n).scopeModel.samples(), expectedScope (rig, part, n)));
        }
        // Unrelated: the envelope settings, the routing, the filter, the other part.
        const juce::String other = part == 0 ? "upper." : "lower.";
        for (const auto& id : { pre + "osc1.attack", pre + "osc2.release", pre + "osc1.filter", pre + "filter.cutoff", pre + "chip.volume", other + "osc1.wave",
                                other + "chip.model" })
        {
            auto& p = rig.param (id);
            const int before = page.scopeComputations();
            hostWrite (p, p.getValue() > 0.5f ? 0.1f : 0.9f);
            rig.tick();
            INFO (id << " (part " << part << ")");
            CHECK (page.scopeComputations() == before);
        }
        // The envelope: its four inputs recompute its shape, a scope input does not.
        auto& view = *page.getStrip (1).envelope;
        for (const char* s : { "osc2.attack", "osc2.decay", "osc2.sustain", "osc2.release" })
        {
            auto& p = rig.param (pre + s);
            const int before = view.shapeComputations();
            hostWrite (p, p.getValue() > 0.5f ? 0.2f : 0.8f);
            rig.tick();
            INFO (s);
            CHECK (view.shapeComputations() == before + 1);
        }
        const int before = view.shapeComputations();
        hostWrite (rig.param (pre + "osc2.coarse"), 0.9f);
        hostWrite (rig.param (pre + "osc1.attack"), 0.9f);
        rig.tick();
        CHECK (view.shapeComputations() == before);
    }
}

TEST_CASE ("Oscillators page: the envelope picture is the chip's curve and its labels are the parameters' text", "[ui][editor][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.set ("upper.osc3.wave", 2.0f);
    rig.set ("upper.osc3.attack", 5.0f);
    rig.set ("upper.osc3.decay", 9.0f);
    rig.set ("upper.osc3.sustain", 6.0f);
    rig.set ("upper.osc3.release", 11.0f);
    rig.tick();
    showPage (rig, 0, 1);
    auto& view = *rig.editor->getOscillatorsPage (1).getStrip (2).envelope;
    bs::PartParams p;
    p.osc3Wave = 2;
    p.osc3Attack = 5;
    p.osc3Decay = 9;
    p.osc3Sustain = 6;
    p.osc3Release = 11;
    ChipEnvelopeModel m;
    m.update (p, 2);
    CHECK (sameFloats (view.shownShape().attack, m.shape().attack));
    CHECK (sameFloats (view.shownShape().decay, m.shape().decay));
    CHECK (sameFloats (view.shownShape().release, m.shape().release));
    // The shape is drawn per segment (each normalised to its slot), so the segment lengths are what tells the settings apart.
    const auto& shown = rig.editor->getOscillatorsPage (1).getStrip (2).envelopeModel.segments();
    CHECK (shown.attackEnd == m.segments().attackEnd);
    CHECK (shown.decayEnd == m.segments().decayEnd);
    CHECK (shown.releaseEnd == m.segments().releaseEnd);
    CHECK (view.timeLabel (0) == rig.param ("upper.osc3.attack").getCurrentValueAsText());
    CHECK (view.timeLabel (1) == rig.param ("upper.osc3.decay").getCurrentValueAsText());
    CHECK (view.timeLabel (2) == rig.param ("upper.osc3.release").getCurrentValueAsText());
    CHECK (view.timeLabel (0) == "56 ms"); // setting 5 (8.7)
    // The handles sit where the sliders' scale puts the settings (v = setting / 15).
    const auto pts = view.getLayout().points ({ 5.0f / 15.0f, 9.0f / 15.0f, 6.0f / 15.0f, 11.0f / 15.0f });
    CHECK (view.getHandle (vs::ui::EnvelopeView::Peak).getCentre().x == Approx (pts.peakX).margin (0.01));
    CHECK (view.getHandle (vs::ui::EnvelopeView::SustainStart).getCentre().y == Approx (pts.sustainY).margin (0.01));
}

TEST_CASE ("Oscillators page: the envelope handles write the nearest settings inside host gestures", "[ui][editor][gestures][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    GestureCounter host (rig.proc);
    rig.set ("lower.osc1.attack", 4.0f);
    rig.set ("lower.osc1.decay", 6.0f);
    rig.set ("lower.osc1.sustain", 8.0f);
    rig.set ("lower.osc1.release", 5.0f);
    rig.tick();
    showPage (rig, 0, 0);
    auto& view = *rig.editor->getOscillatorsPage (0).getStrip (0).envelope;
    const auto layout = view.getLayout();
    using H = vs::ui::EnvelopeView;

    // Peak: x writes the attack only, as the nearest of its 16 settings.
    {
        auto& h = view.getHandle (H::Peak);
        HandleMouse m { h };
        const auto c = h.getCentre();
        m.down (c);
        m.drag ({ c.x + 37.0f, c.y + 20.0f });
        CHECK (host.openCount() == 1);
        CHECK (rig.param ("lower.osc1.attack").getValue() == Approx (snapped (layout.attackFromX (c.x + 37.0f))).margin (1.0e-6));
        CHECK (rig.param ("lower.osc1.decay").getValue() == Approx (6.0f / 15.0f));
        m.up ({ c.x + 37.0f, c.y });
        CHECK (host.openCount() == 0);
    }
    rig.tick();
    // Sustain start: x the decay (from the peak where it is now), y the sustain, each in its own gesture.
    {
        auto& h = view.getHandle (H::SustainStart);
        HandleMouse m { h };
        const auto c = h.getCentre();
        const float peakNow = layout.points (view.shownValues()).peakX;
        const float sustain0 = rig.param ("lower.osc1.sustain").getValue();
        host.begins = host.ends = 0;
        m.down (c);
        m.drag ({ c.x + 25.0f, c.y - 21.0f });
        CHECK (host.openCount() == 2);
        CHECK (rig.param ("lower.osc1.decay").getValue() == Approx (snapped (layout.decayFromX (c.x + 25.0f, peakNow))).margin (1.0e-6));
        CHECK (rig.param ("lower.osc1.sustain").getValue() == Approx (snapped (sustain0 + 21.0f / (layout.yBase - layout.yTop))).margin (1.0e-6));
        m.up ({ c.x + 25.0f, c.y - 21.0f });
        CHECK (host.openCount() == 0);
        CHECK (host.begins == 2);
        CHECK (host.ends == 2);
    }
    rig.tick();
    // Sustain end: y only.
    {
        auto& h = view.getHandle (H::SustainEnd);
        HandleMouse m { h };
        const auto c = h.getCentre();
        const float decay0 = rig.param ("lower.osc1.decay").getValue();
        const float sustain0 = rig.param ("lower.osc1.sustain").getValue();
        m.down (c);
        m.drag ({ c.x + 50.0f, c.y + 30.0f });
        CHECK (sameFloat (rig.param ("lower.osc1.decay").getValue(), decay0));
        CHECK (rig.param ("lower.osc1.sustain").getValue() == Approx (snapped (sustain0 - 30.0f / (layout.yBase - layout.yTop))).margin (1.0e-6));
        m.up (c);
    }
    rig.tick();
    // Release end: x the release, from the end of the plateau.
    {
        auto& h = view.getHandle (H::ReleaseEnd);
        HandleMouse m { h };
        const auto c = h.getCentre();
        const auto pts = layout.points (view.shownValues());
        m.down (c);
        m.drag ({ c.x + 19.0f, c.y });
        CHECK (rig.param ("lower.osc1.release").getValue() == Approx (snapped (layout.releaseFromX (c.x + 19.0f, pts.plateauEndX))).margin (1.0e-6));
        m.up (c);
    }
    // The next tick draws the handles at the settings the parameters took (the stepped value, not the pointer).
    rig.tick();
    rig.tick();
    juce::String why;
    for (const auto& e : rig.editor->getRegistry().entries())
        if (e.page == "oscillators" && e.part == 0)
        {
            INFO (e.paramId << " " << e.control << ": " << why);
            CHECK (e.view->showsMirroredValue (why));
        }
    CHECK (host.begins == host.ends);
    CHECK (host.openCount() == 0);
}

TEST_CASE ("Oscillators page: inactive rules, the envelope with the table's wave lane", "[ui][editor][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = rig.editor->getOscillatorsPage (0);
    rig.tick();
    // Defaults: oscillator 1 Pulse, 2 and 3 Off.
    CHECK_FALSE (page.getStrip (0).pulseWidth->isInactive());
    CHECK (page.getStrip (0).ring->isInactive());
    CHECK_FALSE (page.getStrip (0).attack->isInactive());
    for (int n : { 1, 2 })
    {
        const auto& st = page.getStrip (n);
        for (auto* s : { st.attack.get(), st.decay.get(), st.sustain.get(), st.release.get() })
            CHECK (s->isInactive());
        CHECK (st.envelope->getAlpha() < 1.0f);
    }
    hostWrite (rig.param ("lower.osc2.wave"), rig.param ("lower.osc2.wave").convertTo0to1 (6.0f)); // Tri+Pulse
    rig.tick();
    CHECK_FALSE (page.getStrip (1).attack->isInactive());
    CHECK_FALSE (page.getStrip (1).pulseWidth->isInactive());
    CHECK_FALSE (page.getStrip (1).ring->isInactive());
    CHECK (page.getStrip (1).envelope->getAlpha() > 0.99f);

    // Oscillator 3 is Off, but a table plays it: its envelope has an effect.
    CHECK (page.tableLaneRows (2) == 0);
    REQUIRE (rig.proc.getPresets().setTable (0, { "bside-table 1", "[wave3]", "    wave pulse+gate +0" }).isEmpty());
    rig.tick();
    CHECK (page.tableLaneRows (2) == 1);
    CHECK (page.getStrip (2).scopeCaption.startsWith ("Off here: the table sets"));
    CHECK_FALSE (page.getStrip (2).release->isInactive());
    CHECK (page.getStrip (2).envelope->getAlpha() > 0.99f);
    REQUIRE (rig.proc.getPresets().setTable (0, {}).isEmpty());
    rig.tick();
    CHECK (page.getStrip (2).release->isInactive());
}

TEST_CASE ("Oscillators page: the pictures follow a program change, Init and a session restore", "[ui][editor][follow][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& page = rig.editor->getOscillatorsPage (0);
    const auto check = [&] (const juce::String& when) {
        rig.render (64);
        rig.tick();
        for (int n = 0; n < 3; ++n)
        {
            INFO (when << ", oscillator " << n + 1);
            CHECK (sameFloats (page.getStrip (n).scopeModel.samples(), expectedScope (rig, 0, n)));
            juce::String why;
            for (const auto& e : rig.editor->getRegistry().entries())
                if (e.page == "oscillators" && e.part == 0)
                    CHECK (e.view->showsMirroredValue (why));
        }
    };
    juce::MemoryBlock state;
    rig.set ("lower.osc1.wave", 6.0f);
    rig.set ("lower.osc1.attack", 9.0f);
    rig.tick();
    rig.proc.getStateInformation (state);
    auto& pm = rig.proc.getPresets();
    for (int slot : { 3, 17 })
    {
        pm.selectProgram (slot);
        check ("program " + juce::String (slot));
    }
    pm.initialise();
    check ("Init");
    rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    check ("session restore");
    CHECK (page.getStrip (0).scopeCaption.startsWith ("Tri+Pulse"));
}

TEST_CASE ("Oscillators page: picture budgets (UI bench)", "[.uibench][bside-ui][oscillators]")
{
    // 9.9.9: scope <= 1 ms per strip, envelope <= 2 ms at the longest settings. Best of 5, Release build.
    using clock = std::chrono::steady_clock;
    const auto best = [] (auto&& fn) {
        double b = 1.0e9;
        for (int i = 0; i < 5; ++i)
        {
            const auto t0 = clock::now();
            fn();
            b = std::min (b, std::chrono::duration<double, std::milli> (clock::now() - t0).count());
        }
        return b;
    };
    bs::PartParams p;
    p.osc1Wave = 8;
    p.osc1Coarse = -24;
    p.osc1Fine = -100.0f;
    p.osc1Sync = 1;
    p.osc3Wave = 4;
    p.osc3Coarse = -24;
    p.osc3Fine = -100.0f; // the slowest settling
    p.chipModel = 0;
    ChipScopeModel scope;
    scope.update (p, kClocks[1], 0); // first prepare (tables) not measured
    const double scopeMs = best ([&] { scope.update (p, kClocks[1], 0); });
    p.chipResolution = 1;
    scope.update (p, kClocks[1], 0);
    const double scopeAuthMs = best ([&] { scope.update (p, kClocks[1], 0); });
    p.osc1Attack = p.osc1Decay = p.osc1Release = 15;
    p.osc1Sustain = 0;
    ChipEnvelopeModel env;
    const double envLongMs = best ([&] { env.update (p, 0); });
    p.osc1Sustain = 15;
    const double envLongReleaseMs = best ([&] { env.update (p, 0); });
    p.osc1Attack = 9;
    p.osc1Decay = 11;
    p.osc1Sustain = 7;
    p.osc1Release = 10;
    const double envMidMs = best ([&] { env.update (p, 0); });
    std::printf ("UI bench (oscillators): scope %.3f ms (Authentic %.3f ms); envelope longest A15 D15 S0 R15 %.3f ms, A15 D15 S15 R15 %.3f ms, "
                 "A9 D11 S7 R10 %.3f ms; sizeof Chip %zu B\n",
                 scopeMs, scopeAuthMs, envLongMs, envLongReleaseMs, envMidMs, sizeof (chip::Chip));
    CHECK (scopeMs <= 1.0);
    CHECK (envLongMs <= 2.0);
}

TEST_CASE ("Oscillators page shots: a pulse with sync and a combined wave on Model A, at 100 % and 200 % (for human review)", "[.uishots-oscillators]")
{
    // Like UiShots.cpp: writes only to $VS_UISHOT_DIR (outside the repository), never compared.
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    EditorRig rig;
    // Lower: oscillator 1 Pulse synced to a lower oscillator 3, oscillator 2 Tri+Saw, oscillator 3 Triangle, envelopes apart.
    rig.set ("lower.osc1.wave", 3.0f);
    rig.set ("lower.osc1.sync", 1.0f);
    rig.set ("lower.osc1.coarse", 7.0f);
    rig.set ("lower.osc1.pw", 30.0f);
    rig.set ("lower.osc2.wave", 5.0f);
    rig.set ("lower.osc2.attack", 9.0f);
    rig.set ("lower.osc2.decay", 10.0f);
    rig.set ("lower.osc2.sustain", 6.0f);
    rig.set ("lower.osc2.release", 11.0f);
    rig.set ("lower.osc3.wave", 1.0f);
    rig.set ("lower.osc3.ring", 1.0f);
    rig.set ("lower.osc3.coarse", -3.0f); // not an octave below oscillator 1: the sync resets show
    rig.set ("lower.osc1.attack", 3.0f);
    rig.set ("lower.osc1.decay", 7.0f);
    rig.set ("lower.osc1.sustain", 10.0f);
    rig.set ("lower.osc1.release", 8.0f);
    // Upper: Model A, combined waves (Tri+Saw, Tri+Pulse) and noise.
    rig.set ("upper.chip.model", 0.0f);
    rig.set ("upper.osc1.wave", 5.0f);
    rig.set ("upper.osc2.wave", 6.0f);
    rig.set ("upper.osc2.pw", 70.0f);
    rig.set ("upper.osc3.wave", 4.0f);
    rig.tick();
    for (int scale : { 100, 75, 200 })
    {
        rig.editor->setSizePercent (scale);
        for (int part = 0; part < 2; ++part)
        {
            rig.editor->selectPage (0, part);
            rig.tick();
            rig.tick();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile (juce::String ("oscillators_examples_") + (part == 0 ? "lower" : "upper") + "_" + juce::String (scale) + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        }
    }
}

TEST_CASE ("Loudness envelope: cost over every attack, decay and release at sustain 0, 7 and 15 (UI bench)", "[.uibench][bside-ui][oscillators]")
{
    // 9.9.9: envelope <= 2 ms. Every one of 16 x 16 x 16 settings at sustain 0, 7, 15 once; the 8 slowest again, best of 5.
    using clk = std::chrono::steady_clock;
    struct Run
    {
        double ms;
        int a, d, s, r;
    };
    std::vector<Run> runs;
    ChipEnvelopeModel env;
    const auto time = [&env] (int a, int d, int s, int r) {
        bs::PartParams p;
        p.osc1Wave = 1;
        p.osc1Attack = a;
        p.osc1Decay = d;
        p.osc1Sustain = s;
        p.osc1Release = r;
        const auto t0 = clk::now();
        env.update (p, 0);
        return std::chrono::duration<double, std::milli> (clk::now() - t0).count();
    };
    double total = 0.0;
    for (int s : { 0, 7, 15 })
        for (int a = 0; a < 16; ++a)
            for (int d = 0; d < 16; ++d)
                for (int r = 0; r < 16; ++r)
                {
                    const double ms = time (a, d, s, r);
                    total += ms;
                    runs.push_back ({ ms, a, d, s, r });
                }
    std::sort (runs.begin(), runs.end(), [] (const Run& x, const Run& y) { return x.ms > y.ms; });
    double worst = 0.0;
    Run at {};
    for (size_t i = 0; i < 8; ++i)
    {
        double b = 1.0e9;
        for (int k = 0; k < 5; ++k)
            b = std::min (b, time (runs[i].a, runs[i].d, runs[i].s, runs[i].r));
        if (b > worst)
        {
            worst = b;
            at = runs[i];
        }
    }
    std::printf ("UI bench (envelope sweep): %zu settings, mean %.3f ms, worst (best of 5) %.3f ms at A%d D%d S%d R%d\n", runs.size(),
                 total / static_cast<double> (runs.size()), worst, at.a, at.d, at.s, at.r);
    CHECK (worst <= 2.0);
}

TEST_CASE ("Oscillators page: a page switch in the middle of an envelope drag ends the handle's gesture", "[ui][editor][gestures][bside-ui][oscillators]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    GestureCounter host (rig.proc);
    rig.tick();
    showPage (rig, 0, 0);
    auto& h = rig.editor->getOscillatorsPage (0).getStrip (0).envelope->getHandle (vs::ui::EnvelopeView::Peak);
    HandleMouse m { h };
    const auto c = h.getCentre();
    m.down (c);
    m.drag ({ c.x + 30.0f, c.y });
    REQUIRE (host.openCount() == 1);
    rig.editor->selectPage (1, 0); // Ctrl/Cmd+2 while the mouse still holds the handle
    rig.tick();
    CHECK (host.openCount() == 0);
    m.up ({ c.x + 30.0f, c.y }); // the late mouse-up writes and opens nothing
    CHECK (host.openCount() == 0);
    CHECK (host.begins == host.ends);
}

TEST_CASE ("Loudness envelope: every decay reaches its sustain level (the gate cap counts from the end of the attack)", "[bside][ui][oscillators][envelope]")
{
    int checked = 0;
    for (int a : { 0, 3, 9, 15 })
        for (int d = 12; d < 16; ++d)
            for (int s : { 0, 1, 7, 14 })
            {
                bs::PartParams p;
                p.osc1Wave = 1;
                p.osc1Attack = a;
                p.osc1Decay = d;
                p.osc1Sustain = s;
                p.osc1Release = 0;
                ChipEnvelopeModel m;
                m.update (p, 0);
                INFO ("attack " << a << ", decay " << d << ", sustain " << s);
                CHECK (m.segments().decayReached);
                CHECK (counterOf (m.shape().sustain) == s * 17);
                ++checked;
            }
    CHECK (checked == 64);
}

#if VS_SEQ_COUNT_ALLOCATIONS
TEST_CASE ("Oscillators page: painting allocates nothing of ours in several states and sizes", "[ui][editor][bside-ui][oscillators][paint]")
{
    // The page's own components (the walk of PaintAllocationTests.cpp, here over the Oscillators page in states that
    // change its pictures: combined waves, noise, Off, sync, the longest envelope, Model A, a table playing an Off oscillator).
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    REQUIRE (rig.proc.getPresets().setTable (0, { "bside-table 1", "[wave3]", "    wave pulse+gate +0" }).isEmpty());
    const std::pair<const char*, float> states[] { { "lower.osc1.wave", 8.0f }, { "lower.osc2.wave", 4.0f }, { "lower.osc3.wave", 0.0f }, { "lower.osc1.sync", 1.0f },
                                                   { "lower.osc1.attack", 15.0f }, { "lower.osc1.decay", 15.0f }, { "lower.osc1.sustain", 0.0f },
                                                   { "lower.osc1.release", 15.0f }, { "upper.chip.model", 0.0f }, { "upper.osc1.wave", 7.0f } };
    int measured = 0;
    for (int scale : { 75, 200 })
    {
        rig.editor->setSizePercent (scale);
        for (const auto& [id, value] : states)
        {
            rig.set (id, value);
            for (int part = 0; part < 2; ++part)
            {
                showPage (rig, 0, part);
                rig.tick (2200.0); // the external-change markers fade first (their outline is built in paint, 9.1.5)
                rig.tick (100.0);
                vs::itest::NullGraphicsContext context;
                vs::itest::forEachVisible (rig.editor->getOscillatorsPage (part), [&] (juce::Component& c) {
                    if (vs::itest::typeNameOf (c).contains ("juce"))
                        return;
                    juce::Graphics g (context);
                    const auto paintIt = [&] {
                        c.paint (g);
                        c.paintOverChildren (g);
                    };
                    paintIt();
                    int counts[3];
                    for (int& k : counts)
                    {
                        vs::seq::test::AllocationCounter counter;
                        paintIt();
                        k = counter.count();
                    }
                    INFO (vs::itest::typeNameOf (c) << " " << c.getTitle() << ", " << id << " at " << scale << " %, part " << part);
                    CHECK (counts[0] == counts[1]);
                    CHECK (counts[1] == counts[2]);
                    if (dynamic_cast<vs::ui::ScopeView*> (&c) != nullptr || dynamic_cast<vs::ui::GraphHandle*> (&c) != nullptr)
                        CHECK (counts[0] == 0); // no text laid out: nothing at all
                    ++measured;
                });
            }
        }
    }
    CHECK (measured > 500);
}
#endif
