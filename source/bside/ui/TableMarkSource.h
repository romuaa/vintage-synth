#pragma once

// The "set by table" marks, computed in one place (docs/architecture.md 9.9.7, owner decisions F21 and F25). Per part: the
// part's compiled table, its TableMarks, the rows of each wave lane and, for each marked control, the caption. A page asks
// `update (part)` on a mirror tick and reads the result; nothing is recomputed unless the part's table generation moved or
// an input of the display run did (the step speed, the offsets, the chip, the restart policy). Message thread only.
//
// The captions describe one note, middle C (60) at full velocity, played at rest: the display run of 9.9.4.4. A value comes
// out in the parameter's OWN text (its text function), a pitch as a note name.

#include "bside/engine/HostMapping.h"
#include "bside/engine/Part.h"
#include "bside/program/TableMarks.h"
#include "bside/program/TableReader.h"
#include "bside/ui/PageSupport.h"
#include "bside/ui/models/StepSpeedText.h"
#include "bside/ui/models/TableTimelineModel.h"
#include "common/ui/controls/SegmentedSwitch.h"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace bs::ui
{
class TableMarkSource
{
public:
    /** One marked control: its mirror index, which kind of caption it has and the caption. */
    struct Entry
    {
        int paramIndex = -1;
        vs::bside::program::MarkCaption kind = vs::bside::program::MarkCaption::writtenValue;
        juce::String caption;
    };

    struct PartState
    {
        /** Counts every change of what the page shows from the table (marks, lane rows, route, sweep). */
        std::uint32_t version = 0;
        bool hasTable = false;
        std::array<int, 3> laneRows {};
        bool hasRoute = false, hasSweep = false;
        std::vector<Entry> entries;
    };

    TableMarkSource (vs::presets::PresetManager& presetManager, vs::ui::ParamMirror& mirrorToRead, const vs::UiFeed& uiFeed)
        : presets (presetManager), mirror (mirrorToRead), feed (uiFeed),
          readers { PartParamReader (mirrorToRead, 0), PartParamReader (mirrorToRead, 1) },
          program (std::make_unique<vs::bside::program::Program>()), timeline (std::make_unique<model::TableTimelineModel>()),
          host (std::make_unique<vs::bside::engine::HostInputs>())
    {
        clockIndex = mirror.indexOf ("chip.clock");
        arpTempoIndex = mirror.indexOf ("arp.tempo");
    }

    /** The marks of `part` for the table and the controls now; recomputed only when an input changed. */
    const PartState& update (int part)
    {
        const auto slot = static_cast<std::size_t> (part == 1 ? 1 : 0);
        auto& st = state[slot];
        auto& seenIn = seen[slot];
        const PartParams params = readers[slot].read();
        bool playing = false;
        const float bpm = tempoInUse (feed, mirror, arpTempoIndex, playing);
        const auto now = StepSpeedInputs::read (params, clockIndex >= 0 ? mirror.value (clockIndex) : 0.0f, presets.tableGeneration (static_cast<int> (slot)), bpm, playing);
        if (everComputed[slot] && now.sameSpeed (seenIn.speed) && runInputsSame (params, seenIn.params))
            return st;
        recompute (static_cast<int> (slot), params, now);
        seenIn.speed = now;
        seenIn.params = params;
        everComputed[slot] = true;
        return st;
    }

    /** How many display runs were made (tests: the marks are recomputed per generation, not per tick). */
    int runs() const noexcept { return runCount; }

    /** Applies `st` to the bound controls in `targets` (page order): the marked ones get their mark, the others lose theirs. */
    static void apply (const PartState& st, const std::vector<vs::ui::BoundComponent*>& targets)
    {
        for (auto* c : targets)
        {
            const Entry* hit = nullptr;
            for (const auto& e : st.entries)
                if (e.paramIndex == c->getParamIndex())
                    hit = &e;
            if (hit == nullptr)
            {
                if (c->hasOverrideMark())
                    c->clearOverrideMark();
            }
            else if (! c->hasOverrideMark() || c->getOverrideCaption() != hit->caption)
            {
                // a toggle is narrow: its badge is the short word, so that the caption beside it has room
                if (dynamic_cast<vs::ui::Toggle*> (c) != nullptr)
                    c->setOverrideMark (hit->caption, "TABLE");
                else
                    c->setOverrideMark (hit->caption);
            }
        }
    }

    /** Every bound control below `root`, with a param index. */
    static void collect (juce::Component& root, std::vector<vs::ui::BoundComponent*>& out)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* bound = dynamic_cast<vs::ui::BoundComponent*> (child))
                if (bound->getParamIndex() >= 0)
                    out.push_back (bound);
            collect (*child, out);
        }
    }

    static juce::String noteName (int note)
    {
        static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = std::clamp (note, 0, 127);
        return juce::String (names[n % 12]) + juce::String (n / 12 - 1);
    }

