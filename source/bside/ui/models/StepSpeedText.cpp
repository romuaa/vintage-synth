#include "bside/ui/models/StepSpeedText.h"

#include "bside/engine/TickClock.h"
#include "bside/params/PartMappings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bs::ui::model
{
namespace
{
int clampInt (int v, int lo, int hi) noexcept { return std::clamp (v, lo, hi); }

int rateOf (const StepSpeed& s) noexcept { return clampInt (s.rate, 0, 2); }

const char* captionOf (const StepSpeed& s) noexcept
{
    const int r = rateOf (s);
    return r == 1 ? "Free rate" : (r == 2 ? "Follow tempo" : "Fixed rate");
}

/** One decimal, the C locale's point (snprintf with %.1f; our numbers are finite and small). */
std::string oneDecimal (double v)
{
    char buf[48];
    std::snprintf (buf, sizeof buf, "%.1f", std::isfinite (v) ? v : 0.0);
    return buf;
}

/** A tempo as people write it: "128", or "127.5" when it is not a whole number. */
std::string tempoText (double bpm)
{
    const double b = std::isfinite (bpm) ? bpm : 120.0;
    const double whole = std::floor (b + 0.5);
    if (std::fabs (b - whole) < 0.05)
    {
        char buf[32];
        std::snprintf (buf, sizeof buf, "%d", static_cast<int> (whole));
        return buf;
    }
    return oneDecimal (b);
}

int multOf (const StepSpeed& s) noexcept { return clampInt (s.mult, 1, 8); }

/** ", with the x2 multiplier" (empty at x1). */
std::string multiplierNote (const StepSpeed& s)
{
    const int m = multOf (s);
    return m > 1 ? ", with the x" + std::to_string (m) + " multiplier" : std::string();
}

/** " x2" (empty at x1): after the caption in the short lines. */
std::string multiplierShort (const StepSpeed& s)
{
    const int m = multOf (s);
    return m > 1 ? " x" + std::to_string (m) : std::string();
}
} // namespace

StepSpeedFigures stepSpeedFigures (const StepSpeed& s) noexcept
{
    namespace eng = vs::bside::engine;
    StepSpeedFigures f;
    // Exactly as Part::tickPeriod builds its TickParams (only the source of each value differs: here the editor's).
    eng::TickParams t;
    t.rate = static_cast<eng::TickRate> (rateOf (s));
    t.clockHz = kStepSpeedClockHz[static_cast<std::size_t> (s.clockChoice == 1 ? 1 : 0)];
    t.mult = s.mult;
    t.freeHz = s.freeHz;
    t.bpm = s.bpm;
    t.sync = bs::map::kTickSyncPerBeat[static_cast<std::size_t> (clampInt (s.sync, 0, 3))];
    f.periodCycles = eng::tickPeriodCycles (t);
    f.clockHz = t.clockHz;
    f.stepsPerSecond = static_cast<double> (f.clockHz) / static_cast<double> (f.periodCycles);
    f.msPerStep = 1000.0 * static_cast<double> (f.periodCycles) / static_cast<double> (f.clockHz);
    f.perBeat = t.sync;
    return f;
}

std::string stepSpeedSentence (const StepSpeed& s)
{
    if (! s.hasTable)
        return "This sound has no table.";
    const auto f = stepSpeedFigures (s);
    const std::string perSecond = oneDecimal (f.stepsPerSecond), ms = oneDecimal (f.msPerStep);
    switch (rateOf (s))
    {
        case 1:
            return "Free rate: you choose the steps per second. Now " + perSecond + " a second (" + ms + " ms each" + multiplierNote (s)
                   + "). It does not follow your song's tempo.";
        case 2:
        {
            const int m = multOf (s);
            return "Follow tempo: the steps follow your song's tempo. " + std::to_string (f.perBeat) + " per beat"
                   + (m > 1 ? ", x" + std::to_string (m) + "," : std::string()) + " at " + tempoText (s.bpm) + " bpm"
                   + (s.hostPlaying ? " (from the host)" : " (Tempo when stopped)") + " = " + perSecond
                   + " steps a second. Each note starts its own steps: play on the beat to line them up.";
        }
        default:
            return "Fixed rate: the table steps " + perSecond + " times a second (" + ms + " ms each" + multiplierNote (s)
                   + "), as on the original machines. It does not follow your song's tempo.";
    }
}

std::string stepSpeedPlayLine (const StepSpeed& s)
{
    if (! s.hasTable)
        return "No table";
    const auto f = stepSpeedFigures (s);
    const std::string head = std::string (captionOf (s)) + multiplierShort (s) + ", ";
    if (rateOf (s) == 2)
        return head + std::to_string (f.perBeat) + " per beat (" + oneDecimal (f.stepsPerSecond) + " per second at " + tempoText (s.bpm) + " bpm)";
    return head + oneDecimal (f.stepsPerSecond) + " per second (" + oneDecimal (f.msPerStep) + " ms)";
}

std::string stepSpeedBrowserLine (const StepSpeed& s)
{
    if (! s.hasTable)
        return "No table";
    const auto f = stepSpeedFigures (s);
    const std::string head = std::string (captionOf (s)) + multiplierShort (s) + ", ";
    if (rateOf (s) == 2)
        return head + std::to_string (f.perBeat) + " per beat"; // no figures: a stored program has no tempo
    return head + oneDecimal (f.stepsPerSecond) + " per second";
}
} // namespace bs::ui::model
