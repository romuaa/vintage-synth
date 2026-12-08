// How the release 0.10.0 fixture tests compare a loaded float parameter value with the one the release read back
// (tests/fixtures/release-0.10.0/README.md, "Comparing values"). Header only, standard library only; shared by
// tests/preset_unit/Release0100FixtureTests.cpp and tests/bside/integration/Release0100FixtureTests.cpp.
//
// The fixtures were read back on macOS arm64 (Apple Clang). There the comparison is bit for bit. Elsewhere a loaded
// value may differ in its last digits, because the framework's (JUCE's) range conversion computes
// start + (end - start) * proportion, and on snapping start + interval * n, as one fused multiply-add where the
// compiler and processor fuse (Apple Clang and GCC on arm64) and as a rounded multiply and a rounded add where they
// do not (MSVC, x86_64 without FMA). It runs for every load and for every parameter's default.
//
// Why 2 ulp(M), with M = max(|lo|, |hi|) of the parameter's range and ulp(M) the spacing of float at M:
// - One conversion differs by at most 1 ulp(M) between fused and unfused: measured for every float proportion in
//   0 ... 1 and every distinct range of both instruments. (On paper, r = a + t with |t| <= |end - start| <= 2M,
//   the gap is at most ulp(t)/2 + ulp(r)/2 + ulp(r)/2 <= 2 ulp(M).) The division in the other direction has no
//   multiply-add. A snap recomputes start + interval * n from n alone, so it adds nothing while n agrees, which it
//   does for values on the grid (every value the product writes).
// - A loaded value is not always one conversion: the raw value depends on what was there before. The preset manager
//   skips the write when the bits already match (PresetManager::applyIndices), the framework's parameter attachment
//   keeps its old raw value when the new one is approximately equal (relative 2^-23) and starts from the default
//   unsnapped (AudioProcessorValueTreeState's ParameterAdapter). Simulated over two and three loads, this adds up to
//   exactly 2 ulp(M) (ranges -100 ... 100, -50 ... 50, 20 ... 300, 5 ... 100, 0.5 ... 12) and never more.
// So 2 ulp(M) is the largest gap found, with no margin, not a proven bound; the frozen fixtures show at most 1 ulp(M).
// The bound is absolute, not a count of steps of the value itself: near zero one rounding at the range's scale is
// hundreds of millions of such steps (0 against 3.6e-7).
//
// Not covered: a parameter whose conversion calls the maths library (tick.free_hz uses std::pow and std::log) could
// differ by a library's own rounding. None does in CI so far; if one ever does, it gets its own decision, not a wider
// bound here.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace fixturecompare
{
enum class FloatMode
{
    Exact,     ///< the bit patterns must be identical
    RangeUlps, ///< within kRangeUlps * ulp(max(|lo|, |hi|)); NaN or infinity only when the bits are identical
};

/** The default per platform: exact where the fixtures were recorded. VS_FIXTURE_FLOAT_MODE (0 = exact, 1 = within the
    bound) overrides it, for a local build that stands in for another platform (for example with -ffp-contract=off). */
#if defined(VS_FIXTURE_FLOAT_MODE)
inline constexpr FloatMode kDefaultFloatMode = (VS_FIXTURE_FLOAT_MODE) == 0 ? FloatMode::Exact : FloatMode::RangeUlps;
#elif defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
inline constexpr FloatMode kDefaultFloatMode = FloatMode::Exact;
#else
inline constexpr FloatMode kDefaultFloatMode = FloatMode::RangeUlps;
#endif

inline constexpr double kRangeUlps = 2.0;

inline float floatFromBits (std::uint32_t bits) noexcept
{
    float f = 0.0f;
    std::memcpy (&f, &bits, sizeof f);
    return f;
}

inline std::uint32_t bitsOfFloat (float f) noexcept
{
    std::uint32_t bits = 0;
    std::memcpy (&bits, &f, sizeof bits);
    return bits;
}

/** The spacing of float at |m|: the next float above |m| minus |m| (exact in double). */
inline double ulpAt (float m) noexcept
{
    const float a = std::fabs (m);
    return static_cast<double> (std::nextafter (a, std::numeric_limits<float>::infinity())) - static_cast<double> (a);
}

/** ulp(M), M = max(|lo|, |hi|): the unit the tolerance is counted in. */
inline double rangeUlp (float lo, float hi) noexcept { return ulpAt (std::max (std::fabs (lo), std::fabs (hi))); }

/** The gap between two finite floats in units of ulp(M) (the difference of two floats in double is exact for any
    pair close enough to matter here). */
inline double gapInRangeUlps (std::uint32_t got, std::uint32_t expected, float lo, float hi) noexcept
{
    return std::fabs (static_cast<double> (floatFromBits (got)) - static_cast<double> (floatFromBits (expected))) / rangeUlp (lo, hi);
}

/** True when a loaded value `got` passes against the recorded `expected` (both as bit patterns) for a parameter whose
    range is lo ... hi. */
inline bool floatValueMatches (std::uint32_t got, std::uint32_t expected, float lo, float hi, FloatMode mode) noexcept
{
    if (got == expected)
        return true;
    if (mode == FloatMode::Exact)
        return false;
    const float g = floatFromBits (got);
    const float e = floatFromBits (expected);
    if (! std::isfinite (g) || ! std::isfinite (e))
        return false;
    return std::fabs (static_cast<double> (g) - static_cast<double> (e)) <= kRangeUlps * rangeUlp (lo, hi);
}

inline const char* modeName (FloatMode mode) noexcept { return mode == FloatMode::Exact ? "exact" : "within 2 ulp of the range"; }
} // namespace fixturecompare
