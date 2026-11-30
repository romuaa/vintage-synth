#include "bside/ui/models/ChipEnvelopeModel.h"

#include "bside/engine/HostMapping.h"

#include <algorithm>
#include <cmath>

namespace bs::ui::model
{
namespace chip = vs::bside::chip;
namespace engine = vs::bside::engine;

namespace
{
int settingOf (int v) noexcept { return std::clamp (v, 0, 15); }
} // namespace

ChipEnvelopeModel::ChipEnvelopeModel() noexcept : sink (chip, false)
{
    chip.prepare (chip::Config {}); // Model B, the default clock, Smooth: the envelope does not depend on them
}

void ChipEnvelopeModel::start (const PartParams& params, int osc)
{
    chip.reset();
    sink.forgetInputs();
    chip.advanceCycles (kPreRollCycles);
    startCounter = chip.envelope (osc);

    PartParams p = params;
    int* const waves[3] { &p.osc1Wave, &p.osc2Wave, &p.osc3Wave };
    if (*waves[osc] == kOscWaveOff)
        *waves[osc] = 1; // Triangle: the engine writes the envelope bytes and the gate of an oscillator that plays

    engine::EngineConfig ec;
    ec.clockHz = clock;
    ec.authentic = false;
    engine.prepare (ec);
    engine.setHost (engine::hostInputsAtRest (p, 60, 1.0));
    engine.noteOn (chip.cycle(), vs::bside::program::emptyProgram(), engine::RestartPolicy::clean, false, sink);
    for (int n = 0; n < 3; ++n)
    {
        const auto base = static_cast<std::uint8_t> (chip::reg::oscStride * n);
        chip.write (static_cast<std::uint8_t> (base + chip::reg::freqLo), 0);
        chip.write (static_cast<std::uint8_t> (base + chip::reg::freqHi), 0);
    }
}

/** Advances the chip to the first cycle at which done (chip) holds, at most maxCycles; returns the cycles advanced.
    `done` must stay true once it is true. First a jump of `jump` cycles (an estimate below the segment's end; taken back
    if done already holds after it), then a doubling search from `firstStep` (the chip copied before each try), then
    bisection. */
template <class Done>
std::uint64_t ChipEnvelopeModel::advanceUntil (Done done, std::uint64_t maxCycles, std::uint64_t firstStep, std::uint64_t jump)
{
    if (done (chip))
        return 0;
    std::uint64_t moved = 0, step = std::max<std::uint64_t> (firstStep, 1);
    if (jump > 0 && jump < maxCycles)
    {
        chip::Chip tryChip = chip;
        tryChip.advanceCycles (jump);
        if (! done (tryChip))
        {
            chip = tryChip;
            moved = jump;
        }
    }
    while (moved < maxCycles)
    {
        step = std::min (step, maxCycles - moved);
        chip::Chip tryChip = chip;
        tryChip.advanceCycles (step);
        if (! done (tryChip))
        {
            chip = tryChip;
            moved += step;
            step *= 2;
            continue;
        }
        // done within (moved, moved + step]: bisect, the chip always at the last cycle where it is still false
        std::uint64_t lo = 0, hi = step;
        while (hi - lo > 1)
        {
            const std::uint64_t mid = lo + (hi - lo) / 2;
            chip::Chip t = chip;
            t.advanceCycles (mid - lo);
            if (done (t))
                hi = mid;
            else
            {
                chip = t;
                lo = mid;
            }
        }
        chip.advanceCycles (hi - lo);
        return moved + hi;
    }
    return moved;
}

namespace
{
/** Rate periods before the counter steps away from `c` in decay or release: the exponential divider (8.15.4 step 4). */
std::uint64_t dividerAt (int c) noexcept
{
    return c > 0x5d ? 1u : (c > 0x36 ? 2u : (c > 0x1a ? 4u : (c > 0x0e ? 8u : (c > 0x06 ? 16u : 30u))));
}
/** Rate periods a decay or release takes from counter `from` down to `to`. */
std::uint64_t fallPeriods (int from, int to) noexcept
{
    std::uint64_t n = 0;
    for (int c = from; c > to; --c)
        n += dividerAt (c);
    return n;
}
/** A jump safely below a segment of `periods` rate periods of `period` cycles: the first step may come up to a period
    early, and a step may wait up to 30 periods; the pipelines and a turn of the rate counter only add. */
std::uint64_t jumpBelow (std::uint64_t periods, std::uint64_t period) noexcept
{
    const std::uint64_t margin = 64 * period + 64;
    return periods * period > margin ? periods * period - margin : 0;
}
} // namespace

void ChipEnvelopeModel::update (const PartParams& params, int osc)
{
    ++count;
    const int n = std::clamp (osc, 0, 2);
    const int attack[3] { params.osc1Attack, params.osc2Attack, params.osc3Attack };
    const int decay[3] { params.osc1Decay, params.osc2Decay, params.osc3Decay };
    const int sustain[3] { params.osc1Sustain, params.osc2Sustain, params.osc3Sustain };
    const int release[3] { params.osc1Release, params.osc2Release, params.osc3Release };
    const int levelInt = settingOf (sustain[n]) * 0x11;
    const auto level = static_cast<std::uint8_t> (levelInt);
    const auto gateCap = static_cast<std::uint64_t> (std::llround (kGateCapSeconds * clock));
    const auto releaseCap = static_cast<std::uint64_t> (std::llround (kReleaseCapSeconds * clock));
    const auto period = [] (int setting) { return static_cast<std::uint64_t> (chip::kRatePeriods[static_cast<std::size_t> (settingOf (setting))]); };
    const std::uint64_t pa = period (attack[n]), pd = period (decay[n]), pr = period (release[n]);

    const auto attackDone = [n] (const chip::Chip& c) {
        return c.envelope (n) == 0xff || c.envelopePhase (n) == chip::EnvPhase::decaySustain;
    };
    const auto decayDone = [n, level] (const chip::Chip& c) {
        return c.envelopePhase (n) == chip::EnvPhase::decaySustain && c.envelope (n) == level;
    };
    const auto releaseDone = [n] (const chip::Chip& c) { return c.envelope (n) == 0; };

    // One run. Each segment: its end found from the chip at its start, then its 257 reads from a copy of that chip
    // (which ends in the same state, at the same cycle, as the search: advanceCycles is exact).
    constexpr int steps = kPointsPerSegment;
    const auto readSegment = [this, n] (const chip::Chip& from, std::uint64_t length, std::array<float, steps + 1>& out) {
        chip = from;
        std::uint64_t now = 0;
        for (int i = 0; i <= steps; ++i)
        {
            const std::uint64_t t = length * static_cast<std::uint64_t> (i) / steps;
            chip.advanceCycles (t - now);
            now = t;
            out[static_cast<std::size_t> (i)] = static_cast<float> (chip.envelope (n)) / 255.0f;
        }
    };
    start (params, n);
    seg = Segments {};
    {
        const chip::Chip from = chip;
        seg.attackEnd = advanceUntil (attackDone, gateCap, pa, jumpBelow (255, pa));
        readSegment (from, seg.attackEnd, curve.attack);
    }
    {
        // The decay always gets its own 24 s, counted from the end of the attack (the longest decay, 15, takes about 24 s).
        const chip::Chip from = chip;
        const std::uint64_t d = advanceUntil (decayDone, gateCap, pd, jumpBelow (fallPeriods (0xff, levelInt), pd));
        readSegment (from, d, curve.decay);
        seg.decayEnd = seg.attackEnd + d;
        seg.decayReached = decayDone (chip);
    }
    curve.sustain = curve.decay[static_cast<std::size_t> (steps)];
    seg.gateOff = seg.decayEnd;
    engine.noteOff (chip.cycle(), sink);
    {
        const chip::Chip from = chip;
        const std::uint64_t r = advanceUntil (releaseDone, releaseCap, pr, jumpBelow (fallPeriods (chip.envelope (n), 0), pr));
        readSegment (from, r, curve.release);
        seg.releaseEnd = seg.gateOff + r;
        seg.releaseReached = releaseDone (chip);
    }
}
} // namespace bs::ui::model
