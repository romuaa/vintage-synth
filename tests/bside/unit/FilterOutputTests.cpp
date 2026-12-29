// S3a (docs/architecture.md 8.19.1): the chip's Filter and OutputStage on their own. The reference comparisons
// (corners, peaks, distortion, voice DC, modes) are in tests/bside/trace/; here: stability at every setting and
// internal rate of 4.4, writes every sample, decay after a loud input (no limit cycle, no denormal), block-size
// independence, no allocation, and the behaviours the contract names (signs, notch, resonance, the cutoff
// converter's steps, variation, volume DC). The closing step (8.19.3): the response's independence of the internal
// rate against the analog prototype ([rate]), processWithCutoff against setCutoff, every pole inside the unit circle.

#include "FuzzSupport.h"
#include "S3aCutoffLaw.h"

#include "bside/chip/Filter.h"
#include "bside/chip/OutputStage.h"
#include "bside/chip/RenderTables.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

using namespace vs::bside::chip;

namespace
{
constexpr double kRates[] { 88200.0, 96000.0, 128000.0, 176400.0, 192000.0, 352800.0, 384000.0 };
constexpr double kPi = 3.14159265358979323846;

/** Uniform in [lo, hi). */
float uniform (bst::Rng& r, float lo, float hi)
{
    return lo + (hi - lo) * static_cast<float> (r.below (1u << 24)) / static_cast<float> (1u << 24);
}

/** Full scale at the filter's input (render units): three voices of +-0.5 plus their DC (OutputStage::filterBusLevel,
    Model A about 0.71 per voice at full envelope) and a margin. */
constexpr float kInLo = -2.0f, kInHi = 4.0f;

bool finiteAndBounded (float v, float bound) { return std::isfinite (v) && std::abs (v) < bound; }

/** Gain of the filter at `hz` (steady-state sine, after a settling time), relative to the input amplitude. */
double sineGain (Filter& f, double rate, double hz, double dc = 0.5)
{
    f.reset();
    const int settle = static_cast<int> (rate * 0.2), n = static_cast<int> (rate * 0.1);
    double s = 0.0, c = 0.0, mean = 0.0;
    std::vector<double> y (static_cast<std::size_t> (n));
    for (int i = 0; i < settle + n; ++i)
    {
        const double x = dc + 0.01 * std::sin (2.0 * kPi * hz * i / rate);
        const double o = f.process (static_cast<float> (x));
        if (i >= settle)
        {
            y[static_cast<std::size_t> (i - settle)] = o;
            mean += o;
        }
    }
    mean /= n;
    for (int i = 0; i < n; ++i)
    {
        const double ph = 2.0 * kPi * hz * (i + settle) / rate;
        s += (y[static_cast<std::size_t> (i)] - mean) * std::sin (ph);
        c += (y[static_cast<std::size_t> (i)] - mean) * std::cos (ph);
    }
    return 2.0 * std::sqrt (s * s + c * c) / n / 0.01;
}

/** The analog prototype of a filter's present setting (Filter.h "WHAT IT IS"): corner, Q and weights as the class
    reports them; the corner as designed (below 0.45 x the rate). */
std::complex<double> prototype (const Filter& f, double rate, double hz)
{
    const double fc = std::min (f.cutoffHz(), 0.45 * rate);
    const auto w = f.prototypeWeights();
    const std::complex<double> s (0.0, hz / fc);
    return (w[2] * s * s + w[1] * s + w[0]) / (s * s + s / f.q() + 1.0);
}

/** The gate band of 8.19.3: 20 Hz .. 20 kHz, 161 points spaced evenly in log frequency. */
const std::vector<double>& gateGrid()
{
    static const std::vector<double> g = [] {
        std::vector<double> v;
        for (int i = 0; i <= 160; ++i)
            v.push_back (20.0 * std::pow (1000.0, i / 160.0));
        return v;
    }();
    return g;
}

struct Worst
{
    double db = 0.0; // or degrees (phase)
    double hz = 0.0;
};

/** One setting of the rate gate: the prototype on the gate grid, which points are gated (the prototype above -20 dB
    of its largest value: DC, infinity, and around the corner at 1/8 octave, +-4 octaves), and the deviation of a
    linear part (Filter::responseAt) from the prototype or from another linear part there. */
struct GateSetting
{
    GateSetting (const Filter& f, double rate, const std::vector<std::complex<double>>& z) : unit (z)
    {
        const double floor = 0.1 * largest (f, rate);
        const auto& grid = gateGrid();
        for (std::size_t i = 0; i < grid.size(); ++i)
        {
            const auto p = prototype (f, rate, grid[i]);
            if (std::abs (p) > floor)
            {
                index.push_back (i);
                proto.push_back (p);
            }
        }
    }
    static double largest (const Filter& f, double rate)
    {
        const auto w = f.prototypeWeights();
        double m = std::max (std::abs (w[0]), std::abs (w[2]));
        const double fc = std::min (f.cutoffHz(), 0.45 * rate);
        for (int i = -32; i <= 32; ++i)
            m = std::max (m, std::abs (prototype (f, rate, fc * std::exp2 (i / 8.0))));
        return m;
    }
    /** |20 log10 (|H| / |reference|)|, worst over the gated points; reference: the prototype, or `other`. */
    Worst deviation (const Filter::Linear& l, const Filter::Linear* other = nullptr) const
    {
        Worst w;
        for (std::size_t j = 0; j < index.size(); ++j)
        {
            const auto z = unit[index[j]];
            const double ref = other != nullptr ? std::abs (Filter::responseAt (*other, z)) : std::abs (proto[j]);
            const double d = std::abs (20.0 * std::log10 (std::abs (Filter::responseAt (l, z)) / ref));
            if (! (d <= w.db)) // NaN counts as the worst
            {
                w.db = std::isfinite (d) ? d : 1e9;
                w.hz = gateGrid()[index[j]];
            }
        }
        return w;
    }
    /** |arg (H / reference)| in degrees, worst over the gated points; reference: the prototype, or `other`. */
    Worst phase (const Filter::Linear& l, const Filter::Linear* other = nullptr) const
    {
        Worst w;
        for (std::size_t j = 0; j < index.size(); ++j)
        {
            const auto z = unit[index[j]];
            const auto ref = other != nullptr ? Filter::responseAt (*other, z) : proto[j];
            const double d = std::abs (std::arg (Filter::responseAt (l, z) / ref)) * 180.0 / kPi;
            if (! (d <= w.db))
            {
                w.db = std::isfinite (d) ? d : 1e9;
                w.hz = gateGrid()[index[j]];
            }
        }
        return w;
    }
    const std::vector<std::complex<double>>& unit;
    std::vector<std::size_t> index;
    std::vector<std::complex<double>> proto;
};

/** The response of a filter to an impulse of amplitude `amp` (process, or processWithCutoff at `cutoff` >= 0) at
    `hz`, from n samples (the tail beyond n is below the double rounding for the settings the tests use). */
std::complex<double> impulseResponse (Filter& f, double rate, double hz, int n, float amp, float cutoff)
{
    f.reset();
    std::complex<double> acc = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const float x = i == 0 ? amp : 0.0f;
        const float y = cutoff >= 0.0f ? f.processWithCutoff (x, cutoff) : f.process (x);
        acc += static_cast<double> (y) * std::polar (1.0, -2.0 * kPi * hz * i / rate);
    }
    return acc / static_cast<double> (amp);
}

const char* modeName (int mode)
{
    static const char* const names[] { "none", "low", "band", "low+band", "high", "low+high", "band+high", "all" };
    return names[mode];
}
} // namespace

TEST_CASE ("filter: finite and bounded at every setting and internal rate, with full-scale noise", "[filter][stability][slow]")
{
    // every resonance, every mode combination, cutoffs from 0 to 2047 (Model A: across its converter's steps),
    // variation 0 / 0.5 / 1, every internal rate of 4.4: 3000 samples of full-scale noise each. Bound: 60 render
    // units (the largest output seen is about 13: Model B, resonance 15, band-pass, at its corner).
    constexpr float kBound = 60.0f;
    float largest = 0.0f;
    bst::Rng r (31);
    for (const Model m : { Model::A, Model::B })
        for (const double rate : kRates)
            for (const float var : { 0.0f, 0.5f, 1.0f })
            {
                if (m == Model::B && var > 0.0f)
                    continue; // variation is Model A's
                Filter f;
                f.prepare (m, rate, var);
                for (int res = 0; res < 16; ++res)
                    for (const float fc : { 0.0f, 1.0f, 200.5f, 511.0f, 512.0f, 1023.0f, 1024.0f, 1600.0f, 2047.0f })
                        for (std::uint8_t mode = 0; mode < 8; ++mode)
                        {
                            f.reset();
                            f.setCutoff (fc);
                            f.setResonance (res);
                            f.setMode (static_cast<std::uint8_t> (mode << 4));
                            for (int i = 0; i < 3000; ++i)
                            {
                                const float y = f.process (uniform (r, kInLo, kInHi));
                                largest = std::max (largest, std::abs (y));
                                if (! finiteAndBounded (y, kBound))
                                {
                                    INFO ("model " << (m == Model::A ? "A" : "B") << " rate " << rate << " variation " << var << " res " << res << " cutoff "
                                                   << fc << " mode " << int (mode) << " sample " << i << ": " << y);
                                    FAIL();
                                }
                            }
                        }
            }
    WARN ("largest filter output over all settings with full-scale noise: " << largest << " (bound " << kBound << ")");
}

TEST_CASE ("filter and output stage: a cutoff, resonance, mode or routing write every sample stays finite and bounded", "[filter][stability]")
{
    bst::Rng r (32);
    for (const Model m : { Model::A, Model::B })
        for (const double rate : kRates)
        {
            Filter f;
            f.prepare (m, rate, 0.5f);
            OutputStage o;
            o.prepare (m, rate, r.chance (50));
            for (int i = 0; i < 40000; ++i)
            {
                f.setCutoff (uniform (r, -10.0f, 2100.0f)); // also out of range: clamped
                if (r.chance (30))
                    f.setResonance (r.range (-1, 16));
                const auto mv = static_cast<std::uint8_t> (r.below (256));
                if (r.chance (20))
                {
                    f.setMode (mv);
                    o.setModeVolume (mv);
                    o.setRouting (static_cast<std::uint8_t> (r.below (256)));
                    o.setFilterStaticDc (f.staticOutput (o.staticFilterBusDc()));
                }
                const float y = f.process (o.filterBusLevel (uniform (r, -1.5f, 1.5f), uniform (r, 0.0f, 3.0f)));
                const float out = o.process (y, uniform (r, -1.5f, 1.5f), uniform (r, 0.0f, 3.0f));
                INFO ("model " << (m == Model::A ? "A" : "B") << " rate " << rate << " sample " << i);
                REQUIRE (finiteAndBounded (y, 60.0f));
                REQUIRE (finiteAndBounded (out, 10.0f));
            }
        }
}

