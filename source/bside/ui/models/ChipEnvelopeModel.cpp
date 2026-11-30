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
    `done` must stay true once it is true. A doubling search (the chip copied before each try), then bisection. */
template <class Done>
std::uint64_t ChipEnvelopeModel::advanceUntil (Done done, std::uint64_t maxCycles, std::uint64_t firstStep)
{
    if (done (chip))
        return 0;
    std::uint64_t moved = 0, step = std::max<std::uint64_t> (firstStep, 1);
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

void ChipEnvelopeModel::update (const PartParams& params, int osc)
{
    ++count;
    const int n = std::clamp (osc, 0, 2);
    const int attack[3] { params.osc1Attack, params.osc2Attack, params.osc3Attack };
    const int decay[3] { params.osc1Decay, params.osc2Decay, params.osc3Decay };
    const int sustain[3] { params.osc1Sustain, params.osc2Sustain, params.osc3Sustain };
    const int release[3] { params.osc1Release, params.osc2Release, params.osc3Release };
    const auto level = static_cast<std::uint8_t> (settingOf (sustain[n]) * 0x11);
    const auto gateCap = static_cast<std::uint64_t> (std::llround (kGateCapSeconds * clock));
    const auto releaseCap = static_cast<std::uint64_t> (std::llround (kReleaseCapSeconds * clock));
    const auto period = [] (int setting) { return static_cast<std::uint64_t> (chip::kRatePeriods[static_cast<std::size_t> (settingOf (setting))]); };

    // Pass 1: where each segment ends.
    start (params, n);
    const auto attackDone = [n] (const chip::Chip& c) {
        return c.envelope (n) == 0xff || c.envelopePhase (n) == chip::EnvPhase::decaySustain;
    };
    const auto decayDone = [n, level] (const chip::Chip& c) {
        return c.envelopePhase (n) == chip::EnvPhase::decaySustain && c.envelope (n) == level;
    };
    const auto releaseDone = [n] (const chip::Chip& c) { return c.envelope (n) == 0; };
    seg = Segments {};
    seg.attackEnd = advanceUntil (attackDone, gateCap, period (attack[n]));
    if (seg.attackEnd < gateCap)
    {
        seg.decayEnd = seg.attackEnd + advanceUntil (decayDone, gateCap - seg.attackEnd, period (decay[n]));
        seg.decayReached = decayDone (chip);
    }
    else
        seg.decayEnd = seg.attackEnd;
    seg.gateOff = seg.decayEnd;
    engine.noteOff (chip.cycle(), sink);
    seg.releaseEnd = seg.gateOff + advanceUntil (releaseDone, releaseCap, period (release[n]));
    seg.releaseReached = releaseDone (chip);

    // Pass 2: 257 reads per segment.
    start (params, n);
    std::uint64_t now = 0;
    const auto readAt = [this, n, &now] (std::uint64_t t) {
        chip.advanceCycles (t - now);
        now = t;
        return static_cast<float> (chip.envelope (n)) / 255.0f;
    };
    constexpr int steps = kPointsPerSegment;
    const std::uint64_t a = seg.attackEnd, d = seg.decayEnd - seg.attackEnd, r = seg.releaseEnd - seg.gateOff;
    for (int i = 0; i <= steps; ++i)
        curve.attack[static_cast<std::size_t> (i)] = readAt (a * static_cast<std::uint64_t> (i) / steps);
    for (int i = 0; i <= steps; ++i)
        curve.decay[static_cast<std::size_t> (i)] = readAt (seg.attackEnd + d * static_cast<std::uint64_t> (i) / steps);
    curve.sustain = curve.decay[static_cast<std::size_t> (steps)];
    engine.noteOff (chip.cycle(), sink);
    for (int i = 0; i <= steps; ++i)
        curve.release[static_cast<std::size_t> (i)] = readAt (seg.gateOff + r * static_cast<std::uint64_t> (i) / steps);
}
} // namespace bs::ui::model
