#include "bside/program/TableMarks.h"

namespace vs::bside::program
{
TableMarks tableMarks (const Program& p) noexcept
{
    TableMarks t;
    for (int lane = 0; lane < kNumLanes; ++lane)
    {
        LaneMarks& m = t.lanes[lane];
        const LaneInfo& li = p.lanes[lane];
        const LaneKind kind = laneKind (lane);
        for (int r = 0; r < li.numRows && r < kMaxRowsPerLane && li.firstRow + r < kMaxRows; ++r)
        {
            ++t.rowsScanned;
            const Row& row = p.rows[li.firstRow + r];
            for (int c = 0; c < row.numCmds && row.firstCmd + c < kMaxCommands; ++c)
            {
                const Cmd& cmd = p.cmds[row.firstCmd + c];
                const bool absolute = static_cast<PitchKind> (cmd.a) == PitchKind::absolute;
                switch (static_cast<Op> (cmd.op))
                {
                    case Op::wave:
                        if (kind == LaneKind::Wave)
                        {
                            m.wave = true;
                            m.absolutePitch = m.absolutePitch || absolute;
                            m.waveBits = static_cast<std::uint8_t> (m.waveBits | (cmd.u0 & 0xf0));
                        }
                        break;
                    case Op::pitch:
                        if (kind == LaneKind::Wave)
                            m.absolutePitch = m.absolutePitch || absolute;
                        break;
                    case Op::adsr: m.adsr = m.adsr || kind == LaneKind::Wave; break;
                    case Op::pulseSet: m.pulseSet = m.pulseSet || kind == LaneKind::Pulse; break;
                    case Op::pulseSweep: m.pulseSweep = m.pulseSweep || kind == LaneKind::Pulse; break;
                    case Op::pulsePingPong: m.pulsePingPong = m.pulsePingPong || kind == LaneKind::Pulse; break;
                    case Op::cutoff: m.cutoff = m.cutoff || kind == LaneKind::Filter; break;
                    case Op::cutoffSweep: m.cutoffSweep = m.cutoffSweep || kind == LaneKind::Filter; break;
                    case Op::res: m.res = m.res || kind == LaneKind::Filter; break;
                    case Op::volume: m.volume = m.volume || kind == LaneKind::Filter; break;
                    case Op::mode: m.mode = m.mode || kind == LaneKind::Filter; break;
                    case Op::route: m.route = m.route || kind == LaneKind::Filter; break;
                    case Op::none:
                    case Op::gateOn:  // gate on / gate off mark nothing (9.9.7)
                    case Op::gateOff:
                    case Op::jump:    // flow commands mark nothing
                    case Op::repeat:
                    case Op::end:
                    case Op::count_: break;
                }
            }
        }
    }
    return t;
}

bool hasSweep (const TableMarks& marks) noexcept
{
    for (int n = 0; n < 3; ++n)
        if (marks.lanes[Pulse1 + n].pulseSweep || marks.lanes[Pulse1 + n].pulsePingPong)
            return true;
    return marks.lanes[Filter].cutoffSweep;
}

namespace
{
struct Writer
{
    MarkedControl* out;
    int capacity;
    int count = 0;
    void add (const char* suffix, int lane, MarkCaption caption) noexcept
    {
        if (count < capacity && count < kMaxMarkedControls)
            out[count++] = MarkedControl { suffix, lane, caption };
    }
};

constexpr const char* kWave[3][3] = { { "osc1.wave", "osc1.sync", "osc1.ring" },
                                      { "osc2.wave", "osc2.sync", "osc2.ring" },
                                      { "osc3.wave", "osc3.sync", "osc3.ring" } };
constexpr const char* kEnvelope[3][4] = { { "osc1.attack", "osc1.decay", "osc1.sustain", "osc1.release" },
                                          { "osc2.attack", "osc2.decay", "osc2.sustain", "osc2.release" },
                                          { "osc3.attack", "osc3.decay", "osc3.sustain", "osc3.release" } };
constexpr const char* kTune[3][2] = { { "osc1.coarse", "osc1.fine" }, { "osc2.coarse", "osc2.fine" }, { "osc3.coarse", "osc3.fine" } };
constexpr const char* kPulse[3] = { "osc1.pw", "osc2.pw", "osc3.pw" };
constexpr const char* kRoute[3] = { "osc1.filter", "osc2.filter", "osc3.filter" };
} // namespace

int markedControls (const TableMarks& marks, MarkedControl* out, int capacity) noexcept
{
    Writer w { out, capacity };
    for (int n = 0; n < 3; ++n)
    {
        const LaneMarks& m = marks.lanes[Wave1 + n];
        if (m.wave)
            for (const char* s : kWave[n])
                w.add (s, Wave1 + n, MarkCaption::writtenValue);
        if (m.adsr)
            for (const char* s : kEnvelope[n])
                w.add (s, Wave1 + n, MarkCaption::adsr);
        if (m.absolutePitch) // a relative pitch adds to coarse and fine: no mark
            for (const char* s : kTune[n])
                w.add (s, Wave1 + n, MarkCaption::notePitch);
    }
    for (int n = 0; n < 3; ++n)
    {
        const LaneMarks& m = marks.lanes[Pulse1 + n];
        if (m.pulseSet || m.pulseSweep || m.pulsePingPong)
            w.add (kPulse[n], Pulse1 + n, MarkCaption::writtenValue);
    }
    const LaneMarks& f = marks.lanes[Filter];
    if (f.cutoff || f.cutoffSweep)
        w.add ("filter.cutoff", Filter, MarkCaption::writtenValue);
    if (f.cutoff)
    {
        // a `cutoff` command makes effCutoff replace the host cutoff, into which hostFor folds key follow and velocity (owner
        // decision F25); a sweep alone starts from that host cutoff, so they still act. Whether the command owns the cutoff from the
        // note-on is the display run's to say (TableTimelineModel::cutoffStart): the editor drops these marks when it does not.
        w.add ("filter.key_follow", Filter, MarkCaption::noEffect);
        w.add ("vel.cutoff", Filter, MarkCaption::noEffect);
    }
    if (f.res)
        w.add ("filter.resonance", Filter, MarkCaption::writtenValue);
    if (f.mode)
        w.add ("filter.mode", Filter, MarkCaption::writtenValue);
    if (f.route)
        for (const char* s : kRoute)
            w.add (s, Filter, MarkCaption::writtenValue);
    if (f.volume)
        w.add ("chip.volume", Filter, MarkCaption::writtenValue);
    return w.count;
}
} // namespace vs::bside::program