TEST_CASE ("filter: after a loud input, silence decays below -120 dB with no limit cycle and no denormal", "[filter][stability][slow]")
{
    // 0.1 s of full-scale noise, then a constant input (0, or the voices' DC): the output must settle on the
    // constant's static output (Filter::staticOutput) to within 1e-6 (-120 dB re 1); no output sample on the way
    // is a subnormal number. No limit cycle: with input 0 the output ends exactly at 0 (the states are flushed
    // below 1e-15), with a constant input it ends on the static output within the float output's rounding and
    // moves by less than 1e-12 (-240 dB; what is left is the rounding of the double states at high resonance). Lowest and highest cutoffs (slowest decay: Model B at 15 Hz, resonance
    // 15) at every rate; 3 s is enough for every setting (measured below).
    bst::Rng r (33);
    double slowest = 0.0;
    for (const Model m : { Model::A, Model::B })
        for (const double rate : kRates)
            for (const int res : { 0, 15 })
                for (const float fc : { 0.0f, 2047.0f })
                    for (std::uint8_t mode = 1; mode < 8; ++mode)
                        for (const float dc : { 0.0f, 0.7f })
                        {
                            Filter f;
                            f.prepare (m, rate, 0.5f);
                            f.setCutoff (fc);
                            f.setResonance (res);
                            f.setMode (static_cast<std::uint8_t> (mode << 4));
                            for (int i = 0; i < static_cast<int> (rate * 0.1); ++i)
                                f.process (uniform (r, kInLo, kInHi));
                            const double target = f.staticOutput (dc);
                            const int n = static_cast<int> (rate * 3.0);
                            int settledAt = -1;
                            float last = 0.0f;
                            for (int i = 0; i < n; ++i)
                            {
                                const float y = f.process (dc);
                                REQUIRE (std::fpclassify (y) != FP_SUBNORMAL);
                                const bool within = std::abs (static_cast<double> (y) - target) < 1e-6;
                                if (within && settledAt < 0)
                                    settledAt = i;
                                if (! within)
                                    settledAt = -1;
                                last = y;
                            }
                            INFO ("model " << (m == Model::A ? "A" : "B") << " rate " << rate << " res " << res << " cutoff " << fc << " mode " << int (mode)
                                           << " dc " << dc << ": last " << last << ", target " << target);
                            REQUIRE (settledAt >= 0);
                            slowest = std::max (slowest, settledAt / rate);
                            // no limit cycle
                            double tail = 0.0;
                            float lo = 1e30f, hi = -1e30f;
                            for (int i = 0; i < 1000; ++i)
                            {
                                const float y = f.process (dc);
                                lo = std::min (lo, y);
                                hi = std::max (hi, y);
                                tail = std::max (tail, std::abs (static_cast<double> (y) - target));
                            }
                            if (dc > 0.0f)
                            {
                                CHECK (tail < 2e-7);     // the float output's own rounding of the target
                                CHECK (hi - lo < 1e-12f); // measured at most 1e-15: rounding of the double states (-300 dB), no cycle
                            }
                            else
                                CHECK (! (tail > 0.0)); // exactly 0: the states are flushed
                        }
    WARN ("slowest decay to within 1e-6 of the static output: " << slowest << " s (allowed 3 s)");
}

namespace
{
bool sameBits (double a, double b)
{
    std::uint64_t x = 0, y = 0;
    std::memcpy (&x, &a, sizeof x);
    std::memcpy (&y, &b, sizeof y);
    return x == y;
}
} // namespace

TEST_CASE ("filter: Model A up to register value 479.0 is the S3a form bit for bit, on setCutoff and on processWithCutoff (8.19.3, O9)",
           "[filter]")
{
    // Owner decision O9: the cutoff-step fix covers register values above 479 only (between 479 and 480 the corner is
    // interpolated between the two parts). The oracle is the S3a law itself, copied verbatim into its own translation
    // unit (S3aCutoffLaw.cpp) so the compiler rounds it as it rounded the S3a build (a replica written inside this
    // file was not exact under GCC at variation 0.37: a multiply-add fused in one place and not in the other). Every
    // quarter step from 0 to 479 at variation 0, 0.25, 0.37, 0.5, 0.75 and 1, and 200000 pseudo-random register values
    // in 0 .. 479.0 (479.0 and 300.1 included) at 400 pseudo-random variations: the corner of setCutoff
    // (cutoffCurveHz, and the stored corner after setCutoff) and the corner processWithCutoff computes on its own path
    // (cornerWithCutoffHz) have exactly the bits of the S3a law. Any change there, in the last bit, on either path, fails.
    namespace o = vs::bside::test::s3a;
    int bad = 0, n = 0;
    std::string first;
    auto check = [&] (Filter& f, double v, float var) {
        const auto vf = static_cast<float> (v);
        const bool ok = sameBits (Filter::cutoffCurveHz (Model::A, v, static_cast<double> (var)), o::cutoffCurveHzA (v, static_cast<double> (var)))
                        && [&] {
                               f.setCutoff (vf);
                               return sameBits (f.cutoffHz(), o::cutoffCurveHzA (static_cast<double> (vf), static_cast<double> (var)));
                           }()
                        && sameBits (f.cornerWithCutoffHz (vf), o::cornerWithCutoffHzA (vf, var));
        ++n;
        if (! ok && bad++ == 0)
            first = "register " + std::to_string (v) + " variation " + std::to_string (var);
    };
    for (const float var : { 0.0f, 0.25f, 0.37f, 0.5f, 0.75f, 1.0f })
    {
        Filter f;
        f.prepare (Model::A, 96000.0, var);
        for (int q = 0; q <= 479 * 4; ++q)
            check (f, q * 0.25, var);
    }
    std::mt19937_64 rng (7);
    std::uniform_real_distribution<double> rv (0.0, 479.0), rvar (0.0, 1.0);
    for (int k = 0; k < 400; ++k)
    {
        const auto var = static_cast<float> (rvar (rng));
        Filter f;
        f.prepare (Model::A, 96000.0, var);
        for (int j = 0; j < 500; ++j)
            check (f, j == 0 ? 479.0 : (j == 1 ? 300.1 : rv (rng)), var);
    }
    INFO ("first difference at " << first);
    CHECK (bad == 0);
    std::printf ("[s3a-law] Model A up to register value 479.0: %d of %d corners bit-identical to the S3a law on both paths\n", n - bad, n);
}

