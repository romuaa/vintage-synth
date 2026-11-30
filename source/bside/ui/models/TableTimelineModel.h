#pragma once

// Table timeline model (docs/architecture.md 9.9.4.4). JUCE-free. What the applied table plays for one held note and then the key
// released, one column per step, computed by the engine's own code: a ProgramEngine run on the message thread (a "display run")
// into a fixed-capacity sink of this model. Nothing is allocated per run (the buffers are made once, in the constructor).
//
// The run (the contract's order): prepare, setTickPeriod (period), setHost; when idleFirst, enterIdle (0, restart, policy) (a voice
// that has been idle, as every voice under Clean and Precondition) and the note-on one period later; noteOn, runTick until
// noteOffTick ticks have run, noteOff (half a step after the last of them), runTick until `ticks` ticks have run.
//
// Columns: column k is the register state right after step k's writes (the note-off's writes belong to the step after it, so
// the first released column shows the gate off). Every write is kept with the step it belongs to (`slot`; -1 for the idle
// writes before the note-on), so the tests can compare the run with the engine's golden traces step by step.
//
// Two further runs give what the writes alone cannot tell, each through the same engine: the host-driven register values (the
// same host with an empty program, one step) for the caption source of 9.9.7, and the same table with every oscillator's host
// pitch one semitone higher, so that a step whose frequency does not move is an absolute pitch (drawn as a note name).

#include "bside/engine/HostMapping.h"
#include "bside/engine/ProgramEngine.h"
#include "bside/program/Program.h"

#include <array>
#include <cstdint>
#include <memory>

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

/** The window rule of 9.9.4.4: ticks = clamp (round (2 s / step), 32, 256), noteOffTick = floor (0.75 x ticks). */
struct TimelineWindow
{
    std::uint32_t ticks = 32;
    std::uint32_t noteOffTick = 24;
};
TimelineWindow timelineWindow (std::uint32_t periodCycles, std::uint32_t clockHz) noexcept;

/** One sink call of the run. */
struct TimelineWrite
{
    enum class Kind : std::uint8_t { frequency, pulseWidth, control, envelope, cutoff, resonanceRouting, modeVolume, clearEnvelopeTimers, resetChip };
    std::uint64_t cycle = 0;
    std::int32_t slot = -1;    // the step it belongs to; -1: before the note-on (the idle writes)
    Kind kind = Kind::frequency;
    std::uint8_t osc = 0;      // frequency, pulseWidth, control, envelope
    std::uint8_t a = 0, b = 0; // control, envelope (attack/decay, sustain/release), resonanceRouting, modeVolume
    double value = 0.0;        // frequency, pulseWidth, cutoff (register units; integers in Authentic)
};

/** The chip's registers as the engine wrote them (power-on: all 0). */
struct TimelineRegisters
{
    double freq[3] = {}, pw[3] = {};
    std::uint8_t ctrl[3] = {}, ad[3] = {}, sr[3] = {};
    double cutoff = 0.0;
    std::uint8_t resRoute = 0, modeVol = 0;
};

struct TimelineColumn
{
    TimelineRegisters regs;            // right after this step's writes
    bool absolutePitch[3] = {};        // the frequency does not follow the host pitch here (an absolute pitch, `=note`)
    float semitones[3] = {};           // the frequency register as a note number (60 = middle C at rest)
};

/** The first value the display run writes for a control the table owns (9.9.7, "Caption value"). */
struct CaptionSource
{
    enum class State : std::uint8_t { setLater, value };
    State state = State::setLater;    // setLater: the run does not reach the table's write before the note-off
    double value = 0.0;               // the first value written (register units, or the field's value)
    bool moves = false;               // more than one distinct value before the note-off
};

/** The register fields a caption can come from. */
enum class CaptionField : std::uint8_t
{
    control1, control2, control3,       // waveform, sync and ring bits (bits 1..7 of the control register)
    envelope1, envelope2, envelope3,    // attack/decay << 8 | sustain/release
    frequency1, frequency2, frequency3, // the note number of an absolute pitch
    pulse1, pulse2, pulse3,
    cutoff, resonance, routing, mode, volume,
    count_
};

class TableTimelineModel
{
public:
    static constexpr int kMaxTicks = 256;
    /** Sink calls kept per run (32 per step over the longest window). A run that makes more (a table that writes several
        registers many times within one step) stops recording there and says so (overflowed): the columns stay exact, the
        caption source and the step-by-step comparison see only the recorded part. */
    static constexpr int kMaxWrites = 32 * kMaxTicks;

    TableTimelineModel();
    ~TableTimelineModel();
    TableTimelineModel (const TableTimelineModel&) = delete;
    TableTimelineModel& operator= (const TableTimelineModel&) = delete;

    /** Runs the table for one held note and its release (message thread only). `run.ticks` is clamped to 1 ... kMaxTicks. */
    void run (const vs::bside::program::Program& program, const vs::bside::engine::HostInputs& host, const TimelineRun& run);

    int numTicksRun() const noexcept { return ticksRun; }
    std::uint32_t noteOffTick() const noexcept { return offTick; }
    std::uint32_t period() const noexcept { return periodCycles; }
    std::uint32_t clockHz() const noexcept { return clock; }
    const TimelineColumn& column (int k) const noexcept { return (*columns)[static_cast<std::size_t> (k < 0 ? 0 : (k >= kMaxTicks ? kMaxTicks - 1 : k))]; }
    /** Every sink call of the main run, in order. */
    const TimelineWrite* writes() const noexcept { return writeBuffer.get(); }
    int numWrites() const noexcept { return writeCount; }
    bool overflowed() const noexcept { return overflow; }
    /** The host-driven registers (no table) at the first step: what the controls alone write. */
    const TimelineRegisters& hostRegisters() const noexcept { return hostRegs; }

    /** The caption source of `field` (9.9.7): the first value the run writes that the controls alone would not write, before the
        note-off; ", then moves" when it writes more than one distinct value before the note-off; "set later by the table" when it
        writes none (rows reached only later, or never, or a table value equal to the control's own). */
    CaptionSource captionSource (CaptionField field) const noexcept;

    /** The step's frequency register as a note number (fractional) for the run's clock. */
    double noteNumberOf (double frequencyRegister) const noexcept;

private:
    class Sink;
    void runOnce (const vs::bside::program::Program& program, const vs::bside::engine::HostInputs& host, const TimelineRun& r, Sink& sink,
                  std::uint32_t ticks, bool intoColumns);

    std::unique_ptr<TimelineWrite[]> writeBuffer;
    std::unique_ptr<std::array<TimelineColumn, kMaxTicks>> columns;
    std::unique_ptr<std::array<std::array<double, 3>, kMaxTicks>> shiftedFreq; // run 2's frequencies per step
    std::unique_ptr<Sink> sink;
    std::unique_ptr<vs::bside::engine::ProgramEngine> engine;
    TimelineRegisters hostRegs;
    int writeCount = 0;
    int ticksRun = 0;
    std::uint32_t offTick = 0, periodCycles = 1, clock = 985248;
    bool overflow = false;
    bool firstwaveSlot0 = false; // the restart section's firstwave writes step 0's control
};
} // namespace bs::ui::model
