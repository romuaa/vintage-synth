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
// Further runs give what the writes alone cannot tell, each through the same engine: the host-driven register values (the same
// host with an empty program, one step), and the same table twice more with every host value the table can own changed and the
// host pitch 128 semitones lower and higher. A field that keeps its value in all three runs at a step is the table's there (the
// caption source of 9.9.7), and a frequency that keeps its value is an absolute pitch (drawn as a note name). The table's flow
// never depends on the host values, so the three runs execute the same rows at the same steps.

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
    bool moves = false;               // more than one distinct value before the note-off (of the bits in the moves mask)
    bool followsKey = false;          // a pitch only: a later held step has a relative pitch (it then follows the key)
    int step = -1;                    // the held step whose value `value` is (value only)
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

    /** The caption source of `field` (9.9.7), decided step by step over the held steps (a value written and overwritten within
        one step never sounds): the field's value at the first step from which the table owns it (its value does not follow the
        host in the perturbed runs; for pulse width and cutoff also any write from step 1 on), "then moves" when it holds another
        value at a later held step, "set later by the table" when the table owns it at no held step. `movesMask` limits "then
        moves" to some bits of a field that is a whole number (control, envelope, resonance, routing, mode, volume): the control
        register's waveform bits (with the test bit, 0xf8), its sync bit (0x02) or its ring bit (0x04), and one envelope stage
        (0xf000 attack ... 0x000f release) are fields of their own (9.9.7); ownership is decided on the whole register, which
        the engine always writes whole. A pitch: from the first held step with an absolute pitch; "then moves" when a later held
        step has another absolute pitch, `followsKey` when a later held step has a relative pitch (whatever frequency that gives
        at the run's note). This counts table writes that
        equal the control's own value. What remains: firstwave's step-0 control is not the table's (9.9.7); a sweep or ping-pong
        that starts at step 0 from the control's own value and does not move it there (sweep depth 0, or the value already at a
        limit) is the table's from step 1 on; and with an offset that clamps every value of a field to one limit (pulse width or
        cutoff offset near its end) the table and the control write the same clamped value, which then counts as the table's. */
    CaptionSource captionSource (CaptionField field, std::uint32_t movesMask = 0xffffffffu) const noexcept;

    /** How the table takes the cutoff register over in the held steps (9.9.7, the cutoff rows). ProgramEngine::effCutoff uses the
        host's cutoff (into which hostFor folds key follow and velocity) until the filter lane first writes the cutoff; a `cutoff`
        command writes the table's own value, a sweep step starts from the host's value. So:
        - setAtNoteOn: the cutoff is the table's from the note-on step on, a value that does not follow the host (a `cutoff` command
          ran at step 0 before any sweep step): the host cutoff, key follow and velocity have no effect for the whole note;
        - sweptFromControl: the first table write follows the host (a sweep or ping-pong step before any `cutoff` command): the
          control is where the sweep starts, and key follow and velocity move that start;
        - setLater: the first table write is a `cutoff` command after step 0, or the run has none: the host cutoff sounds until then.
        Decided from the three runs (a value that agrees in all three does not follow the host) and the writes. */
    enum class CutoffStart : std::uint8_t { setAtNoteOn, sweptFromControl, setLater };
    CutoffStart cutoffStart() const noexcept;

    /** The step's frequency register as a note number (fractional) for the run's clock. */
    double noteNumberOf (double frequencyRegister) const noexcept;

private:
    class Sink;
    void runOnce (const vs::bside::program::Program& program, const vs::bside::engine::HostInputs& host, const TimelineRun& r, Sink& sink,
                  std::uint32_t ticks, int target); // target -1: the columns; 0 or 1: the perturbed runs

    std::unique_ptr<TimelineWrite[]> writeBuffer;
    std::unique_ptr<std::array<TimelineColumn, kMaxTicks>> columns;
    std::unique_ptr<std::array<std::array<TimelineRegisters, kMaxTicks>, 2>> perturbed; // the two perturbed runs' registers per step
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