TEST_CASE ("filter: every resonance and cutoff law is pinned (a wrong constant fails)", "[filter]")
{
    // The fitted laws written out here once more (Filter.cpp; decisions "B-Side S3a"), checked through the class's
    // public reports (cutoffCurveHz, cutoffHz, q, prototypeWeights) at every register value, resonance and variation:
    // a change of any constant fails. Model B: the cubic cutoff curve and its 15 Hz floor, the cutoff factor and 1/Q per
    // resonance step, the three output weights. Model A: below code 480 the S3a ladder and curve (24 points), from 480
    // the converter's weight per bit, the join values of 480 .. 511 and the curve (129 points), shifted by variation
    // (decisions "B-Side Model A cutoff steps, scope 512"), Q at resonance 0 against the corner, the Q factor, cutoff factor and low-pass gain per resonance step,
    // the band-pass and high-pass weights.
    constexpr double kCubic[4] { 5.25089373e-09, 9.52640664e-05, 6.91631996, -1.13988415 };
    constexpr double kBInvQ[16] { 1.4121, 1.2927, 1.1832, 1.0851, 1.0043, 0.9202, 0.8436, 0.7748, 0.7032, 0.6444, 0.5904, 0.5420, 0.5027, 0.4604, 0.4232, 0.3883 };
    constexpr double kBFcRes[16] { 1.0000, 0.9983, 0.9969, 0.9952, 0.9946, 0.9929, 0.9922, 0.9914, 0.9903, 0.9894, 0.9891, 0.9881, 0.9875, 0.9868, 0.9867, 0.9858 };
    constexpr double kALowRatio = 2.1756; // codes 0 .. 479: the S3a ladder and curve (24 points)
    constexpr double kALowLogFc[24] { 5.566978, 5.601697, 5.794737, 5.830848, 5.952658, 7.166796, 7.832795, 8.205156, 8.463033, 8.749728, 8.914376, 9.091689,
                                    9.229615, 9.347138, 9.468028, 9.542380, 9.620053, 9.686958, 9.733824, 9.790228, 9.835870, 9.887333, 9.914261, 9.951000 };
    constexpr double kAConverter[11] { 0.000677536, 0.001300386, 0.002520950, 0.004900252, 0.009531922, 0.017761255, 0.033858608, 0.066655995, 0.128577338, 0.249785711, 0.484430046 }; // codes 480 ..
    constexpr double kAJoin[32] { 0.240074656, 0.240536530, 0.240935837, 0.241294777, 0.241666672, 0.242034619, 0.242619999, 0.243409451,
                                    0.244224166, 0.245050991, 0.245866650, 0.246581038, 0.247379271, 0.248182767, 0.248991804, 0.249790746,
                                    0.250766321, 0.251787836, 0.252868325, 0.253934267, 0.254970039, 0.256039093, 0.257083874, 0.258118306,
                                    0.259042431, 0.260039855, 0.261015547, 0.261965596, 0.262869040, 0.263844735, 0.264844312, 0.265784232 };
    constexpr double kALogFc[129] { 5.568762, 5.574051, 5.579520, 5.585102, 5.590843, 5.597733, 5.613662, 5.649298, 5.682199, 5.716583, 5.749633, 5.784669,
                                    5.799238, 5.805900, 5.812686, 5.818856, 5.825178, 5.834360, 5.857475, 5.879546, 5.900385, 5.922892, 5.941360, 6.091184,
                                    6.310404, 6.519868, 6.735299, 6.941595, 7.168982, 7.329803, 7.469615, 7.632934, 7.707134, 7.763385, 7.825549, 7.895722,
                                    7.971609, 8.049846, 8.133840, 8.205641, 8.261674, 8.308356, 8.349665, 8.391052, 8.431115, 8.474731, 8.529889, 8.591215,
                                    8.647933, 8.694001, 8.733191, 8.769271, 8.802955, 8.836176, 8.869572, 8.900264, 8.930406, 8.958206, 8.986429, 9.018792,
                                    9.051212, 9.083282, 9.114686, 9.142244, 9.167545, 9.191416, 9.213670, 9.234926, 9.255931, 9.277678, 9.300422, 9.323396,
                                    9.346121, 9.368434, 9.389309, 9.408517, 9.426244, 9.443287, 9.460551, 9.478162, 9.494880, 9.510347, 9.524757, 9.538788,
                                    9.553100, 9.567833, 9.582439, 9.596270, 9.609154, 9.621597, 9.633743, 9.645440, 9.656640, 9.666661, 9.675656, 9.685001,
                                    9.696134, 9.704555, 9.712976, 9.721397, 9.729819, 9.739656, 9.749791, 9.759926, 9.770061, 9.780196, 9.789827, 9.798028,
                                    9.806229, 9.814430, 9.822632, 9.830833, 9.839762, 9.849009, 9.858256, 9.867504, 9.876751, 9.885423, 9.890262, 9.895100,
                                    9.899939, 9.904778, 9.909616, 9.915451, 9.922053, 9.928654, 9.935256, 9.941858, 9.948459 };
    constexpr double kAQ0Hz[8] { 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0, 21000.0 };
    constexpr double kAQ0[8] { 0.79, 0.62, 0.55, 0.55, 0.651, 0.745, 0.764, 0.77 };
    constexpr double kAQRes[16] { 1.0000, 1.0355, 1.0735, 1.1122, 1.1510, 1.2076, 1.2697, 1.3393, 1.4313, 1.5222, 1.6307, 1.7792, 1.9363, 2.1375, 2.4440, 2.8952 };
    constexpr double kAFcRes[16] { 1.0000, 0.9944, 0.9814, 0.9792, 0.9746, 0.9672, 0.9571, 0.9526, 0.9397, 0.9322, 0.9257, 0.9117, 0.9067, 0.8981, 0.8847, 0.8710 };
    constexpr double kALowGain[16] { 1.0000, 1.0087, 1.0170, 1.0263, 1.0397, 1.0483, 1.0587, 1.0711, 1.0803, 1.0925, 1.1118, 1.1231, 1.1414, 1.1638, 1.1806, 1.1958 };
    auto near = [] (double x, double y) { return std::abs (x - y) <= 1e-9 * std::max (1.0, std::abs (y)); };
    auto q0 = [&] (double hz) {
        if (hz <= kAQ0Hz[0])
            return kAQ0[0];
        if (hz >= kAQ0Hz[7])
            return kAQ0[7];
        int i = 0;
        while (i < 6 && hz >= kAQ0Hz[i + 1])
            ++i;
        return kAQ0[i] + (kAQ0[i + 1] - kAQ0[i]) * std::log2 (hz / kAQ0Hz[i]) / std::log2 (kAQ0Hz[i + 1] / kAQ0Hz[i]);
    };
    const auto lowW = vs::bside::chip::render::ladderWeights (11, kALowRatio, true);
    int bad = 0;
    for (int v = 0; v < 2048; ++v)
    {
        const bool low = v < 480;
        double conv = 0.0;
        for (int b = 0; b < 11; ++b)
            conv += ((v >> b) & 1) != 0 ? (low ? lowW[static_cast<std::size_t> (b)] : kAConverter[b]) : 0.0;
        if (v >= 480 && v < 512)
            conv = kAJoin[v - 480];
        bad += near (Filter::modelACutoffConverter (v), conv) ? 0 : 1;
        const double cubic = ((kCubic[0] * v + kCubic[1]) * v + kCubic[2]) * v + kCubic[3];
        bad += near (Filter::cutoffCurveHz (Model::B, v, 0.5), std::max (15.0, cubic)) ? 0 : 1;
        for (const double var : { 0.0, 0.5, 1.0 })
        {
            const double n = low ? 23.0 : 128.0;
            const double x = std::clamp (conv + (var - 0.5) * 2.0 * Filter::kVariationShift, 0.0, 1.0) * n;
            const int i = std::min (static_cast<int> (n) - 1, static_cast<int> (x));
            const double* k = low ? kALowLogFc : kALogFc;
            bad += near (Filter::cutoffCurveHz (Model::A, v, var), std::exp (k[i] + (k[i + 1] - k[i]) * (x - i))) ? 0 : 1;
        }
    }
    CHECK (bad == 0);
    CHECK (near (Filter::kVariationShift, 0.06));
    for (const Model m : { Model::B, Model::A })
        for (const std::uint8_t mode : { Filter::kLowPass, Filter::kBandPass, Filter::kHighPass })
        {
            Filter f, base;
            f.prepare (m, 192000.0, 0.5f);
            base.prepare (m, 192000.0, 0.5f);
            f.setMode (mode);
            base.setMode (mode);
            for (int v = 0; v < 2048; v += 7)
            {
                f.setCutoff (static_cast<float> (v));
                base.setCutoff (static_cast<float> (v));
                const double hz0 = base.cutoffHz(), invQ0 = 1.0 / base.q();
                INFO ("model " << (m == Model::A ? "A" : "B") << " mode " << int (mode) << " FC " << v);
                CHECK (near (hz0, Filter::cutoffCurveHz (m, v, 0.5)));
                if (m == Model::A)
                    CHECK (near (base.q(), q0 (hz0)));
                for (int r = 0; r < 16; ++r)
                {
                    f.setResonance (r);
                    const auto ri = static_cast<std::size_t> (r);
                    const auto w = f.prototypeWeights();
                    INFO ("resonance " << r);
                    if (m == Model::B)
                    {
                        CHECK (near (f.cutoffHz(), hz0 * kBFcRes[ri]));
                        CHECK (near (1.0 / f.q(), kBInvQ[ri]));
                        CHECK (near (w[0], mode == Filter::kLowPass ? -0.997 : 0.0));
                        CHECK (near (w[1], mode == Filter::kBandPass ? 1.011 : 0.0));
                        CHECK (near (w[2], mode == Filter::kHighPass ? -1.025 : 0.0));
                    }
                    else
                    {
                        CHECK (near (f.cutoffHz(), hz0 * kAFcRes[ri]));
                        CHECK (near (1.0 / f.q(), invQ0 / kAQRes[ri]));
                        const double bandRes = 1.0 + 0.42 * (kALowGain[ri] - 1.0);
                        if (mode == Filter::kLowPass)
                            CHECK (near (w[0], -0.598556 * 1.10 * kALowGain[ri]));
                        if (mode == Filter::kBandPass)
                            CHECK ((near (w[0], 0.157448) && near (w[1], 0.59 * invQ0 * bandRes)));
                        if (mode == Filter::kHighPass)
                            CHECK ((near (w[0], 0.014064) && near (w[1], -0.20 * invQ0 * bandRes) && near (w[2], -0.59)));
                    }
                }
                f.setResonance (0);
            }
        }
    // a cutoff-only write updates the band-pass gain (it follows Q at resonance 0): the same as a fresh filter
    Filter c, d;
    c.prepare (Model::A, 96000.0, 0.5f);
    d.prepare (Model::A, 96000.0, 0.5f);
    c.setMode (Filter::kBandPass);
    c.setCutoff (1500.0f);
    c.setCutoff (400.0f);
    d.setCutoff (400.0f);
    d.setMode (Filter::kBandPass); // d's outputs are computed at 400; c's must have followed its cutoff writes
    float diff = 0.0f;
    for (int i = 0; i < 2000; ++i)
    {
        const auto x = static_cast<float> (std::sin (i * 0.05));
        diff = std::max (diff, std::abs (c.process (x) - d.process (x)));
    }
    CHECK (! (diff > 0.0f));
}

TEST_CASE ("filter: the rational tan, and a cutoff every sample (processWithCutoff)", "[filter]")
{
    // fastTan: relative error below 1e-8 up to 0.75 (cutoffs to 0.24 x the rate), below 3e-5 up to 1.42 (0.45 x)
    double worstLow = 0.0, worstHigh = 0.0;
    for (int i = 1; i <= 14200; ++i)
    {
        const double x = i * 1e-4;
        const double e = std::abs (Filter::fastTan (x) / std::tan (x) - 1.0);
        (x <= 0.75 ? worstLow : worstHigh) = std::max (x <= 0.75 ? worstLow : worstHigh, e);
    }
    CHECK (worstLow < 1e-8);
    CHECK (worstHigh < 3e-5);
    // In time: a cutoff swept every sample through processWithCutoff against setCutoff + process every sample, noise at
    // full scale (Model A's static functions at work), on a filter whose stored cutoff stays elsewhere (8.19.3: the
    // damping, band weights and variation of the cutoff given). The difference's rms against the output's: below
    // 10^(0.1/20) - 1 (the 0.1 dB of 8.19.3). Model A at variation 0, 0.5 and 1 and at resonance 0 and 12.
    bst::Rng r (37);
    double worstRel = 0.0;
    for (const Model m : { Model::B, Model::A })
        for (const float var : { 0.0f, 0.5f, 1.0f })
            for (const int res : { 0, 12 })
                for (const std::uint8_t mode : { std::uint8_t { 0x10 }, std::uint8_t { 0x20 }, std::uint8_t { 0x70 } })
                {
                    if (m == Model::B && var > 0.0f)
                        continue;
                    Filter a, b;
                    a.prepare (m, 96000.0, var);
                    b.prepare (m, 96000.0, var);
                    b.setCutoff (1800.0f); // the stored cutoff, far from the swept one
                    for (Filter* f : { &a, &b })
                    {
                        f->setMode (mode);
                        f->setResonance (res);
                    }
                    double num = 0.0, den = 0.0;
                    for (int i = 0; i < 40000; ++i)
                    {
                        const float fc = 700.0f + 600.0f * static_cast<float> (std::sin (i * 0.0007));
                        const float x = m == Model::A ? uniform (r, 0.0f, 2.1f) : uniform (r, -1.0f, 1.0f);
                        a.setCutoff (fc);
                        const double ya = a.process (x);
                        const double yb = b.processWithCutoff (x, fc);
                        if (i >= 2000)
                        {
                            num += (ya - yb) * (ya - yb);
                            den += ya * ya;
                        }
                    }
                    const double rel = std::sqrt (num / den);
                    INFO ("model " << (m == Model::A ? "A" : "B") << " variation " << var << " resonance " << res << " mode " << int (mode));
                    CHECK (rel < 0.0116);
                    worstRel = std::max (worstRel, rel);
                }
    WARN ("processWithCutoff against setCutoff + process, swept cutoff and noise: largest relative rms difference " << worstRel
                                                                                                                     << " (allowed 0.0116)");
}

