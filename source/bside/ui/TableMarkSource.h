#pragma once

// The "set by table" marks, computed in one place (docs/architecture.md 9.9.7, owner decisions F21 and F25). Per part: the
// part's compiled table, its TableMarks, the rows of each wave lane and, for each marked control, the caption. A page asks
// `update (part)` on a mirror tick and reads the result; nothing is recomputed unless the part's table generation moved or
// an input of the display run did (the step speed, the offsets, the chip, the restart policy). Message thread only.
//
// The captions describe one note, middle C (60) at full velocity, played at rest: the display run of 9.9.4.4. A value comes
// out in the parameter's OWN text (its text function), a pitch as a note name.
//
// How a mark shows (the approved wireframe, 01b): a small badge outlined in the part's colour beside the control's label (drawn by
// BoundComponent; a control without a label row, a toggle, gets its badge on the page's line instead), and the caption on its own
// line UNDER the control or the group (MarkLine), the whole width, never cut: a shorter wording when the long one does not fit.
// The pages reserve those lines, so a mark appearing moves nothing. A screen reader hears one plain phrase per control
// ("set by the table: 25.0 %") with the help of its kind of mark: `ui.table_owned` (the table sets the value), `ui.table_moved`
// (the table's sweep starts from the control) or `ui.table_no_effect` (key follow and velocity while the table owns the cutoff).

