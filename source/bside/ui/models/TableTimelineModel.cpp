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
      shiftedFreq (std::make_unique<std::array<std::array<double, 3>, kMaxTicks>>()),
      sink (std::make_unique<Sink>()),
      engine (std::make_unique<eng::ProgramEngine>())
{
}

TableTimelineModel::~TableTimelineModel() = default;

void TableTimelineModel::runOnce (const prg::Program& program, const eng::HostInputs& host, const TimelineRun& r, Sink& s, std::uint32_t ticks,
                                  bool intoColumns)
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
        if (intoColumns)
            (*columns)[k].regs = s.regs;
        else
            for (std::size_t n = 0; n < 3; ++n)
                (*shiftedFreq)[k][n] = s.regs.freq[n];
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
        runOnce (prg::emptyProgram(), host, plain, *sink, 1, false);
        hostRegs = sink->regs;
    }

    // 2. The same table with every host pitch a semitone higher: a frequency that does not move is an absolute pitch.
    {
        eng::HostInputs up = host;
        for (auto& o : up.osc)
            o.semitones += 1.0;
        sink->begin (nullptr, 0);
        runOnce (program, up, r, *sink, ticks, false);
    }

    // 3. The run itself, recorded.
    sink->begin (writeBuffer.get(), kMaxWrites);
    runOnce (program, host, r, *sink, ticks, true);
    writeCount = sink->count;
    overflow = sink->overflow;

    for (std::uint32_t k = 0; k < ticks; ++k)
    {
        auto& c = (*columns)[k];
        for (std::size_t n = 0; n < 3; ++n)
        {
            const double f = c.regs.freq[n];
            c.semitones[n] = static_cast<float> (noteNumberOf (f));
            c.absolutePitch[n] = f > 0.0 && sameValue (f, (*shiftedFreq)[k][n]);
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
enum class Group : std::uint8_t { control, envelope, frequency, pulse, cutoff, resRoute, modeVol };

bool wholeRegister (CaptionField f) noexcept
{
    // a write of these is the table's from step 1 on: the host values do not change during the run, so the engine writes the
    // host's value only at step 0 (or when a table write moves the register away from it first)
    return (f >= CaptionField::envelope1 && f <= CaptionField::pulse3) || f == CaptionField::cutoff;
}
} // namespace

CaptionSource TableTimelineModel::captionSource (CaptionField field) const noexcept
{
    CaptionSource out;
    const int fi = static_cast<int> (field);
    const int osc = fi < 12 ? fi % 3 : 0;
    const auto groupOf = [] (CaptionField f) {
        const int i = static_cast<int> (f);
        if (i < 3) return Group::control;
        if (i < 6) return Group::envelope;
        if (i < 9) return Group::frequency;
        if (i < 12) return Group::pulse;
        if (f == CaptionField::cutoff) return Group::cutoff;
        if (f == CaptionField::resonance || f == CaptionField::routing) return Group::resRoute;
        return Group::modeVol;
    };
    const Group g = groupOf (field);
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
    const auto touches = [&] (const TimelineWrite& w) {
        switch (w.kind)
        {
            case TimelineWrite::Kind::control: return g == Group::control && w.osc == osc;
            case TimelineWrite::Kind::envelope: return g == Group::envelope && w.osc == osc;
            case TimelineWrite::Kind::frequency: return g == Group::frequency && w.osc == osc;
            case TimelineWrite::Kind::pulseWidth: return g == Group::pulse && w.osc == osc;
            case TimelineWrite::Kind::cutoff: return g == Group::cutoff;
            case TimelineWrite::Kind::resonanceRouting: return g == Group::resRoute;
            case TimelineWrite::Kind::modeVolume: return g == Group::modeVol;
            case TimelineWrite::Kind::clearEnvelopeTimers:
            case TimelineWrite::Kind::resetChip: return false;
        }
        return false;
    };
    const double host = fieldOf (hostRegs);
    TimelineRegisters regs;
    bool found = false;
    for (int i = 0; i < writeCount; ++i)
    {
        const TimelineWrite& w = writeBuffer[static_cast<std::size_t> (i)];
        switch (w.kind) // the registers as this write leaves them
        {
            case TimelineWrite::Kind::frequency: regs.freq[w.osc] = w.value; break;
            case TimelineWrite::Kind::pulseWidth: regs.pw[w.osc] = w.value; break;
            case TimelineWrite::Kind::control: regs.ctrl[w.osc] = w.a; break;
            case TimelineWrite::Kind::envelope:
                regs.ad[w.osc] = w.a;
                regs.sr[w.osc] = w.b;
                break;
            case TimelineWrite::Kind::cutoff: regs.cutoff = w.value; break;
            case TimelineWrite::Kind::resonanceRouting: regs.resRoute = w.a; break;
            case TimelineWrite::Kind::modeVolume: regs.modeVol = w.a; break;
            case TimelineWrite::Kind::resetChip: regs = TimelineRegisters {}; break;
            case TimelineWrite::Kind::clearEnvelopeTimers: break;
        }
        if (w.slot < 0 || w.slot >= static_cast<std::int32_t> (offTick) || ! touches (w))
            continue; // the idle writes, the note-off and after it, other registers
        if (g == Group::control && w.slot == 0 && firstwaveSlot0)
            continue; // the restart section's firstwave owns step 0's control (9.9.7: it marks nothing)
        const double v = fieldOf (regs);
        const bool tables = ! sameValue (v, host) || (w.slot >= 1 && wholeRegister (field));
        if (! tables)
            continue;
        if (! found)
        {
            found = true;
            out.state = CaptionSource::State::value;
            out.value = v;
        }
        else if (! sameValue (v, out.value))
            out.moves = true;
    }
    return out;
}
} // namespace bs::ui::model