namespace
{
/** The phase gate's exceptions (8.19.3 "Phase": a setting that cannot meet 30 degrees at no per-sample cost is gated
    at its figure plus 2 degrees). Seven settings, all at 88.2 and 96 kHz, all at 20 kHz (the band's top, where the
    prototype is just above the gate's -20 dB), low cutoffs, in the two modes whose prototype has its zero at infinity
    next to a band term (band-pass; low + band), both models. The magnitude design fixes the numerator's zeros there
    (Filter.h "RATE"); of its two factors the one on the prototype's side is the nearer (the other is about 180 degrees
    off), so a smaller figure needs another magnitude design or a third coefficient (per-sample cost). Figure + 2,
    rounded up to a tenth; the figure is the worst over every resonance, cutoff and variation of the setting. */
double phaseAllowed (Model m, double rate, int mode)
{
    constexpr double kAllowedPhase = 30.0;
    const bool r88 = rate < 90000.0, r96 = rate > 90000.0 && rate < 100000.0;
    if (m == Model::B && mode == 2)
        return r88 ? 35.5 : (r96 ? 32.7 : kAllowedPhase); // 33.42 deg at FC 244 res 2; 30.62 at 96 kHz (20 kHz)
    if (m == Model::B && mode == 3 && r88)
        return 33.8; // 31.79 deg at FC 312 res 0 (20 kHz); 29.25 at 96 kHz: within 30
    if (m == Model::A && mode == 2)
        return r88 ? 35.7 : (r96 ? 32.9 : kAllowedPhase); // 33.67 deg at FC 672 res 15 var 0.5; 30.83 at 96 kHz (20 kHz)
    if (m == Model::A && mode == 3)
        return r88 ? 35.0 : (r96 ? 32.3 : kAllowedPhase); // 32.99 deg at FC 308 res 1 var 1; 30.26 at 96 kHz (20 kHz)
    return kAllowedPhase;
}

// For every internal rate of 4.4, mode combination 1..7, resonance 0..15, cutoff 0, 4, ..., 2044, 2047 (Model A at
// variation 0, 0.5 and 1): the response of the filter's linear part (Filter::linearPart, the per-sample code's own
// coefficients; that this is the class's response is the next test's) against its analog prototype (corner, Q and
// weights as the class reports them), 20 Hz .. 20 kHz where the prototype is above -20 dB of its largest value:
// magnitude within 0.5 dB, phase within 30 degrees (phaseAllowed: the named exceptions). processWithCutoff's linear
// part (Filter::linearPartWithCutoff) at the same cutoff, on a filter whose stored cutoff is elsewhere, against
// setCutoff's: magnitude within 0.1 dB, phase within 1 degree (measured at most 0.8: Model A, 88.2 kHz). Prints the worst per model, rate and mode.
void rateGate (Model m)
{
    constexpr double kAllowed = 0.5, kAllowedCut = 0.1, kAllowedCutPhase = 1.0;
    double worstAll = 0.0, worstCutAll = 0.0, worstPhaseAll = 0.0, worstCutPhaseAll = 0.0;
    std::string atPhaseAll;
    for (const double rate : kRates)
    {
        std::vector<std::complex<double>> unit;
        for (const double hz : gateGrid())
            unit.push_back (std::polar (1.0, 2.0 * kPi * hz / rate));
        for (int mode = 1; mode < 8; ++mode)
        {
            Worst worst, worstCut, worstPhase, worstCutPhase;
            std::string at, atCut, atPhase, atCutPhase;
            for (const float var : { 0.0f, 0.5f, 1.0f })
            {
                if (m == Model::B && var > 0.0f)
                    continue;
                Filter f, other;
                f.prepare (m, rate, var);
                other.prepare (m, rate, var);
                f.setMode (static_cast<std::uint8_t> (mode << 4));
                other.setMode (static_cast<std::uint8_t> (mode << 4));
                other.setCutoff (1500.0f);
                for (int res = 0; res < 16; ++res)
                {
                    f.setResonance (res);
                    other.setResonance (res);
                    for (int v = 0; v <= 2048; v += 4)
                    {
                        const auto fc = static_cast<float> (std::min (v, 2047));
                        f.setCutoff (fc);
                        const auto lin = f.linearPart();
                        const auto cut = other.linearPartWithCutoff (fc);
                        const GateSetting gs (f, rate, unit);
                        auto keep = [&] (const Worst& d, Worst& w, std::string& where) {
                            if (d.db > w.db)
                            {
                                w = d;
                                char buf[96];
                                std::snprintf (buf, sizeof buf, "FC %g res %d var %g at %.0f Hz", static_cast<double> (fc), res, static_cast<double> (var), d.hz);
                                where = buf;
                            }
                        };
                        keep (gs.deviation (lin), worst, at);
                        keep (gs.deviation (cut, &lin), worstCut, atCut);
                        keep (gs.phase (lin), worstPhase, atPhase);
                        keep (gs.phase (cut, &lin), worstCutPhase, atCutPhase);
                    }
                }
            }
            const double allowedPhase = phaseAllowed (m, rate, mode);
            INFO ("model " << (m == Model::A ? "A" : "B") << " rate " << rate << " mode " << modeName (mode) << ": " << worst.db << " dB at " << at
                           << "; processWithCutoff " << worstCut.db << " dB at " << atCut << "; phase " << worstPhase.db << " deg at " << atPhase
                           << " (allowed " << allowedPhase << "); processWithCutoff phase " << worstCutPhase.db << " deg at " << atCutPhase);
            CHECK (worst.db <= kAllowed);
            CHECK (worstCut.db <= kAllowedCut);
            CHECK (worstPhase.db <= allowedPhase);
            CHECK (worstCutPhase.db <= kAllowedCutPhase);
            worstAll = std::max (worstAll, worst.db);
            worstCutAll = std::max (worstCutAll, worstCut.db);
            worstCutPhaseAll = std::max (worstCutPhaseAll, worstCutPhase.db);
            if (worstPhase.db > worstPhaseAll)
            {
                worstPhaseAll = worstPhase.db;
                atPhaseAll = std::to_string (static_cast<int> (rate)) + " Hz " + modeName (mode) + " " + atPhase;
            }
            std::printf ("[rate] model %s %6.0f Hz %-9s worst %.3f dB (%s); processWithCutoff %.3f dB (%s)\n", m == Model::A ? "A" : "B", rate,
                         modeName (mode), worst.db, at.c_str(), worstCut.db, atCut.c_str());
            std::printf ("[rate] model %s %6.0f Hz %-9s phase %.2f deg (%s; allowed %.1f); processWithCutoff phase %.3f deg (%s)\n",
                         m == Model::A ? "A" : "B", rate, modeName (mode), worstPhase.db, atPhase.c_str(), allowedPhase, worstCutPhase.db, atCutPhase.c_str());
        }
    }
    std::printf ("[rate] model %s, worst over every setting: %.3f dB (allowed %.1f); processWithCutoff against setCutoff %.3f dB (allowed %.1f)\n",
                 m == Model::A ? "A" : "B", worstAll, kAllowed, worstCutAll, kAllowedCut);
    std::printf ("[rate] model %s, phase: worst %.2f deg (%s; allowed 30 but for the named exceptions); processWithCutoff against setCutoff "
                 "%.3f deg (allowed %.1f)\n",
                 m == Model::A ? "A" : "B", worstPhaseAll, atPhaseAll.c_str(), worstCutPhaseAll, kAllowedCutPhase);
}
} // namespace

TEST_CASE ("filter: Model B's response does not depend on the internal rate: within 0.5 dB and 30 degrees of the analog prototype (8.19.3)",
           "[filter][rate][slow]")
{
    rateGate (Model::B);
}

TEST_CASE ("filter: Model A's linear response does not depend on the internal rate: within 0.5 dB and 30 degrees of the analog prototype (8.19.3)",
           "[filter][rate][slow]")
{
    rateGate (Model::A);
}

TEST_CASE ("filter: the linear part the rate gate measures is the class's own response (impulse at sample points)", "[filter][rate][slow]")
{
    // Filter::response (linearPart ()) and (linearPartWithCutoff (FC)) against the DFT of the class's impulse response
    // through process and processWithCutoff (amplitude 1e-6, where Model A's static functions are linear to 1e-7), at
    // 6 frequencies, random settings over every rate, mode, resonance and the register range (corners from
    // 15 Hz: 1 s of response, -150 dB of decay at the slowest). Relative to the largest magnitude: below 1e-4.
    bst::Rng r (41);
    double worst = 0.0;
    for (int t = 0; t < 48; ++t)
    {
        const Model m = t % 2 == 0 ? Model::A : Model::B;
        const double rate = kRates[r.below (7)];
        const float var = static_cast<float> (r.below (3)) * 0.5f;
        const auto mode = static_cast<std::uint8_t> ((1 + r.below (7)) << 4);
        const int res = r.range (0, 15);
        const float fc = t < 4 ? static_cast<float> (t) : uniform (r, 0.0f, 2047.0f);
        const float stored = uniform (r, 0.0f, 2047.0f);
        Filter f;
        f.prepare (m, rate, var);
        f.setMode (mode);
        f.setResonance (res);
        f.setCutoff (fc);
        const auto lin = f.linearPart();
        Filter g;
        g.prepare (m, rate, var);
        g.setMode (mode);
        g.setResonance (res);
        g.setCutoff (stored);
        const auto cut = g.linearPartWithCutoff (fc);
        const float amp = 1e-6f; // both models' static terms are negligible at this level
        const int n = static_cast<int> (rate);
        double largest = 0.0, err = 0.0, errCut = 0.0;
        for (const double hz : { 20.0, 200.0, 1000.0, 4000.0, 12000.0, 20000.0 })
            largest = std::max ({ largest, std::abs (Filter::response (lin, hz, rate)), std::abs (Filter::response (cut, hz, rate)) });
        for (const double hz : { 20.0, 200.0, 1000.0, 4000.0, 12000.0, 20000.0 })
        {
            err = std::max (err, std::abs (impulseResponse (f, rate, hz, n, amp, -1.0f) - Filter::response (lin, hz, rate)));
            errCut = std::max (errCut, std::abs (impulseResponse (g, rate, hz, n, amp, fc) - Filter::response (cut, hz, rate)));
        }
        INFO ("model " << (m == Model::A ? "A" : "B") << " rate " << rate << " variation " << var << " mode " << int (mode) << " res " << res << " FC " << fc);
        CHECK (err < 1e-4 * largest);
        CHECK (errCut < 1e-4 * largest);
        worst = std::max ({ worst, err / largest, errCut / largest });
    }
    WARN ("largest relative difference between the closed-form response and the impulse response: " << worst << " (allowed 1e-4)");
}

TEST_CASE ("filter: Model A's processWithCutoff follows the mapping at and around the converter's boundaries (8.19.3)", "[filter][rate][slow]")
{
    // The cutoff converter falls back at every multiple of 32 (Filter.cpp kAConverter). processWithCutoff computes the
    // corner from the register value exactly as setCutoff does and reads only the parameters that depend smoothly on
    // the corner from its table (Filter.h "processWithCutoff"), so a fall-back is never interpolated across: at every
    // boundary b (32 .. 2016), at b - 1, b - 0.5, b, b + 0.5 and b + 1 (a Smooth register value between two codes
    // takes the converter value between theirs), every internal rate of 4.4, every mode sum, resonance 0, 8 and 15 and
    // variation 0, 0.5 and 1, its linear part matches setCutoff's within 0.05 dB and 1 degree over the rate gate's band.
    constexpr double kAllowedDb = 0.05, kAllowedDeg = 1.0;
    Worst worstDb, worstDeg;
    std::string atDb, atDeg;
    for (const double rate : kRates)
    {
        std::vector<std::complex<double>> unit;
        for (const double hz : gateGrid())
            unit.push_back (std::polar (1.0, 2.0 * kPi * hz / rate));
        for (int mode = 1; mode < 8; ++mode)
            for (const float var : { 0.0f, 0.5f, 1.0f })
                for (const int res : { 0, 8, 15 })
                {
                    Filter f, other;
                    for (Filter* x : { &f, &other })
                    {
                        x->prepare (Model::A, rate, var);
                        x->setMode (static_cast<std::uint8_t> (mode << 4));
                        x->setResonance (res);
                    }
                    other.setCutoff (1500.0f);
                    for (int b = 32; b < 2048; b += 32)
                        for (const float dv : { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f })
                        {
                            const float fc = std::min (2047.0f, static_cast<float> (b) + dv);
                            f.setCutoff (fc);
                            const auto lin = f.linearPart();
                            const auto cut = other.linearPartWithCutoff (fc);
                            const GateSetting gs (f, rate, unit);
                            const auto d = gs.deviation (cut, &lin), p = gs.phase (cut, &lin);
                            char buf[96];
                            std::snprintf (buf, sizeof buf, "%.0f Hz mode %d FC %g res %d var %g", rate, mode, static_cast<double> (fc), res,
                                           static_cast<double> (var));
                            if (d.db > worstDb.db)
                            {
                                worstDb = d;
                                atDb = buf;
                            }
                            if (p.db > worstDeg.db)
                            {
                                worstDeg = p;
                                atDeg = buf;
                            }
                        }
                }
    }
    INFO ("worst " << worstDb.db << " dB at " << atDb << "; " << worstDeg.db << " deg at " << atDeg);
    CHECK (worstDb.db <= kAllowedDb);
    CHECK (worstDeg.db <= kAllowedDeg);
    std::printf ("[boundaries] Model A processWithCutoff against setCutoff at the converter's boundaries: %.4f dB (%s; allowed %.2f), "
                 "%.3f deg (%s; allowed %.1f)\n",
                 worstDb.db, atDb.c_str(), kAllowedDb, worstDeg.db, atDeg.c_str(), kAllowedDeg);
}

