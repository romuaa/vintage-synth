#pragma once

// The mapping from a part's parameters to one note voice's host inputs (docs/architecture.md 9.9.4.0): what
// Part::hostFor applies, as a pure function, so that the editor's pictures can compute through the sound's own path.
// Part::hostFor computes the pitch base (the note, glide, bend, vibrato, unison detune, the test detune) and calls
// hostInputs; nothing else of the part goes in.
//
// THE ORDER OF OPERATIONS IS THE SOUND. Every expression keeps Part::hostFor's operands, casts and order as they were
// before the extraction (`base + coarse + fine`, the cutoff's sum left to right, the float mappings of PartMappings.h
// applied to the double values cast to float), so a voice's host inputs, and with them the render, stay bit-identical
// (gate: bside_render "[.bside-bitdump]"). Do not reassociate, factor or "simplify" an expression here.
//
// CONTRACTION. "The picture equals the sound" bit for bit holds only while every target that compiles this header
// rounds each multiply and add as written: an inline function compiled in two places may otherwise be contracted into
// a fused multiply-add in one copy and not in the other (GCC's default -ffp-contract=fast decides per inlined copy;
// docs/engineering-notes.md, the bit-for-bit filter output that differed on Linux by 2.2e-16). bs_chip_fp_rules
// (top-level CMakeLists.txt) sets -ffp-contract=off on GCC; every target that includes this header (the plugin,
// bs_test_core, bs_juce_free and the editor's targets) must call it. Clang contracts within one expression only, the
// same in every copy; MSVC does not contract.
//
// JUCE-free and header-only (PartParamList.h, PartMappings.h and ProgramEngine.h are JUCE-free): usable from the
// JUCE-free models of the editor. Real-time safe: no allocation, no lock, nothing that throws. On the audio thread it
// runs at a note start, at a legato retarget, and at a control point for each active voice only when one of its inputs
// moved (Part.h "CONTROL POINTS").

