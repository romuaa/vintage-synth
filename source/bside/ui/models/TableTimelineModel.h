#pragma once

// Table timeline model (docs/architecture.md 9.9.4.4). JUCE-free. STUB (E1c): declares the seam of the contract
// (TimelineRun and the run function); E5 runs the applied table through a ProgramEngine into a fixed-capacity sink.

#include "bside/engine/HostMapping.h"
#include "bside/engine/ProgramEngine.h"
#include "bside/program/Program.h"

#include <cstdint>

namespace bs::ui::model
{
struct TimelineRun
{
    std::uint32_t period = 1;       // cycles per table step (engine::tickPeriodCycles)
    std::uint32_t noteOffTick = 0;
    vs::bside::engine::RestartPolicy policy = vs::bside::engine::RestartPolicy::clean; // the part's restart.policy
    std::uint32_t clockHz = 0;       // Part::kClockHz of the chip.clock choice, set by the page
    bool authentic = false;
    bool idleFirst = true;
    std::uint32_t ticks = 32;
};

class TableTimelineModel
{
public:
    /** Runs the table for one held note and its release (message thread only). The stub records nothing. */
    void run (const vs::bside::program::Program& program, const vs::bside::engine::HostInputs& host, const TimelineRun& run);
    int numTicksRun() const noexcept { return ticksRun; }

private:
    int ticksRun = 0;
};
} // namespace bs::ui::model