TEST_CASE ("filter: processWithCutoff follows a mode, resonance, rate or variation change after its table was built", "[filter]")
{
    // Its table is built at the first processWithCutoff after such a change (Filter.h): a filter that has used it and is
    // then changed must give exactly what a fresh filter with the new setting gives.
    for (const Model m : { Model::A, Model::B })
    {
        auto same = [] (const Filter::Linear& x, const Filter::Linear& y) {
            return ! (x.a11 < y.a11 || x.a11 > y.a11 || x.a12 < y.a12 || x.a12 > y.a12 || x.ox < y.ox || x.ox > y.ox || x.o1 < y.o1 || x.o1 > y.o1
                      || x.o2 < y.o2 || x.o2 > y.o2);
        };
        auto fresh = [m] (double rate, float var, std::uint8_t mode, int res) {
            Filter f;
            f.prepare (m, rate, var);
            f.setMode (mode);
            f.setResonance (res);
            return f.linearPartWithCutoff (900.0f);
        };
        Filter f;
        f.prepare (m, 96000.0, 0.5f);
        f.setMode (0x10);
        (void) f.linearPartWithCutoff (900.0f); // builds the table
        f.setMode (0x60);
        INFO ("model " << (m == Model::A ? "A" : "B"));
        CHECK (same (f.linearPartWithCutoff (900.0f), fresh (96000.0, 0.5f, 0x60, 0)));
        f.setResonance (13);
        CHECK (same (f.linearPartWithCutoff (900.0f), fresh (96000.0, 0.5f, 0x60, 13)));
        f.prepare (m, 192000.0, 0.5f);
        CHECK (same (f.linearPartWithCutoff (900.0f), fresh (192000.0, 0.5f, 0x60, 13)));
        f.setVariation (0.0f);
        CHECK (same (f.linearPartWithCutoff (900.0f), fresh (192000.0, 0.0f, 0x60, 13)));
        f.setCutoff (300.0f); // the stored cutoff does not enter
        CHECK (same (f.linearPartWithCutoff (900.0f), fresh (192000.0, 0.0f, 0x60, 13)));
    }
}

TEST_CASE ("filter: a processWithCutoff table taken from another filter is the rebuilt one bit for bit, and a stale one is refused", "[filter]")
{
    // Filter::adoptCutTable (ChipVoice takes the table after a resonance write instead of rebuilding it): for every
    // resonance and mode of both models the linear part over the whole register (every knot of the table) has the bits
    // of a filter that built its own; a table of another resonance, mode, rate or model, or one not built, is refused.
    auto same = [] (const Filter::Linear& x, const Filter::Linear& y) {
        return sameBits (x.a11, y.a11) && sameBits (x.a12, y.a12) && sameBits (x.a21, y.a21) && sameBits (x.a22, y.a22) && sameBits (x.a1x, y.a1x)
               && sameBits (x.a2x, y.a2x) && sameBits (x.ox, y.ox) && sameBits (x.o1, y.o1) && sameBits (x.o2, y.o2);
    };
    auto make = [] (Model m, double rate, int res, int mode, float cutoff, float variation) {
        Filter f;
        f.prepare (m, rate, variation);
        f.setCutoff (cutoff);
        f.setMode (static_cast<std::uint8_t> (mode << 4));
        f.setResonance (res);
        return f;
    };
    int differing = 0, notTaken = 0, staleTaken = 0, checked = 0;
    for (const Model m : { Model::A, Model::B })
        for (const double rate : { 88200.0, 96000.0, 192000.0 })
            for (int mode = 0; mode < 8; ++mode)
                for (int res = 0; res < 16; ++res)
                {
                    // the donor's stored cutoff and variation differ: the table does not depend on them
                    Filter donor = make (m, rate, res, mode, 300.0f, 0.2f);
                    Filter taker = make (m, rate, (res + 5) % 16, mode, 1500.0f, 0.5f);
                    Filter built = make (m, rate, res, mode, 1500.0f, 0.5f);
                    (void) taker.linearPartWithCutoff (900.0f); // a table of the old resonance, out of date after the write
                    taker.setResonance (res);
                    staleTaken += taker.adoptCutTable (donor) ? 1 : 0; // not built yet
                    (void) donor.linearPartWithCutoff (900.0f);
                    notTaken += taker.adoptCutTable (donor) && taker.cutTableValid() ? 0 : 1;
                    for (int v = 0; v < 2048; v += 16)
                    {
                        const auto fc = static_cast<float> (v) + 0.5f;
                        differing += same (taker.linearPartWithCutoff (fc), built.linearPartWithCutoff (fc)) ? 0 : 1;
                        ++checked;
                    }
                    const Model other = m == Model::A ? Model::B : Model::A;
                    for (Filter stale : { make (m, rate, (res + 1) % 16, mode, 300.0f, 0.5f), make (m, rate, res, (mode + 1) % 8, 300.0f, 0.5f),
                                          make (m, rate + 1000.0, res, mode, 300.0f, 0.5f), make (m, rate - 1000.0, res, mode, 300.0f, 0.5f),
                                          make (other, rate, res, mode, 300.0f, 0.5f) })
                    {
                        (void) stale.linearPartWithCutoff (900.0f);
                        Filter f = make (m, rate, res, mode, 1500.0f, 0.5f);
                        staleTaken += f.adoptCutTable (stale) || f.cutTableValid() ? 1 : 0;
                    }
                }
    CHECK (checked == 2 * 3 * 8 * 16 * 128);
    CHECK (notTaken == 0);
    CHECK (differing == 0);
    CHECK (staleTaken == 0);
}

TEST_CASE ("filter: adoptCutTable takes nothing when the table is up to date, nor from the filter itself", "[filter]")
{
    for (const Model m : { Model::A, Model::B })
    {
        Filter donor, f;
        donor.prepare (m, 96000.0, 0.5f);
        f.prepare (m, 96000.0, 0.5f);
        CHECK_FALSE (f.adoptCutTable (f)); // out of date: stays so
        CHECK_FALSE (f.cutTableValid());
        (void) donor.linearPartWithCutoff (900.0f);
        (void) f.linearPartWithCutoff (900.0f);
        CHECK_FALSE (f.adoptCutTable (donor)); // no copy when it is not needed
        CHECK_FALSE (f.adoptCutTable (f));
        CHECK (f.cutTableValid());
    }
}

TEST_CASE ("filter: every pole inside the unit circle at every register value, resonance, variation and rate", "[filter][stability]")
{
    // The spectral radius of the state matrix of setCutoff's mapping and of processWithCutoff's (at every register
    // value and half-way between), Model A at variation 0, 0.5 and 1: below 1. Printed: the largest (the slowest decay:
    // 15 Hz at 384 kHz).
    double largest = 0.0;
    for (const Model m : { Model::A, Model::B })
        for (const double rate : kRates)
            for (const float var : { 0.0f, 0.5f, 1.0f })
            {
                if (m == Model::B && var > 0.0f)
                    continue;
                Filter f;
                f.prepare (m, rate, var);
                f.setMode (0x70);
                for (int res = 0; res < 16; ++res)
                {
                    f.setResonance (res);
                    for (int v = 0; v < 2048; ++v)
                    {
                        f.setCutoff (static_cast<float> (v));
                        const double a = Filter::spectralRadius (f.linearPart());
                        const double b = Filter::spectralRadius (f.linearPartWithCutoff (static_cast<float> (v)));
                        const double c = Filter::spectralRadius (f.linearPartWithCutoff (static_cast<float> (v) + 0.5f));
                        const double worst = std::max ({ a, b, c });
                        if (! (worst < 1.0))
                        {
                            INFO ("model " << (m == Model::A ? "A" : "B") << " rate " << rate << " variation " << var << " res " << res << " FC " << v
                                           << ": spectral radius " << a << " / " << b << " / " << c);
                            FAIL();
                        }
                        largest = std::max (largest, worst);
                    }
                }
            }
    WARN ("largest spectral radius: " << largest);
}

TEST_CASE ("output stage: a volume write with held voices: volume DC off does not move the output's DC (nor a routing write), on steps it as the mixer does", "[output]")
{
    // 8.4.4 (orchestrator's reading): with volumeDc off a volume write with held voices changes the DC at the stage's
    // output by less than -60 dBFS, on both paths, and so does a routing write with silent voices. A held triangle
    // (110 Hz, full envelope, through the voice bend) sounds on the direct path or through the low-pass; the DC is the
    // mean over ten periods, 3 s after the voice starts (the board high-pass has settled) and right after the write.
    // The write goes 15 -> 6 (a target other than 0: a volume applied before the board high-pass, or twice, would step
    // the DC). With volumeDc on the same write steps the DC as the chip does: the mixer's DC step (OutputStage::
    // mixerOutput, its mean over the same windows) through the board high-pass (1.196 Hz: the mean of its step response
    // over the window), within 3 %. Both ways the audio (its rms once the high-pass has settled again) scales by the
    // volume's level ratio, within 2 %.
    for (const Model m : { Model::A, Model::B })
        for (const bool routed : { false, true })
            for (const bool vdc : { false, true })
            {
                const double rate = 96000.0;
                Filter f;
                f.prepare (m, rate, 0.5f);
                f.setCutoff (1500.0f);
                OutputStage o;
                o.prepare (m, rate, vdc);
                auto setRegs = [&] (std::uint8_t routing, std::uint8_t mv) {
                    f.setMode (mv);
                    o.setRouting (routing);
                    o.setModeVolume (mv);
                    o.setFilterStaticDc (f.staticOutput (o.staticFilterBusDc()));
                };
                setRegs (routed ? 0x01 : 0x00, 0x1f);
                double phase = 0.0, mixMean = 0.0, rms = 0.0;
                auto run = [&] (double seconds, bool measure) {
                    double sum = 0.0, mix = 0.0, sq = 0.0;
                    const int n = static_cast<int> (seconds * rate);
                    for (int i = 0; i < n; ++i)
                    {
                        phase += 110.0 / rate;
                        phase -= std::floor (phase);
                        const float u = static_cast<float> (2.0 * std::abs (phase - 0.5) - 0.5); // triangle +-0.5
                        const auto v = static_cast<float> (vs::bside::chip::render::shapeVoice (m, static_cast<double> (u), 1.0));
                        const float fOut = f.process (o.filterBusLevel (routed ? v : 0.0f, routed ? 1.0f : 0.0f));
                        mix += o.mixerOutput (fOut, routed ? 0.0f : v, routed ? 0.0f : 1.0f);
                        const double y = o.process (fOut, routed ? 0.0f : v, routed ? 0.0f : 1.0f);
                        sum += y;
                        sq += y * y;
                    }
                    mixMean = mix / n;
                    rms = std::sqrt (std::max (0.0, sq / n - (sum / n) * (sum / n)));
                    return measure ? sum / n : 0.0;
                };
                // windows of exactly ten periods (90.9 ms): the triangle's own mean is 0 there, so what is left is DC
                run (3.0, false);
                const double before = run (10.0 / 110.0, true);
                const double mixBefore = mixMean, rmsBefore = rms, levelBefore = o.volumeLevel();
                setRegs (routed ? 0x01 : 0x00, 0x16); // volume 15 -> 6
                const double after = run (10.0 / 110.0, true); // right after the write: a DC step would show here
                run (0.5, false);
                run (10.0 / 110.0, true); // the audio, once the high-pass has settled again
                const double rmsRatio = rms / rmsBefore, levelRatio = o.volumeLevel() / levelBefore;
                const double mixStep = mixMean - mixBefore;
                const double stepDb = 20.0 * std::log10 (std::abs (after - before) + 1e-12);
                // the board high-pass's step response a^(k+1), averaged over the window
                const double hpA = std::exp (-2.0 * kPi * 1.196 / rate);
                const int window = static_cast<int> (10.0 / 110.0 * rate);
                const double hpMean = hpA * (1.0 - std::pow (hpA, window)) / (1.0 - hpA) / window;
                INFO ("model " << (m == Model::A ? "A" : "B") << (routed ? " low-pass" : " direct") << " volume DC " << vdc << ": DC step " << after - before
                               << " (" << stepDb << " dBFS); the mixer's " << mixStep << " x the high-pass's " << hpMean);
                CHECK (std::abs (rmsRatio / levelRatio - 1.0) < 0.02); // the volume scales the audio once, both ways
                CHECK (levelRatio < 0.6);
                if (! vdc)
                    CHECK (stepDb < -60.0);
                else
                {
                    REQUIRE (std::abs (mixStep) > 0.01);
                    CHECK (std::abs ((after - before) / (mixStep * hpMean) - 1.0) < 0.03);
                }
            }
    // routing writes with silent voices, volume DC off
    for (const Model m : { Model::A, Model::B })
    {
        Filter f;
        f.prepare (m, 96000.0, 0.5f);
        f.setCutoff (1500.0f);
        OutputStage o;
        o.prepare (m, 96000.0, false);
        double worst = -300.0;
        double previous = 0.0;
        bool first = true;
        for (const int routingInt : { 0x00, 0x01, 0x03, 0x07, 0x00, 0x04 })
        {
            const auto routing = static_cast<std::uint8_t> (routingInt);
            f.setMode (0x1f);
            o.setRouting (routing);
            o.setModeVolume (0x1f);
            o.setFilterStaticDc (f.staticOutput (o.staticFilterBusDc()));
            double sum = 0.0;
            for (int i = 0; i < 96000; ++i)
            {
                const float y = o.process (f.process (o.filterBusLevel (0.0f, 0.0f)), 0.0f, 0.0f);
                if (i >= 48000)
                    sum += y;
            }
            const double dc = sum / 48000.0;
            if (! first)
                worst = std::max (worst, 20.0 * std::log10 (std::abs (dc - previous) + 1e-12));
            first = false;
            previous = dc;
        }
        INFO ("model " << (m == Model::A ? "A" : "B") << ": largest DC change after a routing write " << worst << " dBFS");
        CHECK (worst < -60.0);
    }
}