private:
    struct Seen
    {
        StepSpeedInputs speed;
        PartParams params {};
    };

    /** The inputs of the display run besides the step speed (StepSpeedInputs: tick.rate, tick.mult, tick.sync, tick.free_hz,
        chip.clock, the tempo only under Follow tempo, the table generation). Exactly these, because the caption shows values that
        depend on them: macro.pw_offset, macro.cutoff_offset and macro.sweep_depth (a written width, cutoff or sweep includes the
        offset and the depth), restart.policy (the first steps), chip.resolution (Authentic rounds the registers), chip.model and
        chip.variation (the cutoff's Hz text). A change of any other control cannot change what the table owns or writes: the
        run's owned fields do not depend on the host values (TableTimelineModel perturbs them). update() compares these once per
        call and stores them when it recomputes, so a page that calls it after another one in the same mirror tick finds nothing
        changed: continuous automation of one of them costs one run per part per tick at most. */
    static bool runInputsSame (const PartParams& a, const PartParams& b) noexcept
    {
        return StepSpeedInputs::sameFloat (a.macroPwOffset, b.macroPwOffset) && StepSpeedInputs::sameFloat (a.macroCutoffOffset, b.macroCutoffOffset)
               && StepSpeedInputs::sameFloat (a.macroSweepDepth, b.macroSweepDepth) && a.restartPolicy == b.restartPolicy
               && a.chipResolution == b.chipResolution && a.chipModel == b.chipModel && StepSpeedInputs::sameFloat (a.chipVariation, b.chipVariation);
    }

    static vs::bside::engine::RestartPolicy policyOf (int choice) noexcept
    {
        switch (choice)
        {
            case 1: return vs::bside::engine::RestartPolicy::precondition;
            case 2: return vs::bside::engine::RestartPolicy::authentic;
            default: return vs::bside::engine::RestartPolicy::clean;
        }
    }

    /** The parameter's own text for a plain value. */
    juce::String textOf (int index, double plain) const
    {
        auto& p = mirror.parameter (index);
        return p.getText (p.convertTo0to1 (static_cast<float> (plain)), 0);
    }
    juce::String textOfNormalised (int index, double normalised) const
    {
        return mirror.parameter (index).getText (static_cast<float> (std::clamp (normalised, 0.0, 1.0)), 0);
    }

    void recompute (int part, const PartParams& params, const StepSpeedInputs& in)
    {
        namespace prg = vs::bside::program;
        namespace eng = vs::bside::engine;
        auto& st = state[static_cast<std::size_t> (part)];
        PartState next;
        next.version = st.version + 1;

        std::uint32_t gen = 0;
        const auto lines = presets.currentTable (part, gen);
        bool ok = false;
        if (! lines.empty())
        {
            std::string joined;
            for (std::size_t i = 0; i < lines.size(); ++i)
            {
                if (i > 0)
                    joined += '\n';
                joined += lines[i];
            }
            const auto result = std::make_unique<prg::ReadResult> (prg::readTable (joined));
            if (result->ok)
            {
                *program = result->program;
                ok = true;
            }
        }
        next.hasTable = ok;
        if (ok)
        {
            const auto marks = prg::tableMarks (*program);
            for (std::size_t n = 0; n < 3; ++n)
                next.laneRows[n] = program->lanes[n].numRows;
            next.hasRoute = prg::hasRoute (marks);
            next.hasSweep = prg::hasSweep (marks);

            model::StepSpeed speed;
            speed.rate = params.tickRate;
            speed.freeHz = static_cast<double> (params.tickFreeHz);
            speed.mult = params.tickMult;
            speed.sync = params.tickSync;
            speed.clockChoice = in.clockChoice;
            speed.bpm = static_cast<double> (in.bpm);
            speed.hostPlaying = in.playing;
            const auto figures = model::stepSpeedFigures (speed);
            const auto clockHz = Part::kClockHz[static_cast<std::size_t> (in.clockChoice)];
            const auto window = model::timelineWindow (figures.periodCycles, clockHz);
            *host = eng::hostInputsAtRest (params, 60, 1.0);
            model::TimelineRun run;
            run.period = figures.periodCycles;
            run.noteOffTick = window.noteOffTick;
            run.policy = policyOf (params.restartPolicy);
            run.clockHz = clockHz;
            run.authentic = params.chipResolution == 1;
            run.idleFirst = true;
            run.ticks = window.ticks;
            timeline->run (*program, *host, run);
            ++runCount;

            prg::MarkedControl marked[prg::kMaxMarkedControls];
            const int count = prg::markedControls (marks, marked, prg::kMaxMarkedControls);
            const auto prefix = prefixOf (part);
            for (int i = 0; i < count; ++i)
            {
                const int index = mirror.indexOf (prefix + marked[i].suffix);
                if (index < 0)
                    continue;
                next.entries.push_back ({ index, marked[i].caption, captionFor (marked[i], index, prefix) });
            }
        }
        st = std::move (next);
    }

    /** 9.9.7's caption column. */
    juce::String captionFor (const vs::bside::program::MarkedControl& m, int index, const juce::String& partPrefix) const
    {
        using vs::bside::program::MarkCaption;
        if (m.caption == MarkCaption::noEffect)
            return "no effect: the table sets the cutoff";
        const std::string suffix (m.suffix);
        const bool isOsc = suffix.rfind ("osc", 0) == 0 && suffix.size() > 5 && suffix[4] == '.';
        const int n = isOsc ? suffix[3] - '1' : 0;
        const std::string what = isOsc ? suffix.substr (5) : suffix;
        using F = model::CaptionField;
        const auto osc = [n] (F first) { return static_cast<F> (static_cast<int> (first) + n); };
        const auto source = [&] (F f) { return timeline->captionSource (f); };
        const juce::String later ("set later by the table");
        const auto written = [&] (const model::CaptionSource& src, const juce::String& text) {
            return "table: " + text + (src.moves ? ", then moves" : "");
        };
        using Src = model::CaptionSource;
        if (m.caption == MarkCaption::notePitch)
        {
            const auto src = source (osc (F::frequency1));
            if (src.state != Src::State::value)
                return later;
            return written (src, noteName (static_cast<int> (std::lround (timeline->noteNumberOf (src.value)))) + ", fixed pitch");
        }
        if (m.caption == MarkCaption::adsr)
        {
            const auto src = source (osc (F::envelope1));
            if (src.state != Src::State::value)
                return later;
            const int v = static_cast<int> (src.value);
            const auto oscId = suffix.substr (0, 5); // "oscN."
            const auto id = [&] (const char* tail) { return mirror.indexOf (partPrefix + oscId + tail); };
            const auto stage = [&] (const char* tail, int value) {
                const int i = id (tail);
                return i < 0 ? juce::String (value) : textOf (i, value);
            };
            return "Table at each note: A " + stage ("attack", (v >> 12) & 15) + ", D " + stage ("decay", (v >> 8) & 15) + ", S " + stage ("sustain", (v >> 4) & 15)
                   + ", R " + stage ("release", v & 15) + (src.moves ? ", then moves" : "");
        }
        // writtenValue
        Src src;
        juce::String text;
        const auto valueOf = [&] (F f) {
            src = source (f);
            return static_cast<int> (src.value);
        };
        if (what == "wave" || what == "sync" || what == "ring")
        {
            const int v = valueOf (osc (F::control1));
            if (src.state != Src::State::value)
                return later;
            if (what == "sync")
                text = textOf (index, (v >> 1) & 1);
            else if (what == "ring")
                text = textOf (index, (v >> 2) & 1);
            else
            {
                int w = 0;
                for (int k = 0; k < 9; ++k)
                    if (vs::bside::engine::hostmap_detail::kWaveBits[static_cast<std::size_t> (k)] == (v & 0xf0))
                        w = k;
                text = textOf (index, w);
            }
        }
        else if (what == "pw")
        {
            const auto s = source (osc (F::pulse1));
            if (s.state != Src::State::value)
                return later;
            src = s;
            text = textOf (index, s.value * 100.0 / static_cast<double> (bs::map::kPulseWidthMax));
        }
        else if (what == "filter.cutoff")
        {
            const auto s = source (F::cutoff);
            if (s.state != Src::State::value)
                return later;
            src = s;
            text = textOfNormalised (index, s.value / static_cast<double> (bs::map::kCutoffMax));
        }
        else if (what == "filter.resonance" || what == "chip.volume")
        {
            const int v = valueOf (what == "filter.resonance" ? F::resonance : F::volume);
            if (src.state != Src::State::value)
                return later;
            text = textOf (index, v);
        }
        else if (what == "filter.mode")
        {
            const int v = valueOf (F::mode);
            if (src.state != Src::State::value)
                return later;
            int k = 0;
            for (int i = 0; i < 8; ++i)
                if (vs::bside::engine::hostmap_detail::kModeBits[static_cast<std::size_t> (i)] == v)
                    k = i;
            text = textOf (index, k);
        }
        else if (what == "filter" && isOsc)
        {
            const int v = valueOf (F::routing);
            if (src.state != Src::State::value)
                return later;
            text = textOf (index, (v >> n) & 1);
        }
        else
            return later;
        return written (src, text);
    }

    vs::presets::PresetManager& presets;
    vs::ui::ParamMirror& mirror;
    const vs::UiFeed& feed;
    std::array<PartParamReader, 2> readers;
    std::unique_ptr<vs::bside::program::Program> program;
    std::unique_ptr<model::TableTimelineModel> timeline;
    std::unique_ptr<vs::bside::engine::HostInputs> host;
    std::array<PartState, 2> state;
    std::array<Seen, 2> seen;
    std::array<bool, 2> everComputed { false, false };
    int clockIndex = -1, arpTempoIndex = -1, runCount = 0;
};
} // namespace bs::ui