#include "bside/engine/ProgramEngine.h"
#include "bside/params/PartMappings.h"
#include "bside/params/PartParamList.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace vs::bside::engine
{
/** The part's smoothed values (each in its parameter's own unit, as a double). */
struct ContinuousValues
{
    /** The index of each value: Part::Smoothed's order sFine1 ... sUnisonDetune (Part.h checks every entry). */
    enum Index : std::size_t
    {
        fine1, fine2, fine3, pw1, pw2, pw3, cutoff, keyFollow, variation, pwOffset, cutoffOffset, sweep, velVolume,
        velCutoff, vibratoRate, wheelDepth, unisonDetune, count
    };
    std::array<double, count> v;
};

/** ContinuousValues from exactly one double per Index entry, in Index order: a missing or extra value does not compile
    (a braced std::array would fill a missing one with 0 silently). */
template <typename... T>
constexpr ContinuousValues continuousValuesOf (T... x) noexcept
{
    static_assert (sizeof...(T) == ContinuousValues::count, "one value per ContinuousValues::Index entry");
    static_assert ((std::is_same_v<T, double> && ...), "the values are doubles");
    return ContinuousValues { { x... } };
}

namespace hostmap_detail
{
/** oscN.wave (kOscWaveLabels' order) -> control bits 4 to 7 (8.21.1). */
inline constexpr std::array<std::uint8_t, 9> kWaveBits { 0x00, 0x10, 0x20, 0x40, 0x80, 0x30, 0x50, 0x60, 0x70 };
/** filter.mode (kFilterModeLabels' order) -> the mode bits (1 low, 2 band, 4 high; register 0x18 bits 4 to 6). */
inline constexpr std::array<std::uint8_t, 8> kModeBits { 0, 1, 2, 4, 3, 6, 5, 7 };

constexpr int clampIndex (int v, int lo, int hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }
inline double finiteOr (double v, double fallback) noexcept { return std::isfinite (v) ? v : fallback; }
} // namespace hostmap_detail

/** The host inputs of a note voice. `pitchBase` is everything added to the note before coarse and fine (semitones);
    `note` is the key (key follow); `velocity` 0 ... 1 (non-finite: 1). The integer and choice fields come from `p`, the
    continuous ones from `c`. */
inline HostInputs hostInputs (const ::bs::PartParams& p, const ContinuousValues& c, double pitchBase, int note,
                              double velocity) noexcept
{
    using hostmap_detail::clampIndex;
    using C = ContinuousValues;
    namespace map = ::bs::map;
    HostInputs h;
    const double base = pitchBase;

    const std::array<int, 3> wave { p.osc1Wave, p.osc2Wave, p.osc3Wave };
    const std::array<int, 3> coarse { p.osc1Coarse, p.osc2Coarse, p.osc3Coarse };
    const std::array<int, 3> sync { p.osc1Sync, p.osc2Sync, p.osc3Sync };
    const std::array<int, 3> ring { p.osc1Ring, p.osc2Ring, p.osc3Ring };
    const std::array<int, 3> attack { p.osc1Attack, p.osc2Attack, p.osc3Attack };
    const std::array<int, 3> decay { p.osc1Decay, p.osc2Decay, p.osc3Decay };
    const std::array<int, 3> sustain { p.osc1Sustain, p.osc2Sustain, p.osc3Sustain };
    const std::array<int, 3> release { p.osc1Release, p.osc2Release, p.osc3Release };
    const std::array<int, 3> filt { p.osc1Filter, p.osc2Filter, p.osc3Filter };
    std::uint8_t routing = 0;
    for (std::size_t n = 0; n < 3; ++n)
    {
        auto& o = h.osc[n];
        const int w = clampIndex (wave[n], 0, 8);
        o.enabled = w != 0;
        o.waveBits = hostmap_detail::kWaveBits[static_cast<std::size_t> (w)];
        o.sync = sync[n] == 1;
        o.ring = ring[n] == 1;
        o.semitones = base + static_cast<double> (clampIndex (coarse[n], -24, 24)) + map::fineSemitones (static_cast<float> (c.v[C::fine1 + n]));
        o.pulseWidth = map::pulseWidthRegister (static_cast<float> (c.v[C::pw1 + n]));
        o.attackDecay = static_cast<std::uint8_t> ((clampIndex (attack[n], 0, 15) << 4) | clampIndex (decay[n], 0, 15));
        o.sustainRelease = static_cast<std::uint8_t> ((clampIndex (sustain[n], 0, 15) << 4) | clampIndex (release[n], 0, 15));
        if (filt[n] == 1)
            routing = static_cast<std::uint8_t> (routing | (1u << n));
    }
    // cutoff + key follow (16 register units per semitone at 100 %, around note 60; review) - velocity, then the
    // macro offset (the engine adds it after the lane value) and the clamp
    const double vel = std::clamp (hostmap_detail::finiteOr (velocity, 1.0), 0.0, 1.0);
    const double cutoff = c.v[C::cutoff] + static_cast<double> (map::percentToFraction (static_cast<float> (c.v[C::keyFollow]))) * 16.0 * (static_cast<double> (note) - 60.0)
                          - c.v[C::velCutoff] * (1.0 - vel) * 1024.0;
    h.filter.cutoff = static_cast<float> (std::clamp (cutoff, 0.0, 2047.0));
    h.filter.resonance = static_cast<std::uint8_t> (clampIndex (p.filterResonance, 0, 15));
    h.filter.routing = routing;
    h.filter.mode = hostmap_detail::kModeBits[static_cast<std::size_t> (clampIndex (p.filterMode, 0, 7))];
    h.filter.osc3Off = p.osc3Mute == 1;
    h.filter.volume = static_cast<std::uint8_t> (clampIndex (p.chipVolume, 0, 15));
    h.macro.pulseWidthOffset = map::pwOffsetRegister (static_cast<float> (c.v[C::pwOffset]));
    h.macro.cutoffOffset = map::cutoffOffsetRegister (static_cast<float> (c.v[C::cutoffOffset]));
    h.macro.sweepDepth = map::sweepDepthFactor (static_cast<float> (c.v[C::sweep]));
    return h;
}

/** The values the part's smoothing settles at for `p`: float -> double exactly as Part::followParams builds its goals
    (a non-finite value becomes 0, as followParams sets it). Part::reset and Part::resume start the smoothing here;
    Part::followParams builds its goals on its own, on purpose: the host mapping test compares this with the settled
    smoothed values (Part::continuousValues) and catches a difference. */
inline ContinuousValues continuousAtTarget (const ::bs::PartParams& p) noexcept
{
    using hostmap_detail::finiteOr;
    return continuousValuesOf (
        finiteOr (static_cast<double> (p.osc1Fine), 0.0), finiteOr (static_cast<double> (p.osc2Fine), 0.0),
        finiteOr (static_cast<double> (p.osc3Fine), 0.0), finiteOr (static_cast<double> (p.osc1Pw), 0.0),
        finiteOr (static_cast<double> (p.osc2Pw), 0.0), finiteOr (static_cast<double> (p.osc3Pw), 0.0),
        finiteOr (static_cast<double> (p.filterCutoff), 0.0), finiteOr (static_cast<double> (p.filterKeyFollow), 0.0),
        finiteOr (static_cast<double> (p.chipVariation), 0.0), finiteOr (static_cast<double> (p.macroPwOffset), 0.0),
        finiteOr (static_cast<double> (p.macroCutoffOffset), 0.0), finiteOr (static_cast<double> (p.macroSweepDepth), 0.0),
        finiteOr (static_cast<double> (p.velVolume), 0.0), finiteOr (static_cast<double> (p.velCutoff), 0.0),
        finiteOr (static_cast<double> (p.vibratoRate), 0.0), finiteOr (static_cast<double> (p.modWheelVibrato), 0.0),
        finiteOr (static_cast<double> (p.unisonDetune), 0.0));
}

/** A voice at rest: the smoothing settled, no glide, bend, vibrato or unison detune. */
inline HostInputs hostInputsAtRest (const ::bs::PartParams& p, int note, double velocity) noexcept
{
    return hostInputs (p, continuousAtTarget (p), static_cast<double> (note), note, velocity);
}
} // namespace vs::bside::engine