namespace
{
/** One condition of the Shared test: n chips with identical held routed voices (oscillator 1 at envelope `level`: a
    triangle or a sawtooth of +-0.5 at `hz`), a cutoff, resonance and mode, volume DC on or off. */
struct SharedCase
{
    const char* name;
    float level;
    bool saw;
    double hz;
    float cutoff;
    int res;
    std::uint8_t mode;
    bool vdc;
};
/** Per Note (n filters) or Shared (one filter, OutputStage.h "SHARED"): the summed output's DC step on a 0 -> 15
    volume write (the mean over ten periods right after against right before, after 1 s), and in a second run at
    volume 15 the output's mean and the rms of its audio over ten periods after 1 s. */
struct SharedRun
{
    double dcStep = 0.0, mean = 0.0, rms = 0.0;
};
SharedRun sharedRun (Model m, int n, bool shared, const SharedCase& sc)
{
    const double rate = 96000.0, hz = sc.hz;
    const float env = sc.level;
    SharedRun result;
    for (const bool audioRun : { false, true })
    {
        std::vector<Filter> fs (static_cast<std::size_t> (shared ? 1 : n));
        for (auto& f : fs)
        {
            f.prepare (m, rate, 0.5f);
            f.setCutoff (sc.cutoff);
            f.setResonance (sc.res);
        }
        std::vector<OutputStage> st (static_cast<std::size_t> (n));
        for (auto& o : st)
            o.prepare (m, rate, sc.vdc);
        auto regs = [&] (std::uint8_t mv) {
            for (auto& f : fs)
                f.setMode (mv);
            for (auto& o : st)
            {
                o.setRouting (0x01);
                o.setModeVolume (mv);
                o.setFilterStaticDc (fs[0].staticOutput (o.staticFilterBusDc()));
            }
        };
        regs (audioRun ? static_cast<std::uint8_t> (sc.mode | 0x0f) : sc.mode);
        double phase = 0.0;
        auto run = [&] (double seconds, double& sumSq) {
            const int len = static_cast<int> (seconds * rate);
            double sum = 0.0;
            for (int i = 0; i < len; ++i)
            {
                phase += hz / rate;
                phase -= std::floor (phase);
                const double wave = sc.saw ? phase - 0.5 : 2.0 * std::abs (phase - 0.5) - 0.5;
                const auto u = static_cast<float> (wave * static_cast<double> (env));
                const auto v = static_cast<float> (vs::bside::chip::render::shapeVoice (m, static_cast<double> (u), static_cast<double> (env)));
                double y = 0.0;
                if (! shared)
                    for (std::size_t c = 0; c < st.size(); ++c)
                        y += st[c].process (fs[c].process (st[c].filterBusLevel (v, env)), 0.0f, 0.0f);
                else
                {
                    auto in = static_cast<float> (st[0].staticFilterBusDc());
                    for (auto& o : st)
                        in += o.filterBusAc (v, env);
                    const float share = OutputStage::sharedFilterShare (fs[0].process (in), fs[0].staticOutput (st[0].staticFilterBusDc()), n);
                    for (auto& o : st)
                        y += o.process (share, 0.0f, 0.0f);
                }
                sum += y;
                sumSq += y * y;
            }
            return sum / len;
        };
        double sq = 0.0;
        run (1.0, sq);
        sq = 0.0;
        const double before = run (10.0 / hz, sq);
        if (audioRun)
        {
            result.mean = before;
            result.rms = std::sqrt (sq / static_cast<int> (10.0 / hz * rate) - before * before);
            continue;
        }
        regs (static_cast<std::uint8_t> (sc.mode | 0x0f));
        result.dcStep = run (10.0 / hz, sq) - before;
    }
    return result;
}
} // namespace

TEST_CASE ("filter and output stage: the Shared topology's DC and audio for 1 to 16 chips (OutputStage.h SHARED)", "[filter][output][slow]")
{
    // OutputStage.h "SHARED": n = 1 is Per Note exactly; Model B (a linear filter): n Shared chips give the output of n
    // Per Note chips, n = 1 .. 16, in every condition below: with volume DC on, the DC step of a volume write with held
    // routed voices within 0.05 dB; with it off (no step: OutputStage.h), the output's mean within 0.05 dB or 1e-6;
    // the audio's rms within 1 %. The conditions: a 110 Hz triangle, cutoff 900, all three modes, full and half
    // envelope; and where the band- and high-pass carry the signal, a 220 Hz sawtooth through the high-pass at a low
    // cutoff (64: about 440 Hz) and through the band-pass (cutoff 300: about 2 kHz), resonance 8, volume DC on and
    // off. Model A: the documented property, pinned (first condition only): at full envelope n = 2 / 4 / 8 / 16
    // differ from Per Note by -0.1 / +0.6 / +1.9 / +2.7 dB (+-0.3) and the audio's rms is 1.01 / 0.72 / 0.37 / 0.20
    // of n Per Note chips' (+-0.05); at half envelope the DC step differs by at most 0.8 dB.
    const SharedCase cases[] { { "triangle all modes", 1.0f, false, 110.0, 900.0f, 0, 0x70, true },
                               { "triangle all modes", 0.5f, false, 110.0, 900.0f, 0, 0x70, true },
                               { "sawtooth high-pass", 1.0f, true, 220.0, 64.0f, 8, Filter::kHighPass, true },
                               { "sawtooth high-pass", 1.0f, true, 220.0, 64.0f, 8, Filter::kHighPass, false },
                               { "sawtooth band-pass", 1.0f, true, 220.0, 300.0f, 8, Filter::kBandPass, true },
                               { "sawtooth band-pass", 1.0f, true, 220.0, 300.0f, 8, Filter::kBandPass, false } };
    for (const Model m : { Model::B, Model::A })
        for (const auto& sc : cases)
            for (int n = 1; n <= 16; ++n)
            {
                const bool firstCondition = ! sc.saw;
                if (m == Model::A && ((n != 1 && n != 2 && n != 4 && n != 8 && n != 16) || (! firstCondition && n != 1)))
                    continue;
                const auto pn = sharedRun (m, n, false, sc), sh = sharedRun (m, n, true, sc);
                const double dcDb = 20.0 * std::log10 (sh.dcStep / pn.dcStep);
                const double meanDb = 20.0 * std::log10 (sh.mean / pn.mean);
                const double rmsRatio = sh.rms / pn.rms;
                const char* mn = m == Model::A ? "A" : "B";
                INFO ("model " << mn << " " << sc.name << " envelope " << sc.level << " volume DC " << sc.vdc << " chips " << n << ": DC step per note "
                               << pn.dcStep << ", shared " << sh.dcStep << " (" << dcDb << " dB); mean per note " << pn.mean << ", shared " << sh.mean
                               << "; rms per note " << pn.rms << ", shared " << sh.rms);
                std::printf ("[shared] model %s %-18s envelope %.1f volume DC %d chips %2d: DC step per note %+.4f, shared %+.4f (%+.3f dB); mean per "
                             "note %+.3e, shared %+.3e; rms ratio %.5f\n",
                             mn, sc.name, static_cast<double> (sc.level), sc.vdc ? 1 : 0, n, pn.dcStep, sh.dcStep, dcDb, pn.mean, sh.mean, rmsRatio);
                REQUIRE (pn.rms > 1e-3); // there is audio to compare
                if (sc.vdc)
                    REQUIRE (std::abs (pn.dcStep) > 1e-3); // the step is there to be compared
                if (n == 1 || m == Model::B)
                {
                    if (sc.vdc)
                        CHECK (std::abs (dcDb) < 0.05);
                    else
                        CHECK ((std::abs (meanDb) < 0.05 || std::abs (sh.mean - pn.mean) < 1e-6));
                    CHECK (std::abs (rmsRatio - 1.0) < 0.01);
                }
                else if (sc.level > 0.75f)
                {
                    const double documented = n == 2 ? -0.1 : (n == 4 ? 0.6 : (n == 8 ? 1.9 : 2.7));
                    const double documentedRms = n == 2 ? 1.01 : (n == 4 ? 0.72 : (n == 8 ? 0.37 : 0.20));
                    CHECK (std::abs (dcDb - documented) <= 0.3);
                    CHECK (std::abs (rmsRatio - documentedRms) <= 0.05);
                }
                else
                    CHECK (std::abs (dcDb) <= 0.8);
            }
}