#include "bside/engine/HostMapping.h"
#include "bside/engine/Part.h"
#include "bside/program/TableMarks.h"
#include "bside/program/TableReader.h"
#include "bside/ui/PageSupport.h"
#include "bside/ui/models/StepSpeedText.h"
#include "bside/ui/models/TableTimelineModel.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/graphs/GraphView.h"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace bs::ui
{
/** One line under a control or a group that the table sets (9.9.7): an optional outlined badge (for controls that draw none
    themselves), then the caption in small text, the whole width of the line. The long wording when it fits, else the short one
    (never cut with an ellipsis when one of them fits). Hidden while empty. Hovering it shows the help of its kind of mark (set()'s
    `helpId`, `ui.table_owned` by default); a screen reader reads it as static text. Message thread; paint() only draws what set() and resized() prepared. */
class MarkLine final : public juce::Component
{
public:
    MarkLine (vs::ui::UiContext& context, int partIndex, const juce::String& id) : ctx (context), part (partIndex)
    {
        setComponentID (id);
        setWantsKeyboardFocus (false);
        vs::ui::setHelp (*this, "ui.table_owned", "Set by table", ctx.help);
        setVisible (false);
    }

    /** Shows `text` (or `shortText` when `text` does not fit), after `badge` when not empty; when neither fits after `badge`, the
        short wording after `shortBadge` (if given). Empty `text` hides the line. Hovering shows the help `helpId`. */
    void set (const juce::String& text, const juce::String& shortText = {}, const juce::String& badge = {},
              const juce::String& helpId = "ui.table_owned", const juce::String& shortBadge = {})
    {
        if (helpId != help)
        {
            help = helpId;
            vs::ui::setHelp (*this, help, "Set by table", ctx.help);
        }
        if (text == longText && shortText == shortWording && badge == badgeText && shortBadge == shortBadgeText)
            return;
        longText = text;
        shortWording = shortText;
        badgeText = badge;
        shortBadgeText = shortBadge;
        layout();
        setVisible (text.isNotEmpty());
        repaint();
    }
    /** The wording drawn now (long or short; empty when hidden). */
    const juce::String& getText() const noexcept { return drawnText; }
    const juce::String& getBadge() const noexcept { return badgeText; }
    /** The badge drawn now (the long or the short one; empty when none). */
    const juce::String& getDrawnBadge() const noexcept { return drawnBadge; }
    /** Whether the drawn wording fits the line whole (tests: never cut). */
    bool fits() const noexcept { return textFits; }
    juce::Rectangle<float> getBadgeArea() const noexcept { return badgeArea; }
    juce::Rectangle<float> getTextArea() const noexcept { return textArea; }

    void resized() override { layout(); }
    void paint (juce::Graphics& g) override
    {
        if (drawnText.isEmpty())
            return;
        const auto acc = vs::ui::accentFor (part);
        if (! badgeArea.isEmpty())
        {
            g.setColour (acc);
            g.drawRoundedRectangle (badgeArea.reduced (0.5f), badgeArea.getHeight() * 0.5f, 1.0f);
            badgePrepared.draw (g);
        }
        g.setColour (vs::ui::colour (vs::ui::Tok::TextPrimary));
        textPrepared.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    /** Places `badge` (none when empty) at the left and the text area after it. */
    void placeBadge (const juce::String& badge)
    {
        const auto r = getLocalBounds().toFloat();
        badgeArea = {};
        float x = r.getX();
        if (badge.isNotEmpty())
        {
            const float w = vs::ui::PreparedText::widthOf (badge, ctx.theme.fonts().badgeBold) + 10.0f;
            badgeArea = { x, r.getCentreY() - 7.0f, w, 14.0f };
            x += w + 6.0f;
        }
        textArea = r.withLeft (x);
        drawnBadge = badge;
    }
    bool fitsNow (const juce::String& text) const { return vs::ui::PreparedText::widthOf (text, ctx.theme.fonts().small) <= textArea.getWidth(); }

    void layout()
    {
        const auto& fonts = ctx.theme.fonts();
        // the long wording after the badge; else the short wording after it; else the short wording after the short badge
        placeBadge (badgeText);
        drawnText = longText;
        textFits = fitsNow (longText);
        if (! textFits && shortWording.isNotEmpty())
        {
            drawnText = shortWording;
            textFits = fitsNow (shortWording);
        }
        if (! textFits && shortBadgeText.isNotEmpty() && badgeText.isNotEmpty())
        {
            placeBadge (shortBadgeText);
            drawnText = shortWording.isNotEmpty() ? shortWording : longText;
            textFits = fitsNow (drawnText);
        }
        if (drawnBadge.isNotEmpty())
            badgePrepared.setLine (drawnBadge, fonts.badgeBold, badgeArea, juce::Justification::centred);
        else
            badgePrepared.clear();
        if (drawnText.isNotEmpty())
            textPrepared.setLine (drawnText, fonts.small, textArea, juce::Justification::centredLeft);
        else
            textPrepared.clear();
        setTitle (drawnBadge.isNotEmpty() ? drawnBadge.substring (0, 1) + drawnBadge.substring (1).toLowerCase() + ": " + drawnText : drawnText);
    }

    vs::ui::UiContext& ctx;
    int part;
    juce::String help { "ui.table_owned" };
    juce::String longText, shortWording, badgeText, shortBadgeText, drawnText, drawnBadge;
    juce::Rectangle<float> badgeArea, textArea;
    vs::ui::PreparedText badgePrepared, textPrepared;
    bool textFits = true;
};

class TableMarkSource
{
public:
    /** One marked control: its mirror index, which kind of caption it has, the caption the page shows under it (and a shorter
        wording), the phrase a screen reader hears, the badge, and where the caption's value comes from. */
    struct Entry
    {
        int paramIndex = -1;
        vs::bside::program::MarkCaption kind = vs::bside::program::MarkCaption::writtenValue;
        juce::String caption, shortCaption;
        juce::String spoken;                            // "set by the table: 25.0 %"
        juce::String badge { "SET BY TABLE" }, shortBadge { "TABLE" };
        juce::String helpId { "ui.table_owned" };       // the help of this kind of mark (ui.table_owned, ui.table_moved, ui.table_no_effect)
        bool hasValue = false;                          // false: "set later by the table" (or no value: no effect)
        int step = -1;                                  // the held step whose value the caption names (-1: none); after 0: "from step N"
        double value = 0.0;                             // that value (register units or the field's bits)
        bool moves = false;                             // of this control's own field (9.9.7)
        bool followsKey = false;                        // a fixed pitch that a later relative step makes follow the key
        juce::String valueText;                         // the value in the parameter's own text ("25.0 %", "C5")
    };

    struct PartState
    {
        /** Counts every change of what the page shows from the table (marks, lane rows, route, sweep). */
        std::uint32_t version = 0;
        bool hasTable = false;
        std::array<int, 3> laneRows {};
        /** The waveform bits every `wave` command of wave lane N writes, or-ed: a wave the table plays though the control's wave
            lacks it (Pulse width and Ring stay active for it). */
        std::array<std::uint8_t, 3> tableWaveBits {};
        bool hasRoute = false, hasSweep = false;
        /** Which lanes sweep or ping-pong (pulse 1 ... 3, filter): those start from the control's own value, which then is a run input. */
        std::array<bool, 4> sweeps {};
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
        if (everComputed[slot] && now.sameSpeed (seenIn.speed) && runInputsSame (params, seenIn.params, st.sweeps))
            return st;
        recompute (static_cast<int> (slot), params, now);
        seenIn.speed = now;
        seenIn.params = params;
        everComputed[slot] = true;
        return st;
    }

    /** How many display runs were made (tests: the marks are recomputed per generation, not per tick). */
    int runs() const noexcept { return runCount; }

    /** Applies `st` to the bound controls in `targets` (page order): the marked ones get their mark (badge, spoken phrase, the help
        of their kind of mark), the others lose theirs. */
    static void apply (const PartState& st, const std::vector<vs::ui::BoundComponent*>& targets)
    {
        for (auto* c : targets)
        {
            const Entry* hit = find (st, c->getParamIndex());
            if (hit == nullptr)
            {
                if (c->hasOverrideMark())
                    c->clearOverrideMark();
            }
            else
                c->setOverrideMark (hit->spoken, hit->badge, hit->shortBadge, hit->helpId);
        }
    }

    /** The entry of the control with mirror index `paramIndex`, or null. */
    static const Entry* find (const PartState& st, int paramIndex) noexcept
    {
        for (const auto& e : st.entries)
            if (e.paramIndex == paramIndex)
                return &e;
        return nullptr;
    }

    /** Marks a picture's handle (a secondary binding of marked controls, 9.9.7) as the table's: drawn dimmed in the part's colour and
        said in its accessibility description. Dragging it still works (the controls stay editable). */
    static void markHandle (vs::ui::GraphHandle& h, int part, bool marked)
    {
        static const juce::String suffix (" (set by the table at each note; you can still drag it)");
        auto d = h.getDescription();
        if (d.endsWith (suffix))
            d = d.dropLastCharacters (suffix.length());
        h.setDescription (marked ? d + suffix : d);
        h.setAccent (marked ? vs::ui::accentFor (part).withAlpha (0.45f) : vs::ui::accentFor (part));
    }

    /** The note under a picture that keeps drawing the controls' own values while the table sets some of them (9.9.4: pictures
        draw the controls' values; 9.9.7). */
    static const juce::String& pictureNote()
    {
        static const juce::String note ("The table changes this while a note plays.");
        return note;
    }
    /** Shows pictureNote() on `line` when any of `controls` is marked, else hides it. Its help: `ui.table_moved` when every marked
        one is only moved from the control (a sweep), else `ui.table_owned`. */
    static void showPictureNote (const PartState& st, std::initializer_list<const vs::ui::BoundComponent*> controls, MarkLine& line)
    {
        bool any = false, allMoved = true;
        for (const auto* c : controls)
            if (const Entry* e = find (st, c->getParamIndex()))
            {
                any = true;
                allMoved = allMoved && e->helpId == "ui.table_moved";
            }
        line.set (any ? pictureNote() : juce::String(), {}, {}, any && allMoved ? "ui.table_moved" : "ui.table_owned");
    }

    /** Shows the caption of `c`'s entry on `line` (hidden when `c` is not marked). */
    static void showCaption (const PartState& st, const vs::ui::BoundComponent& c, MarkLine& line)
    {
        const Entry* e = find (st, c.getParamIndex());
        if (e == nullptr)
            line.set ({});
        else
            line.set (e->caption, e->shortCaption, {}, e->helpId);
    }

    /** One line for a group of toggles or switches that draw no badge themselves (sync and ring; the three routings): the badge
        first, then "table: " (or "table from step N: " when the table first sets them after step 0) and each marked control's
        `name` with its value (the parameter's own text, in lower case when `lower`), once; ", then moves" after each member whose
        own field moves (9.9.7: the sync bit and the ring bit are fields of their own), the members then parted by "; " so that
        it reads per member ("table: sync on, then moves; ring off"). Hidden when none is marked. */
    static void showGroup (const PartState& st, const std::vector<std::pair<const vs::ui::BoundComponent*, juce::String>>& members, bool lower,
                           MarkLine& line)
    {
        struct Item
        {
            juce::String nameAndValue;
            bool moves;
            int step;
        };
        std::vector<Item> items;
        bool anyMoves = false, later = false, any = false;
        for (const auto& [c, name] : members)
        {
            const Entry* e = find (st, c->getParamIndex());
            if (e == nullptr)
                continue;
            any = true;
            if (! e->hasValue)
            {
                later = true;
                continue;
            }
            anyMoves = anyMoves || e->moves;
            items.push_back ({ name + " " + (lower ? e->valueText.toLowerCase() : e->valueText), e->moves, e->step });
        }
        if (! any)
        {
            line.set ({});
            return;
        }
        if (items.empty())
        {
            line.set ("set later by the table", {}, "SET BY TABLE");
            return;
        }
        // one step for all (they share a register): in the prefix; otherwise each member says its own
        bool oneStep = true;
        for (const auto& i : items)
            oneStep = oneStep && i.step == items.front().step;
        // the short wording leaves "table" to the badge, and says "both move" / "all move" when every member moves
        const int first = items.front().step;
        const juce::String prefix = oneStep ? captionPrefix (first) : juce::String ("table: ");
        const juce::String shortPrefix = oneStep && first > 0 ? "from step " + juce::String (first + 1) + ": " : juce::String();
        bool allMove = items.size() > 1;
        for (const auto& i : items)
            allMove = allMove && i.moves;
        juce::String text (prefix), shortText (shortPrefix);
        const juce::String separator (anyMoves ? "; " : ", ");
        for (std::size_t k = 0; k < items.size(); ++k)
        {
            const auto& i = items[k];
            const juce::String from = ! oneStep && i.step > 0 ? " from step " + juce::String (i.step + 1) : juce::String();
            text << (k > 0 ? separator : juce::String()) << i.nameAndValue << from << (i.moves ? ", then moves" : "");
            if (allMove)
                shortText << (k > 0 ? ", " : "") << i.nameAndValue << from;
            else
                shortText << (k > 0 ? separator : juce::String()) << i.nameAndValue << from << (i.moves ? ", moves" : "");
        }
        if (allMove)
            shortText << (items.size() == 2 ? ", both move" : ", all move");
        if (later)
        {
            text << "; the rest later";
            shortText << "; rest later";
        }
        line.set (text, shortText, "SET BY TABLE", "ui.table_owned", "TABLE");
    }

    /** "table: " for a value the table sets from the note-on step, "table from step N: " (steps counted from 1) when it first sets
        it at held step `step` > 0: the control's own value sounds until then (9.9.7). */
    static juce::String captionPrefix (int step)
    {
        return step > 0 ? "table from step " + juce::String (step + 1) + ": " : juce::String ("table: ");
    }
    /** The spoken form of captionPrefix(). */
    static juce::String spokenPrefix (int step)
    {
        return step > 0 ? "set by the table from step " + juce::String (step + 1) + ": " : juce::String ("set by the table: ");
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
        chip.variation (the cutoff's Hz text); and, for a lane that sweeps or ping-pongs (`sweeps`, from TableMarks), the control
        the sweep starts from: oscN.pw for pulse lane N, and filter.cutoff, filter.key_follow and vel.cutoff for the filter lane
        (ProgramEngine::stepSweep and stepPingPong start from the host's pulse width and cutoff, into which hostFor folds key
        follow and velocity). A change of any other control cannot change what the table owns or writes: a field the table sets
        with `set`, `cutoff` and the other commands does not depend on the host values (TableTimelineModel perturbs them). update()
        compares these once per call and stores them when it recomputes, so a page that calls it after another one in the same
        mirror tick finds nothing changed: continuous automation of one of them costs one run per part per tick at most. */
    static bool runInputsSame (const PartParams& a, const PartParams& b, const std::array<bool, 4>& sweeps) noexcept
    {
        using S = StepSpeedInputs;
        const float aPw[3] { a.osc1Pw, a.osc2Pw, a.osc3Pw }, bPw[3] { b.osc1Pw, b.osc2Pw, b.osc3Pw };
        for (std::size_t n = 0; n < 3; ++n)
            if (sweeps[n] && ! S::sameFloat (aPw[n], bPw[n]))
                return false;
        if (sweeps[3]
            && ! (S::sameFloat (a.filterCutoff, b.filterCutoff) && S::sameFloat (a.filterKeyFollow, b.filterKeyFollow) && S::sameFloat (a.velCutoff, b.velCutoff)))
            return false;
        return S::sameFloat (a.macroPwOffset, b.macroPwOffset) && S::sameFloat (a.macroCutoffOffset, b.macroCutoffOffset)
               && S::sameFloat (a.macroSweepDepth, b.macroSweepDepth) && a.restartPolicy == b.restartPolicy
               && a.chipResolution == b.chipResolution && a.chipModel == b.chipModel && S::sameFloat (a.chipVariation, b.chipVariation);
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
            {
                next.laneRows[n] = program->lanes[n].numRows;
                next.tableWaveBits[n] = marks.lanes[prg::Wave1 + static_cast<int> (n)].waveBits;
            }
            next.hasRoute = prg::hasRoute (marks);
            next.hasSweep = prg::hasSweep (marks);
            for (std::size_t n = 0; n < 3; ++n)
                next.sweeps[n] = marks.lanes[prg::Pulse1 + static_cast<int> (n)].pulseSweep || marks.lanes[prg::Pulse1 + static_cast<int> (n)].pulsePingPong;
            next.sweeps[3] = marks.lanes[prg::Filter].cutoffSweep;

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
                Entry e;
                e.paramIndex = index;
                e.kind = marked[i].caption;
                if (fill (e, marked[i], index, prefix))
                    next.entries.push_back (std::move (e));
            }
        }
        st = std::move (next);
    }

    /** The waveform of control register value `v` in the wave switch's words: the switch's choice when the bits are one of its
        nine, else the name built from the bits in the switch's order and spelling (Tri, Saw, Pulse, Noise: "Pulse+Noise"), which a
        table can write (noise with another wave) though no choice has it. The chip's test bit (0x08), which holds the oscillator,
        is named after the wave ("Saw+Test"; "Test" alone with no wave bits). */
    juce::String waveName (int index, int v) const
    {
        const int bits = v & 0xf0;
        const bool test = (v & 0x08) != 0;
        if (bits == 0 && test)
            return "Test";
        juce::String out;
        for (int k = 0; k < 9 && out.isEmpty(); ++k)
            if (vs::bside::engine::hostmap_detail::kWaveBits[static_cast<std::size_t> (k)] == bits)
                out = textOf (index, k);
        if (out.isEmpty())
        {
            static const char* const names[4] = { "Tri", "Saw", "Pulse", "Noise" };
            for (int b = 0; b < 4; ++b)
                if ((bits & (0x10 << b)) != 0)
                    out << (out.isEmpty() ? "" : "+") << names[b];
        }
        return test ? out + "+Test" : out;
    }

    /** The step from which `src`'s value is the table's (the caption source's first owned step), for the tests' voice comparison. */
    static int stepOf (const model::CaptionSource& src) noexcept { return src.state == model::CaptionSource::State::value ? src.step : -1; }

    /** 9.9.7's caption column: fills `e` (caption, short caption, spoken phrase, badge, value) for the marked control `m`; false when
        the control is not marked after all (the run shows the mapping row does not apply). */
    bool fill (Entry& e, const vs::bside::program::MarkedControl& m, int index, const juce::String& partPrefix) const
    {
        using vs::bside::program::MarkCaption;
        using Src = model::CaptionSource;
        using F = model::CaptionField;
        const juce::String later ("set later by the table");
        const auto setLater = [&] {
            e.hasValue = false;
            e.caption = later;
            e.spoken = "set by the table later in the note";
            return true;
        };
        // "table: <value>" or "table from step N: <value>", then ", then moves" (another value of this control's own field later)
        // or, for a fixed pitch, ", then follows the key" (a later relative step; "moves" wins when both happen)
        const auto written = [&] (const Src& src, const juce::String& valueText, const juce::String& shortValue = {}) {
            e.hasValue = true;
            e.step = stepOf (src);
            e.value = src.value;
            e.moves = src.moves;
            e.followsKey = src.followsKey && ! src.moves;
            e.valueText = valueText;
            const juce::String tail = e.moves ? ", then moves" : (e.followsKey ? ", then follows the key" : "");
            e.caption = captionPrefix (e.step) + valueText + tail;
            if (shortValue.isNotEmpty())
                e.shortCaption = captionPrefix (e.step) + shortValue + (e.moves ? ", moves" : (e.followsKey ? ", follows the key" : ""));
            e.spoken = spokenPrefix (e.step) + valueText + (e.moves ? ", then the table moves it" : (e.followsKey ? ", then follows the key" : ""));
            return true;
        };
        using Start = model::TableTimelineModel::CutoffStart;
        if (m.caption == MarkCaption::noEffect)
        {
            // only while a `cutoff` command owns the cutoff from the note-on (effCutoff no longer reads the host cutoff, into which
            // key follow and velocity fold); a sweep from the control, or a cutoff set later, leaves them acting
            if (timeline->cutoffStart() != Start::setAtNoteOn)
                return false;
            e.caption = "no effect: the table sets the cutoff";
            e.spoken = e.caption;
            e.badge = "NO EFFECT";
            e.shortBadge = {};
            e.helpId = "ui.table_no_effect";
            return true;
        }
        const std::string suffix (m.suffix);
        const bool isOsc = suffix.rfind ("osc", 0) == 0 && suffix.size() > 5 && suffix[4] == '.';
        const int n = isOsc ? suffix[3] - '1' : 0;
        const std::string what = isOsc ? suffix.substr (5) : suffix;
        const auto osc = [n] (F first) { return static_cast<F> (static_cast<int> (first) + n); };
        const auto source = [&] (F f, std::uint32_t movesMask = 0xffffffffu) { return timeline->captionSource (f, movesMask); };
        if (m.caption == MarkCaption::notePitch)
        {
            const auto src = source (osc (F::frequency1));
            if (src.state != Src::State::value)
                return setLater();
            return written (src, noteName (static_cast<int> (std::lround (timeline->noteNumberOf (src.value)))) + ", fixed pitch");
        }
        if (m.caption == MarkCaption::adsr)
        {
            const auto src = source (osc (F::envelope1));
            if (src.state != Src::State::value)
                return setLater();
            const int v = static_cast<int> (src.value);
            const auto oscId = suffix.substr (0, 5); // "oscN."
            const auto stage = [&] (const char* tail, int value) {
                const int i = mirror.indexOf (partPrefix + oscId + tail);
                return i < 0 ? juce::String (value) : textOf (i, value);
            };
            const auto a = stage ("attack", (v >> 12) & 15), d = stage ("decay", (v >> 8) & 15), s = stage ("sustain", (v >> 4) & 15), r = stage ("release", v & 15);
            // the one caption under the envelope: ", then moves" when any stage moves
            written (src, "attack " + a + ", decay " + d + ", sustain " + s + ", release " + r, "A " + a + ", D " + d + ", S " + s + ", R " + r);
            // the control's own stage, for the screen reader: it moves only when that stage does (each stage is a field, 9.9.7)
            const bool isA = what == "attack", isD = what == "decay", isS = what == "sustain";
            const std::uint32_t mask = isA ? 0xf000u : (isD ? 0x0f00u : (isS ? 0x00f0u : 0x000fu));
            e.moves = source (osc (F::envelope1), mask).moves;
            const auto own = isA ? a : (isD ? d : (isS ? s : r));
            e.spoken = spokenPrefix (e.step) + own + (e.moves ? ", then the table moves it" : "");
            return true;
        }
        // writtenValue
        if (what == "wave" || what == "sync" || what == "ring")
        {
            // three fields of one register (9.9.7): the waveform bits (with the test bit), the sync bit, the ring bit; each moves on
            // its own
            const bool isSync = what == "sync", isRing = what == "ring";
            const auto src = source (osc (F::control1), isSync ? 0x02u : (isRing ? 0x04u : 0xf8u));
            if (src.state != Src::State::value)
                return setLater();
            const int v = static_cast<int> (src.value);
            if (isSync)
                return written (src, textOf (index, (v >> 1) & 1));
            if (isRing)
                return written (src, textOf (index, (v >> 2) & 1));
            return written (src, waveName (index, v));
        }
        if (what == "pw")
        {
            const auto src = source (osc (F::pulse1));
            if (src.state != Src::State::value)
                return setLater();
            return written (src, textOf (index, src.value * 100.0 / static_cast<double> (bs::map::kPulseWidthMax)));
        }
        if (what == "filter.cutoff")
        {
            if (timeline->cutoffStart() == Start::sweptFromControl)
            {
                // the control is where the table's sweep starts: it still matters (and key follow and velocity move it)
                e.badge = "MOVED BY TABLE";
                e.caption = "the table moves it from here";
                e.spoken = "the table moves it from here while a note plays";
                e.helpId = "ui.table_moved";
                return true;
            }
            const auto src = source (F::cutoff);
            if (src.state != Src::State::value)
                return setLater();
            return written (src, textOfNormalised (index, src.value / static_cast<double> (bs::map::kCutoffMax)));
        }
        if (what == "filter.resonance" || what == "chip.volume")
        {
            const auto src = source (what == "filter.resonance" ? F::resonance : F::volume);
            if (src.state != Src::State::value)
                return setLater();
            return written (src, textOf (index, static_cast<int> (src.value)));
        }
        if (what == "filter.mode")
        {
            const auto src = source (F::mode);
            if (src.state != Src::State::value)
                return setLater();
            const int v = static_cast<int> (src.value);
            int k = 0;
            for (int i = 0; i < 8; ++i)
                if (vs::bside::engine::hostmap_detail::kModeBits[static_cast<std::size_t> (i)] == v)
                    k = i;
            return written (src, textOf (index, k));
        }
        if (what == "filter" && isOsc)
        {
            const auto src = source (F::routing);
            if (src.state != Src::State::value)
                return setLater();
            // in the routing switch's own words (its segments), not the parameter's On / Off
            return written (src, ((static_cast<int> (src.value) >> n) & 1) != 0 ? juce::String ("Filter") : juce::String ("Direct"));
        }
        return setLater();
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
