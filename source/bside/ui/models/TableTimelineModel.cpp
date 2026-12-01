#include "bside/ui/models/TableTimelineModel.h"

#include "bside/engine/ProgramSink.h"
#include "bside/engine/TickClock.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace bs::ui::model
{
namespace eng = vs::bside::engine;
namespace prg = vs::bside::program;

namespace
{
bool sameValue (double a, double b) noexcept { return std::bit_cast<std::uint64_t> (a) == std::bit_cast<std::uint64_t> (b); }
} // namespace

TimelineWindow timelineWindow (std::uint32_t periodCycles, std::uint32_t clockHz) noexcept
{
    TimelineWindow w;
    const double step = static_cast<double> (std::max<std::uint32_t> (periodCycles, 1u)) / static_cast<double> (std::max<std::uint32_t> (clockHz, 1u));
    const double steps = std::floor (2.0 / step + 0.5);
    w.ticks = static_cast<std::uint32_t> (std::clamp (steps, 32.0, 256.0));
    w.noteOffTick = static_cast<std::uint32_t> (std::floor (0.75 * static_cast<double> (w.ticks)));
    return w;
}

/** The fixed-capacity sink of the display run: keeps the chip's registers as the writes leave them and, when recording, every
    call with the step it belongs to. Allocation-free. */
class TableTimelineModel::Sink final : public eng::ProgramSink
{
public:
    TimelineRegisters regs;
    std::int32_t slot = -1;
    TimelineWrite* buffer = nullptr; // null: keep the registers only
    int capacity = 0, count = 0;
    bool overflow = false;

    void begin (TimelineWrite* recordInto, int cap) noexcept
    {
        regs = TimelineRegisters {};
        slot = -1;
        buffer = recordInto;
        capacity = cap;
        count = 0;
        overflow = false;
    }

    void frequency (std::uint64_t cycle, int osc, double v) noexcept override
    {
        regs.freq[index (osc)] = v;
        put (cycle, TimelineWrite::Kind::frequency, osc, 0, 0, v);
    }
    void pulseWidth (std::uint64_t cycle, int osc, double v) noexcept override
    {
        regs.pw[index (osc)] = v;
        put (cycle, TimelineWrite::Kind::pulseWidth, osc, 0, 0, v);
    }
    void control (std::uint64_t cycle, int osc, std::uint8_t v) noexcept override
    {
        regs.ctrl[index (osc)] = v;
        put (cycle, TimelineWrite::Kind::control, osc, v, 0, 0.0);
    }
    void envelope (std::uint64_t cycle, int osc, std::uint8_t ad, std::uint8_t sr) noexcept override
    {
        regs.ad[index (osc)] = ad;
        regs.sr[index (osc)] = sr;
        put (cycle, TimelineWrite::Kind::envelope, osc, ad, sr, 0.0);
    }
    void cutoff (std::uint64_t cycle, double v) noexcept override
    {
        regs.cutoff = v;
        put (cycle, TimelineWrite::Kind::cutoff, 0, 0, 0, v);
    }
    void resonanceRouting (std::uint64_t cycle, std::uint8_t v) noexcept override
    {
        regs.resRoute = v;
        put (cycle, TimelineWrite::Kind::resonanceRouting, 0, v, 0, 0.0);
    }
    void modeVolume (std::uint64_t cycle, std::uint8_t v) noexcept override
    {
        regs.modeVol = v;
        put (cycle, TimelineWrite::Kind::modeVolume, 0, v, 0, 0.0);
    }
    void clearEnvelopeTimers (std::uint64_t cycle) noexcept override { put (cycle, TimelineWrite::Kind::clearEnvelopeTimers, 0, 0, 0, 0.0); }
    void resetChip (std::uint64_t cycle) noexcept override
    {
        regs = TimelineRegisters {}; // power-on: every register 0
        put (cycle, TimelineWrite::Kind::resetChip, 0, 0, 0, 0.0);
    }

private:
    static std::size_t index (int osc) noexcept { return static_cast<std::size_t> (osc < 0 ? 0 : (osc > 2 ? 2 : osc)); }
    void put (std::uint64_t cycle, TimelineWrite::Kind kind, int osc, std::uint8_t a, std::uint8_t b, double v) noexcept
    {
        if (buffer == nullptr)
            return;
        if (count >= capacity)
        {
            overflow = true;
            return;
        }
        TimelineWrite& w = buffer[count++];
        w.cycle = cycle;
        w.slot = slot;
        w.kind = kind;
        w.osc = static_cast<std::uint8_t> (index (osc));
        w.a = a;
        w.b = b;
        w.value = v;
    }
};

TableTimelineModel::TableTimelineModel()
    : writeBuffer (std::make_unique<TimelineWrite[]> (static_cast<std::size_t> (kMaxWrites))),
      columns (std::make_unique<std::array<TimelineColumn, kMaxTicks>>()),
      perturbed (std::make_unique<std::array<std::array<TimelineRegisters, kMaxTicks>, 2>>()),
      sink (std::make_unique<Sink>()),
      engine (std::make_unique<eng::ProgramEngine>())
{
}

TableTimelineModel::~TableTimelineModel() = default;

void TableTimelineModel::runOnce (const prg::Program& program, const eng::HostInputs& host, const TimelineRun& r, Sink& s, std::uint32_t ticks,
                                  int target)
{
    eng::ProgramEngine& e = *engine;
    e.prepare ({ r.clockHz, r.authentic });
    e.setTickPeriod (r.period);
    e.setHost (host);
    std::uint64_t noteOnCycle = 0;
    if (r.idleFirst)
    {
        s.slot = -1;
        e.enterIdle (0, program.restart, r.policy, s); // a voice that has been idle
        noteOnCycle = e.tickPeriod();                   // the note-on one period later
    }
    const auto snapshot = [&] (std::uint32_t k) {
        if (target < 0)
            (*columns)[k].regs = s.regs;
        else
            (*perturbed)[static_cast<std::size_t> (target)][k] = s.regs;
    };
    s.slot = 0;
    e.noteOn (noteOnCycle, program, r.policy, false, s); // tick 0 runs now
    snapshot (0);
    for (std::uint32_t k = 1; k < ticks; ++k)
    {
        if (k == offTick)
        {
            // half a step after the last held step (a tick on the note-off's own cycle would run first: 8.13)
            s.slot = static_cast<std::int32_t> (k);
            e.noteOff (e.nextTickCycle() - (e.tickPeriod() - e.tickPeriod() / 2), s);
        }
        s.slot = static_cast<std::int32_t> (e.tickIndex());
        e.runTick (s);
        snapshot (k);
    }
}

void TableTimelineModel::run (const prg::Program& program, const eng::HostInputs& host, const TimelineRun& r)
{
    const std::uint32_t ticks = std::clamp<std::uint32_t> (r.ticks, 1u, static_cast<std::uint32_t> (kMaxTicks));
    periodCycles = std::max<std::uint32_t> (r.period, eng::kMinTickPeriod);
    clock = std::max<std::uint32_t> (r.clockHz, 1000u);
    offTick = std::max<std::uint32_t> (r.noteOffTick, 1u); // the note-on runs step 0: the key is released after it at the earliest
    ticksRun = static_cast<int> (ticks);
    firstwaveSlot0 = r.policy != eng::RestartPolicy::authentic && program.restart.mode != static_cast<std::uint8_t> (prg::RestartMode::off)
                     && program.restart.hasFirstWave != 0;

    // 1. What the controls alone write (no table): the registers after the first step, through the same engine.
    {
        TimelineRun plain = r;
        plain.idleFirst = false;
        sink->begin (nullptr, 0);
        runOnce (prg::emptyProgram(), host, plain, *sink, 1, 0);
        hostRegs = sink->regs;
    }

    // 2. The same table twice more, with every host value the table can own changed (two different ways) and the host pitch
    //    128 semitones lower and higher. The table's flow does not depend on the host values, so a register field that keeps its
    //    value in all three runs at a step is the table's there (captionSource), and a frequency that keeps its value is an
    //    absolute pitch. The shift is wide enough that a relative pitch cannot be fooled by a clamp: the run's pitch is at most
    //    60 + 24 + 1 (coarse, fine) + 96 (the largest relative step) and at least 60 - 24 - 1 - 96, so 128 semitones down or up
    //    always lands strictly inside the range the engine's frequencyRegister passes through unclamped (below the top of either
    //    resolution, above the bottom), and a relative pitch then differs in at least one of the two runs. An absolute pitch
    //    ignores the host pitch and never differs.
    for (int variant = 0; variant < 2; ++variant)
    {
        eng::HostInputs h = host;
        const double shift = variant == 0 ? -128.0 : 128.0;
        for (int n = 0; n < 3; ++n)
        {
            auto& o = h.osc[n];
            o.semitones += shift;
            if (program.lanes[n].numRows > 0)
            {
                // the waveform bits differ from the main run's (0 when the oscillator is off) and between the two runs; the
                // oscillator is active either way (its lane has rows), so nothing else about the run changes
                const std::uint8_t w = host.osc[n].enabled ? static_cast<std::uint8_t> (host.osc[n].waveBits & 0xf0) : std::uint8_t { 0 };
                o.enabled = true;
                o.waveBits = variant == 0 ? (w == 0x10 ? std::uint8_t { 0x20 } : std::uint8_t { 0x10 }) : (w == 0x40 ? std::uint8_t { 0x80 } : std::uint8_t { 0x40 });
            }
            const double pw = static_cast<double> (o.pulseWidth) + (variant == 0 ? 1365.0 : 2730.0);
            o.pulseWidth = static_cast<float> (std::fmod (std::max (pw, 0.0), 4096.0));
            o.attackDecay = static_cast<std::uint8_t> (o.attackDecay ^ (variant == 0 ? 0xff : 0x5a));
            o.sustainRelease = static_cast<std::uint8_t> (o.sustainRelease ^ (variant == 0 ? 0xff : 0x5a));
        }
        const double fc = static_cast<double> (h.filter.cutoff) + (variant == 0 ? 683.0 : 1366.0);
        h.filter.cutoff = static_cast<float> (std::fmod (std::max (fc, 0.0), 2048.0));
        h.filter.resonance = static_cast<std::uint8_t> ((h.filter.resonance + (variant == 0 ? 5 : 10)) & 15);
        h.filter.routing = static_cast<std::uint8_t> ((h.filter.routing ^ (variant == 0 ? 7 : 5)) & 7);
        h.filter.mode = static_cast<std::uint8_t> ((h.filter.mode ^ (variant == 0 ? 7 : 3)) & 7);
        h.filter.volume = static_cast<std::uint8_t> ((h.filter.volume + (variant == 0 ? 5 : 10)) & 15);
        sink->begin (nullptr, 0);
        runOnce (program, h, r, *sink, ticks, variant);
    }

    // 3. The run itself, recorded.
    sink->begin (writeBuffer.get(), kMaxWrites);
    runOnce (program, host, r, *sink, ticks, -1);
    writeCount = sink->count;
    overflow = sink->overflow;

    for (std::uint32_t k = 0; k < ticks; ++k)
    {
        auto& c = (*columns)[k];
        for (std::size_t n = 0; n < 3; ++n)
        {
            const double f = c.regs.freq[n];
            c.semitones[n] = static_cast<float> (noteNumberOf (f));
            c.absolutePitch[n] = f > 0.0 && sameValue (f, (*perturbed)[0][k].freq[n]) && sameValue (f, (*perturbed)[1][k].freq[n]);
        }
    }
}

double TableTimelineModel::noteNumberOf (double reg) const noexcept
{
    if (! (reg > 0.0) || ! std::isfinite (reg))
        return 0.0;
    const double hz = reg * static_cast<double> (clock) / 16777216.0;
    return 69.0 + 12.0 * std::log2 (hz / 440.0);
}

namespace
{
bool wholeRegister (CaptionField f) noexcept
{
    // pulse width and cutoff: a sweep or ping-pong that starts from the control's own value writes values that depend on it, so
    // the three runs disagree although the table writes; but the host values do not change during the run, so the engine writes
    // these registers for the controls only at step 0 (or never): any write from step 1 on is the table's
    return (f >= CaptionField::pulse1 && f <= CaptionField::pulse3) || f == CaptionField::cutoff;
}
} // namespace

TableTimelineModel::CutoffStart TableTimelineModel::cutoffStart() const noexcept
{
    const int end = std::min (static_cast<int> (offTick), ticksRun); // the held steps
    const auto agree = [this] (int k) {
        const auto ku = static_cast<std::size_t> (k);
        const double v = (*columns)[ku].regs.cutoff;
        return sameValue (v, (*perturbed)[0][ku].cutoff) && sameValue (v, (*perturbed)[1][ku].cutoff);
    };
    if (end <= 0)
        return CutoffStart::setLater;
    if (agree (0))
        return CutoffStart::setAtNoteOn;
    // the first held step at which the table writes the cutoff: at step 0 a value other than the controls' own, later any write
    // (the host values do not change during the run, so the engine writes the cutoff for the controls at step 0 only)
    std::array<bool, kMaxTicks> wrote {};
    for (int i = 0; i < writeCount; ++i)
    {
        const TimelineWrite& w = writeBuffer[static_cast<std::size_t> (i)];
        if (w.kind == TimelineWrite::Kind::cutoff && w.slot >= 0 && w.slot < end)
            wrote[static_cast<std::size_t> (w.slot)] = true;
    }
    for (int k = 0; k < end; ++k)
    {
        const bool tableWrite = k == 0 ? ! sameValue ((*columns)[0].regs.cutoff, hostRegs.cutoff) : wrote[static_cast<std::size_t> (k)];
        if (tableWrite)
            return agree (k) ? CutoffStart::setLater : CutoffStart::sweptFromControl;
    }
    return CutoffStart::setLater;
}

CaptionSource TableTimelineModel::captionSource (CaptionField field, std::uint32_t movesMask) const noexcept
{
    CaptionSource out;
    const int fi = static_cast<int> (field);
    const int osc = fi < 12 ? fi % 3 : 0;
    const auto fieldOf = [&] (const TimelineRegisters& r) -> double {
        switch (field)
        {
            case CaptionField::control1:
            case CaptionField::control2:
            case CaptionField::control3: return static_cast<double> (r.ctrl[osc] & 0xfe); // not the gate
            case CaptionField::envelope1:
            case CaptionField::envelope2:
            case CaptionField::envelope3: return static_cast<double> ((r.ad[osc] << 8) | r.sr[osc]);
            case CaptionField::frequency1:
            case CaptionField::frequency2:
            case CaptionField::frequency3: return r.freq[osc];
            case CaptionField::pulse1:
            case CaptionField::pulse2:
            case CaptionField::pulse3: return r.pw[osc];
            case CaptionField::cutoff: return r.cutoff;
            case CaptionField::resonance: return static_cast<double> (r.resRoute >> 4);
            case CaptionField::routing: return static_cast<double> (r.resRoute & 7);
            case CaptionField::mode: return static_cast<double> ((r.modeVol >> 4) & 7);
            case CaptionField::volume: return static_cast<double> (r.modeVol & 15);
            case CaptionField::count_: break;
        }
        return 0.0;
    };
    const int end = std::min (static_cast<int> (offTick), ticksRun); // the held steps
    if (end <= 0)
        return out;

    if (field >= CaptionField::frequency1 && field <= CaptionField::frequency3)
    {
        // a pitch: the table sets it from the first held step with an absolute pitch (a relative pitch adds to the controls). A
        // later held step with another absolute pitch moves it; a later held step with a relative pitch makes it follow the key,
        // whatever frequency that gives at the run's note (`=60` then `+0` sounds the same at note 60 only). A relative step does
        // not give the pitch back for good, so the "owned at every step from k0" rule of the other fields does not apply.
        for (int k = 0; k < end; ++k)
        {
            if (! (*columns)[static_cast<std::size_t> (k)].absolutePitch[osc])
                continue;
            out.state = CaptionSource::State::value;
            out.step = k;
            out.value = fieldOf ((*columns)[static_cast<std::size_t> (k)].regs);
            for (int j = k + 1; j < end; ++j)
            {
                const auto& col = (*columns)[static_cast<std::size_t> (j)];
                if (! col.absolutePitch[osc])
                    out.followsKey = out.followsKey || col.regs.freq[osc] > 0.0;
                else if (! sameValue (fieldOf (col.regs), out.value))
                    out.moves = true;
            }
            return out;
        }
        return out; // never absolute in the held steps: set later by the table
    }

    // the steps at which the main run writes this field's register (for the whole-register rule)
    std::array<bool, kMaxTicks> wrote {};
    if (wholeRegister (field))
        for (int i = 0; i < writeCount; ++i)
        {
            const TimelineWrite& w = writeBuffer[static_cast<std::size_t> (i)];
            const bool mine = field == CaptionField::cutoff ? w.kind == TimelineWrite::Kind::cutoff
                                                            : (w.kind == TimelineWrite::Kind::pulseWidth && w.osc == osc);
            if (mine && w.slot >= 0 && w.slot < end)
                wrote[static_cast<std::size_t> (w.slot)] = true;
        }
    const double host = fieldOf (hostRegs);

    // owned[k]: the field holds the table's value after step k
    std::array<bool, kMaxTicks> owned {};
    bool sticky = false;
    for (int k = 0; k < end; ++k)
    {
        const auto ku = static_cast<std::size_t> (k);
        const auto& main = (*columns)[ku].regs;
        bool o = false;
        if (field >= CaptionField::frequency1 && field <= CaptionField::frequency3)
            o = (*columns)[ku].absolutePitch[osc];
        else
            o = sameValue (fieldOf (main), fieldOf ((*perturbed)[0][ku])) && sameValue (fieldOf (main), fieldOf ((*perturbed)[1][ku]));
        if (field <= CaptionField::control3 && k == 0 && firstwaveSlot0)
            o = false; // the restart section's firstwave writes step 0's control: not ownership (9.9.7)
        if (wholeRegister (field) && wrote[ku] && (k >= 1 || ! sameValue (fieldOf (main), host)))
            sticky = true;
        owned[ku] = o || sticky;
    }
    // the table owns the field from the first step after which it owns it at every held step (the engine never gives a field
    // back within a note; the only exception, firstwave at step 0, is excluded above)
    int k0 = end;
    while (k0 > 0 && owned[static_cast<std::size_t> (k0 - 1)])
        --k0;
    if (k0 >= end)
        return out; // set later by the table (or never)
    out.state = CaptionSource::State::value;
    out.step = k0;
    out.value = fieldOf ((*columns)[static_cast<std::size_t> (k0)].regs);
    // "then moves" over the bits of the mask only (a whole-number field; pulse width and cutoff are compared whole)
    const bool whole = wholeRegister (field);
    const auto bitsOf = [&] (double v) { return whole ? v : static_cast<double> (static_cast<std::uint32_t> (v) & movesMask); };
    const double first = bitsOf (out.value);
    for (int k = k0 + 1; k < end; ++k)
        if (! sameValue (bitsOf (fieldOf ((*columns)[static_cast<std::size_t> (k)].regs)), first))
            out.moves = true;
    return out;
}
} // namespace bs::ui::model