TEST_CASE ("output stage: the board low-pass corner is pinned at 15.4 kHz, and its rate dependence reported (8.15.7, 8.19.3)", "[output]")
{
    // A small sine on the direct path (Model B, volume 15, volume DC off), steady state: the gain at 15.4 kHz against
    // 1 kHz is the one-pole low-pass's -3.01 dB (plus its 0.02 dB at 1 kHz) at every internal rate, within 0.1 dB (a
    // 20 kHz corner would give -2.0 dB). Reported (8.19.3: measured separately): the board low-pass's deviation from the
    // analog one-pole at 20 kHz per rate (it is the trapezoidal one-pole, prewarped at its corner).
    auto gain = [] (double rate, double hz) {
        OutputStage o;
        o.prepare (Model::B, rate, false);
        o.setRouting (0);
        o.setModeVolume (0x0f);
        o.setFilterStaticDc (0.0);
        const int settle = static_cast<int> (rate * 0.05), n = static_cast<int> (rate * 0.05);
        double s = 0.0, c = 0.0, mean = 0.0;
        std::vector<double> y (static_cast<std::size_t> (n));
        for (int i = 0; i < settle + n; ++i)
        {
            const double out = o.process (0.0f, static_cast<float> (0.01 * std::sin (2.0 * kPi * hz * i / rate)), 0.0f);
            if (i >= settle)
            {
                y[static_cast<std::size_t> (i - settle)] = out;
                mean += out;
            }
        }
        mean /= n;
        for (int i = 0; i < n; ++i)
        {
            const double ph = 2.0 * kPi * hz * (i + settle) / rate;
            s += (y[static_cast<std::size_t> (i)] - mean) * std::sin (ph);
            c += (y[static_cast<std::size_t> (i)] - mean) * std::cos (ph);
        }
        return 2.0 * std::sqrt (s * s + c * c) / n;
    };
    const double expected = -10.0 * std::log10 (2.0) + 10.0 * std::log10 (1.0 + (1000.0 / 15400.0) * (1000.0 / 15400.0));
    for (const double rate : kRates)
    {
        const double g1k = gain (rate, 1000.0);
        const double corner = 20.0 * std::log10 (gain (rate, 15400.0) / g1k);
        const double at20k = 20.0 * std::log10 (gain (rate, 20000.0) / g1k);
        const double analog20k = -10.0 * std::log10 (1.0 + (20000.0 / 15400.0) * (20000.0 / 15400.0)) + 10.0 * std::log10 (1.0 + (1000.0 / 15400.0) * (1000.0 / 15400.0));
        std::printf ("[board] rate %6.0f Hz: low-pass at 15.4 kHz %.3f dB (expected %.3f); at 20 kHz %.3f dB, the analog one-pole %.3f dB (%+.2f dB)\n", rate,
                     corner, expected, at20k, analog20k, at20k - analog20k);
        INFO ("rate " << rate << ": " << corner << " dB at 15.4 kHz against 1 kHz");
        CHECK (std::abs (corner - expected) < 0.1);
    }
}

TEST_CASE ("output stage: silence after a loud input decays below -120 dB through the board high-pass", "[output][stability]")
{
    bst::Rng r (34);
    for (const Model m : { Model::A, Model::B })
        for (const bool vdc : { false, true })
            for (const double rate : { 88200.0, 384000.0 })
            {
                OutputStage o;
                o.prepare (m, rate, vdc);
                o.setRouting (0);
                o.setModeVolume (0x0f);
                o.setFilterStaticDc (0.0);
                for (int i = 0; i < static_cast<int> (rate * 0.1); ++i)
                    o.process (0.0f, uniform (r, -1.5f, 1.5f), uniform (r, 0.0f, 3.0f));
                float last = 1.0f;
                for (int i = 0; i < static_cast<int> (rate * 3.0); ++i)
                {
                    last = o.process (0.0f, 0.0f, 0.0f);
                    REQUIRE (std::fpclassify (last) != FP_SUBNORMAL);
                }
                INFO ("model " << (m == Model::A ? "A" : "B") << " volume DC " << vdc << " rate " << rate);
                CHECK (std::abs (last) < 1e-6f);
            }
}

TEST_CASE ("filter and output stage: a NaN or infinite input does not poison the state", "[filter][output][stability]")
{
    for (const Model m : { Model::A, Model::B })
        for (const float bad : { std::nanf (""), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), 1e30f })
        {
            Filter f;
            f.prepare (m, 96000.0, 0.5f);
            f.setCutoff (1000.0f);
            f.setMode (0x70);
            OutputStage o;
            o.prepare (m, 96000.0, true);
            o.setModeVolume (0x7f);
            for (int i = 0; i < 100; ++i)
                o.process (f.process (0.3f), 0.1f, 1.0f);
            (void) o.process (f.process (bad), bad, 1.0f);
            float y = 0.0f, z = 0.0f;
            for (int i = 0; i < 1000; ++i)
            {
                z = f.process (0.3f);
                y = o.process (z, 0.1f, 1.0f);
            }
            INFO ("model " << (m == Model::A ? "A" : "B") << " input " << bad);
            CHECK (std::isfinite (z));
            CHECK (std::isfinite (y));
        }
}

TEST_CASE ("filter: the input guard's threshold is 1e6 (Filter.h INPUT GUARD)", "[filter][stability]")
{
    // An input of magnitude 1e6 or more is taken as 0: the filter then gives, sample for sample, exactly what a twin
    // fed 0 gives. Just below (0.99e6) it is an input like any other: the states and the output follow it.
    for (const Model m : { Model::A, Model::B })
        for (const float sign : { 1.0f, -1.0f })
            for (const float x : { 1.0e6f, 4.0e6f, 0.99e6f })
            {
                Filter f, twin;
                for (Filter* g : { &f, &twin })
                {
                    g->prepare (m, 96000.0, 0.5f);
                    g->setCutoff (1000.0f);
                    g->setMode (0x70);
                    for (int i = 0; i < 100; ++i)
                        g->process (0.3f);
                }
                float diff = 0.0f;
                for (int i = 0; i < 200; ++i)
                {
                    const float a = f.process (i == 0 ? sign * x : 0.0f), b = twin.process (0.0f);
                    diff = std::max (diff, std::abs (a - b));
                }
                INFO ("model " << (m == Model::A ? "A" : "B") << " input " << sign * x << ": largest difference from the twin " << diff);
                if (x >= 1.0e6f)
                    CHECK (! (diff > 0.0f));
                else
                    CHECK (diff > 1.0f);
            }
}

TEST_CASE ("filter and output stage: bit-identical for any block split", "[filter][output][split]")
{
    // The same input and the same parameter writes (at fixed samples) processed in blocks of 1, 7, 61, 512 and
    // random sizes, with Filter::process (block) and per sample.
    bst::Rng gen (35);
    const int n = 20000;
    std::vector<float> in (static_cast<std::size_t> (n)), d (static_cast<std::size_t> (n)), e (static_cast<std::size_t> (n));
    for (int i = 0; i < n; ++i)
    {
        in[static_cast<std::size_t> (i)] = uniform (gen, -1.5f, 1.5f);
        d[static_cast<std::size_t> (i)] = uniform (gen, -1.5f, 1.5f);
        e[static_cast<std::size_t> (i)] = uniform (gen, 0.0f, 3.0f);
    }
    for (const Model m : { Model::A, Model::B })
    {
        auto run = [&] (int split) {
            bst::Rng sizes (99);
            Filter f;
            f.prepare (m, 96000.0, 0.3f);
            OutputStage o;
            o.prepare (m, 96000.0, true);
            std::vector<float> out (static_cast<std::size_t> (n));
            std::vector<float> buf;
            int i = 0;
            while (i < n)
            {
                int len = split > 0 ? split : 1 + static_cast<int> (sizes.below (300));
                // parameter writes land at multiples of 500 samples, also inside a block of another split
                const int nextWrite = (i / 500 + 1) * 500;
                len = std::min ({ len, n - i, nextWrite - i });
                if (i % 500 == 0)
                {
                    const int k = i / 500;
                    f.setCutoff (static_cast<float> ((k * 397) % 2048) + 0.25f);
                    f.setResonance (k % 16);
                    const auto mv = static_cast<std::uint8_t> (((k % 8) << 4) | (15 - k % 16) | (k % 3 == 0 ? 0x80 : 0));
                    f.setMode (mv);
                    o.setModeVolume (mv);
                    o.setRouting (static_cast<std::uint8_t> (k % 8));
                    o.setFilterStaticDc (f.staticOutput (o.staticFilterBusDc()));
                }
                buf.assign (in.begin() + i, in.begin() + i + len);
                for (int j = 0; j < len; ++j)
                    buf[static_cast<std::size_t> (j)] = o.filterBusLevel (buf[static_cast<std::size_t> (j)], e[static_cast<std::size_t> (i + j)]);
                if (split == 1)
                    for (auto& v : buf)
                        v = f.process (v);
                else
                    f.process (buf.data(), len);
                for (int j = 0; j < len; ++j)
                    out[static_cast<std::size_t> (i + j)] = o.process (buf[static_cast<std::size_t> (j)], d[static_cast<std::size_t> (i + j)], e[static_cast<std::size_t> (i + j)]);
                i += len;
            }
            return out;
        };
        const auto ref = run (1);
        for (const int split : { 7, 61, 512, 0 })
        {
            const auto o = run (split);
            int diff = 0;
            for (int i = 0; i < n; ++i)
                diff += (o[static_cast<std::size_t> (i)] < ref[static_cast<std::size_t> (i)] || o[static_cast<std::size_t> (i)] > ref[static_cast<std::size_t> (i)]) ? 1 : 0;
            INFO ("model " << (m == Model::A ? "A" : "B") << " split " << split);
            CHECK (diff == 0);
        }
    }
}

TEST_CASE ("filter and output stage: no allocation in prepare, the setters or processing", "[filter][output][rt]")
{
    if (! bst::allocationsAreCounted())
        SKIP ("allocation counting is off in this build (sanitizers)");
    Filter warm; // the converter weights' one-time initialisation
    const auto before = bst::totalAllocations();
    for (const Model m : { Model::A, Model::B })
    {
        Filter f;
        f.prepare (m, 96000.0, 0.5f);
        OutputStage o;
        o.prepare (m, 96000.0, false);
        float acc = 0.0f;
        for (int i = 0; i < 10000; ++i)
        {
            f.setCutoff (static_cast<float> (i % 2048));
            f.setResonance (i % 16);
            f.setMode (static_cast<std::uint8_t> (i));
            f.setVariation (static_cast<float> (i % 10) / 10.0f);
            o.setModeVolume (static_cast<std::uint8_t> (i));
            o.setRouting (static_cast<std::uint8_t> (i / 3));
            o.setVolumeDc ((i & 64) != 0);
            o.setFilterStaticDc (f.staticOutput (o.staticFilterBusDc()));
            acc += o.process (f.process (o.filterBusLevel (0.1f, 0.5f)), 0.2f, 1.0f);
        }
        CHECK (std::isfinite (acc));
    }
    CHECK (bst::totalAllocations() == before);
}

TEST_CASE ("filter: outputs, signs and the notch (8.19.1)", "[filter]")
{
    for (const Model m : { Model::A, Model::B })
    {
        Filter f;
        f.prepare (m, 192000.0, 0.5f);
        f.setCutoff (1024.0f);
        f.setResonance (0);
        INFO ("model " << (m == Model::A ? "A" : "B"));
        // low-pass inverted against the direct path (DC gain about -1), band- and high-pass block DC
        f.setMode (Filter::kLowPass);
        CHECK (f.staticOutput (0.5) < -0.3);
        if (m == Model::B)
        {
            CHECK (std::abs (f.staticOutput (0.5) + 0.5) < 0.01);
            f.setMode (Filter::kBandPass);
            CHECK (std::abs (f.staticOutput (0.5)) < 1e-12);
            f.setMode (Filter::kHighPass);
            CHECK (std::abs (f.staticOutput (0.5)) < 1e-12);
        }
        // low + high is a notch at the corner (band-pass passes there)
        const double fc = f.cutoffHz();
        f.setMode (Filter::kLowPass | Filter::kHighPass);
        const double notch = sineGain (f, 192000.0, fc);
        const double below = sineGain (f, 192000.0, fc / 8.0);
        f.setMode (Filter::kBandPass);
        const double band = sineGain (f, 192000.0, fc);
        f.setMode (0);
        const double none = sineGain (f, 192000.0, fc);
        WARN ("notch at the corner " << 20.0 * std::log10 (notch / below) << " dB below the low band; band-pass at the corner " << band);
        // Model B's outputs are ideal: a deep notch; Model A's are not (gains 1.0 / 0.59 and the leaks of Filter.h):
        // the reference's own Model A notch is about 7 dB deep (a_modes_a s03 at 3 kHz against s00), ours 9.8
        CHECK (notch < (m == Model::B ? 0.05 : 0.5) * below);
        CHECK (band > 0.3);
        CHECK (none < 1e-9);
    }
}

TEST_CASE ("filter: resonance raises the peak at every step, cutoff curves and Model A's converter steps", "[filter]")
{
    for (const Model m : { Model::A, Model::B })
    {
        Filter f;
        f.prepare (m, 192000.0, 0.5f);
        f.setCutoff (1024.0f);
        f.setMode (Filter::kLowPass);
        double previous = 0.0;
        for (int res = 0; res < 16; ++res)
        {
            f.setResonance (res);
            const double q = f.q();
            INFO ("model " << (m == Model::A ? "A" : "B") << " resonance " << res);
            CHECK (q > previous);
            previous = q;
        }
        CHECK (previous > 2.0); // Q at resonance 15: Model A 2.17, Model B 2.58 (fitted)
    }
    // Model B: close to linear in the register; Model A: steps down at the converter's bit boundaries
    CHECK (Filter::cutoffCurveHz (Model::B, 1024.0, 0.5) > 7000.0);
    CHECK (Filter::cutoffCurveHz (Model::B, 1024.0, 0.5) < 7400.0);
    CHECK (Filter::cutoffCurveHz (Model::B, 2047.0, 0.5) > 14000.0);
    const double a1023 = Filter::cutoffCurveHz (Model::A, 1023.0, 0.5), a1024 = Filter::cutoffCurveHz (Model::A, 1024.0, 0.5);
    WARN ("Model A cutoff at 1023: " << a1023 << " Hz, at 1024: " << a1024 << " Hz");
    CHECK (a1024 < 0.97 * a1023);
    // Model A's mapping rises at every code step except at the multiples of 32, where the converter falls back (and the
    // corner with it; the size of each fall is gated against the reference in AnalogReferenceTests.cpp, a_cutcode_*)
    int notRising = 0, notFalling = 0;
    for (int v = 1; v < 2048; ++v)
    {
        const double here = Filter::cutoffCurveHz (Model::A, v, 0.5), before = Filter::cutoffCurveHz (Model::A, v - 1, 0.5);
        if (v % 32 != 0)
            notRising += here > before ? 0 : 1;
        else
            notFalling += here < before ? 0 : 1;
    }
    CHECK (notRising == 0);
    CHECK (notFalling == 0);
    CHECK (Filter::modelACutoffConverter (2047.0) > 0.999);
    CHECK (Filter::modelACutoffConverter (0.0) < 1e-12);
    // variation shifts the Model A curve (up with variation), not Model B's
    CHECK (Filter::cutoffCurveHz (Model::A, 512.0, 1.0) > 1.2 * Filter::cutoffCurveHz (Model::A, 512.0, 0.5));
    CHECK (Filter::cutoffCurveHz (Model::A, 512.0, 0.0) < 0.8 * Filter::cutoffCurveHz (Model::A, 512.0, 0.5));
    CHECK (! (Filter::cutoffCurveHz (Model::B, 512.0, 1.0) < Filter::cutoffCurveHz (Model::B, 512.0, 0.5)
              || Filter::cutoffCurveHz (Model::B, 512.0, 1.0) > Filter::cutoffCurveHz (Model::B, 512.0, 0.5)));
    // clock-independent: nothing in the filter takes a clock; the same register gives the same Hz at every rate
    Filter x, y;
    x.prepare (Model::A, 88200.0, 0.5f);
    y.prepare (Model::A, 384000.0, 0.5f);
    x.setCutoff (700.0f);
    y.setCutoff (700.0f);
    CHECK (std::abs (x.cutoffHz() - y.cutoffHz()) < 1e-9);
}

TEST_CASE ("output stage: volume DC on steps the output on a volume write, off it does not", "[output]")
{
    for (const Model m : { Model::A, Model::B })
    {
        const double expectStep = m == Model::A ? 0.35 : 0.06; // the reference's 0 -> 15 step (a_voice_dc_*)
        for (const bool vdc : { true, false })
        {
            OutputStage o;
            o.prepare (m, 96000.0, vdc);
            o.setRouting (0);
            o.setModeVolume (0x00);
            o.setFilterStaticDc (0.0);
            const double a = o.mixerOutput (0.0, 0.0, 0.0);
            o.setModeVolume (0x0f);
            const double b = o.mixerOutput (0.0, 0.0, 0.0);
            INFO ("model " << (m == Model::A ? "A" : "B") << " volume DC " << vdc << ": step " << b - a);
            if (vdc)
                CHECK (std::abs (std::abs (b - a) - expectStep) < 0.15 * expectStep);
            else
                CHECK (std::abs (b - a) < 1e-12);
        }
        // oscillator 3 off removes voice 3 from the direct path only
        OutputStage o;
        o.prepare (m, 96000.0, true);
        o.setRouting (0);
        o.setModeVolume (0x8f);
        CHECK (o.directVoices() == 2);
        CHECK (o.filterVoices() == 0);
        o.setRouting (4);
        CHECK (o.directVoices() == 2);
        CHECK (o.filterVoices() == 1);
        o.setModeVolume (0x0f);
        o.setRouting (3);
        CHECK (o.directVoices() == 1);
        CHECK (o.filterVoices() == 2);
    }
}

TEST_CASE ("output stage: Model A's mixer curve continued past its joins: value, slope and curvature continuous, monotonic, bounded, the quintic to the bit between", "[output][mixer]")
{
    // 8.19.4 (after the review and after the second review): between the joins (mixerLimits) N is the fitted quintic,
    // bit for bit (the same Horner form); beyond them N = bound -+ a exp (-+b (x - join)) with value, slope and
    // curvature continuous at the joins (one-sided differences of second order on each side, h = 1e-4: the old flat
    // clamp's curvature jump was 1.68 and -2.74), non-decreasing everywhere, and bounded (-2.870 .. 5.558, reached in
    // the limit). The cost: inside the joins the polynomial only; outside, one exp per call (about 1 ns, measured by the
    // second review: 1.6 to 1.8 ns per call against 0.6 inside, under load).
    for (const double rate : kRates)
    {
        OutputStage o;
        o.prepare (Model::A, rate, true);
        const auto j = o.mixerLimits();
        const auto c = o.mixerCoefficients();
        auto quintic = [&] (double x) { return ((((c[3] * x + c[2]) * x + c[1]) * x + c[0]) * x + 1.0) * x; };
        CHECK (std::abs (j[0] - -3.08) < 1e-15);
        CHECK (std::abs (j[1] - 3.80) < 1e-15);
        // the quintic to the bit between the joins, both joins included
        int differ = 0;
        for (int i = 0; i <= 200000; ++i)
        {
            const double x = j[0] + (j[1] - j[0]) * i / 200000.0;
            if (std::bit_cast<std::uint64_t> (o.mixerCurve (x)) != std::bit_cast<std::uint64_t> (quintic (x)))
                ++differ;
        }
        CHECK (differ == 0);
        CHECK (std::bit_cast<std::uint64_t> (o.mixerCurve (j[0])) == std::bit_cast<std::uint64_t> (quintic (j[0])));
        CHECK (std::bit_cast<std::uint64_t> (o.mixerCurve (j[1])) == std::bit_cast<std::uint64_t> (quintic (j[1])));
        // continuity at each join: value, and second-order one-sided slope and curvature from each side
        const double h = 1.0e-4;
        for (const double x0 : { j[0], j[1] })
        {
            auto n = [&] (double x) { return o.mixerCurve (x); };
            const double vl = n (std::nextafter (x0, -10.0)), vr = n (std::nextafter (x0, 10.0));
            const double sl = (3.0 * n (x0) - 4.0 * n (x0 - h) + n (x0 - 2.0 * h)) / (2.0 * h);
            const double sr = (-3.0 * n (x0) + 4.0 * n (x0 + h) - n (x0 + 2.0 * h)) / (2.0 * h);
            const double kl = (2.0 * n (x0) - 5.0 * n (x0 - h) + 4.0 * n (x0 - 2.0 * h) - n (x0 - 3.0 * h)) / (h * h);
            const double kr = (2.0 * n (x0) - 5.0 * n (x0 + h) + 4.0 * n (x0 + 2.0 * h) - n (x0 + 3.0 * h)) / (h * h);
            INFO ("join " << x0 << ": value " << vl << " / " << vr << ", slope " << sl << " / " << sr << ", curvature " << kl << " / " << kr);
            CHECK (std::abs (vr - vl) < 1.0e-12);
            CHECK (std::abs (sr - sl) < 1.0e-6);
            CHECK (std::abs (kr - kl) < 1.0e-3);
            CHECK (sl > 0.1);
        }
        // non-decreasing and bounded over [-50, 50], and at the infinities
        double prev = o.mixerCurve (-50.0), lo = prev, hi = prev;
        int decreasing = 0;
        for (int i = 1; i <= 1000000; ++i)
        {
            const double v = o.mixerCurve (-50.0 + 100.0 * i / 1000000.0);
            if (v < prev)
                ++decreasing;
            prev = v;
            lo = std::min (lo, v);
            hi = std::max (hi, v);
        }
        const double nInfLo = o.mixerCurve (-std::numeric_limits<double>::infinity()), nInfHi = o.mixerCurve (std::numeric_limits<double>::infinity());
        INFO (rate << " Hz: N over [-50, 50] " << lo << " .. " << hi << ", at the infinities " << nInfLo << " .. " << nInfHi);
        CHECK (decreasing == 0);
        CHECK (std::isfinite (nInfLo));
        CHECK (std::isfinite (nInfHi));
        CHECK (std::abs (nInfLo - -2.870058) < 1.0e-5);
        CHECK (std::abs (nInfHi - 5.558435) < 1.0e-5);
        CHECK (lo >= nInfLo);
        CHECK (hi <= nInfHi);
    }
}
