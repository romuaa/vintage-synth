#include "bside/ui/TablePage.h"

#include "bside/engine/HostMapping.h"
#include "bside/engine/Part.h"
#include "bside/program/TableReader.h"

#include <cmath>
#include <cstring>

namespace bs::ui
{
// Names, not `using namespace vs::ui`: that would make vs::ui::model visible next to bs::ui::model (9.9.1).
using vs::ui::colour;
using vs::ui::PaintFonts;
using vs::ui::Panel;
using vs::ui::Placement;
using vs::ui::SegmentedSwitch;
using vs::ui::Slider;
using vs::ui::Tok;
using vs::ui::UiContext;
using namespace vs::ui::metrics;
namespace eng = vs::bside::engine;
namespace prg = vs::bside::program;

static_assert (Part::kClockHz[0] == model::kStepSpeedClockHz[0] && Part::kClockHz[1] == model::kStepSpeedClockHz[1],
               "StepSpeedText's clocks are the part's");

namespace
{
const char* restartSentenceFor (int policy)
{
    switch (policy)
    {
        case 1: return "Precondition: a voice that is reused at once can start a little late, as on the chip.";
        case 2: return "Authentic: only the table's own steps start the note, as on the chip; notes can differ a little.";
        default: return "Clean: every note starts at once, the same way each time.";
    }
}

eng::RestartPolicy policyOf (int choice) noexcept
{
    // as Part::policy
    switch (choice)
    {
        case 1: return eng::RestartPolicy::precondition;
        case 2: return eng::RestartPolicy::authentic;
        default: return eng::RestartPolicy::clean;
    }
}
} // namespace

// ---- SentenceView --------------------------------------------------------------------------------------------------------

SentenceView::SentenceView (const vs::ui::Theme& theme, const juce::String& id, int maxLines)
    : font (theme.font (kText)), lines (maxLines)
{
    setComponentID (id);
    setInterceptsMouseClicks (false, false);
}

void SentenceView::setText (const juce::String& t)
{
    if (t == text && prepared.isPrepared())
        return;
    text = t;
    setTitle (t);
    resized();
    repaint();
}

void SentenceView::resized() { prepared.set (text, font, getLocalBounds().toFloat(), juce::Justification::topLeft, lines); }

void SentenceView::paint (juce::Graphics& g)
{
    g.setColour (colour (Tok::TextSecondary));
    prepared.draw (g);
}

std::unique_ptr<juce::AccessibilityHandler> SentenceView::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
}

// ---- TablePage -----------------------------------------------------------------------------------------------------------

TablePage::TablePage (UiContext& c, int p, PageServices& s)
    : PageBase (c, p),
      services (s),
      fonts (c.theme),
      reader (c.mirror, p),
      speedPanel (c.theme, "Step speed: how fast the table runs", p),
      shapePanel (c.theme, "Shape the table (live, automatable)", p),
      playsPanel (c.theme, "What the table plays (a held note, then the key released)", p),
      textPanel (c.theme, juce::String ("Table text (") + (p == 0 ? "Lower" : "Upper") + " part)", p),
      rate (c, prefixOf (p) + "tick.rate", "Step speed", p, { "Fixed rate", "Free rate", "Follow tempo" }),
      clock (c, "chip.clock", "Fixed rate (chip clock, both parts)", -1, { "50 per second", "60 per second" },
             p == 0 ? Placement::Primary : Placement::Secondary), // one parameter, a switch on each part's page: Lower's is its primary
      sync (c, prefixOf (p) + "tick.sync", "Steps per beat", p, { "6", "12", "24", "48" }),
      mult (c, prefixOf (p) + "tick.mult", "Speed multiplier (all three modes)", p, { "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8" }),
      restart (c, prefixOf (p) + "restart.policy", "How each note starts", p),
      freeHz (c, prefixOf (p) + "tick.free_hz", "Free rate (steps per second)", p),
      pwOffset (c, prefixOf (p) + "macro.pw_offset", "Pulse width offset", p, Slider::Style::Horizontal, true),
      cutoffOffset (c, prefixOf (p) + "macro.cutoff_offset", "Cutoff offset", p, Slider::Style::Horizontal, true),
      sweepDepth (c, prefixOf (p) + "macro.sweep_depth", "Sweep depth", p),
      speedSentence (c.theme, prefixOf (p) + "table.speed_sentence", 4),
      restartSentence (c.theme, prefixOf (p) + "table.restart_sentence", 2),
      timeline (c, p, s),
      text (c, p, s),
      program (std::make_unique<prg::Program> (prg::emptyProgram())),
      timelineRun (std::make_unique<model::TableTimelineModel>())
{
    setTitle (juce::String ("Table, ") + (p == 0 ? "Lower" : "Upper") + " part");
    setComponentID (juce::String ("table.") + (p == 0 ? "lower" : "upper"));
    rate.setLargeStyle (19.0f, 36); // smaller than kTextLarge: "Follow tempo" keeps clear margins in its segment at every size

    for (auto* panel : { &speedPanel, &shapePanel, &playsPanel, &textPanel })
        addAndMakeVisible (*panel);
    // reading order (F17): the step speed first, its sentence, then the rates it explains
    for (auto* child : std::initializer_list<juce::Component*> { &rate, &speedSentence, &clock, &sync, &freeHz, &mult })
        speedPanel.addAndMakeVisible (*child);
    for (auto* child : std::initializer_list<juce::Component*> { &pwOffset, &cutoffOffset, &sweepDepth, &restart, &restartSentence })
        shapePanel.addAndMakeVisible (*child);
    playsPanel.addAndMakeVisible (timeline);
    textPanel.addAndMakeVisible (text);

    rateIndex = watch (prefixOf (p) + "tick.rate");
    restartIndex = watch (prefixOf (p) + "restart.policy");
    clockIndex = ctx.mirror.indexOf ("chip.clock");
    arpTempoIndex = ctx.mirror.indexOf ("arp.tempo");
    ctx.mirror.addIdleClient (this);
    updateStates();
    setSize (kPageWidth, kPageHeight);
}

TablePage::~TablePage() { ctx.mirror.removeIdleClient (this); }

void TablePage::updateStates()
{
    // what the mirror alone decides, at once (9.9.8): the dimming by mode and the note-start sentence; the rest follows on the
    // idle pass (it needs the table)
    restartSentence.setText (restartSentenceFor (stepOf (restartIndex, 3)));
    applyDimming();
}

void TablePage::applyDimming()
{
    // 9.9.8: tick.sync unless Follow tempo, tick.free_hz unless Free rate, every tick.* while the part has no table; chip.clock
    // never (both parts' fixed rate and the chip's own speed); tick.mult not by mode. 9.9.3.3: the sweep depth while there is no
    // table or the table has no sweep or ping-pong (TableMarks). The offsets and the note start stay active.
    const int mode = stepOf (rateIndex, 3);
    const bool none = ! tableOk;
    rate.setInactive (none);
    sync.setInactive (none || mode != 2);
    freeHz.setInactive (none || mode != 1);
    mult.setInactive (none);
    clock.setInactive (false);
    sweepDepth.setInactive (none || ! prg::hasSweep (marks));
    repaint();
}

float TablePage::tempoInUse (bool& hostPlays) const noexcept
{
    hostPlays = services.feed.hostPlaying.load (std::memory_order_relaxed);
    if (hostPlays || arpTempoIndex < 0)
        return services.feed.hostBpm.load (std::memory_order_relaxed);
    return ctx.mirror.parameter (arpTempoIndex).convertFrom0to1 (ctx.mirror.value (arpTempoIndex));
}

bool TablePage::inputsChanged()
{
    const PartParams params = reader.read();
    const float clockValue = clockIndex >= 0 ? ctx.mirror.value (clockIndex) : 0.0f;
    const std::uint32_t gen = services.presets.tableGeneration (part);
    bool playing = false;
    const float bpm = tempoInUse (playing);
    const bool changed = ! everComputed || std::memcmp (&params, &seenParams, sizeof (PartParams)) != 0
                         || std::memcmp (&clockValue, &seenClock, sizeof (float)) != 0 || gen != seenGeneration
                         || std::memcmp (&bpm, &seenBpm, sizeof (float)) != 0 || playing != seenPlaying;
    return changed;
}

void TablePage::mirrorIdle (double)
{
    if (! isVisible())
    {
        // hidden: the dimming that reads the table follows at once (a new table is compiled only when its generation moved);
        // the timeline and the sentence wait until the page is shown
        if (refreshTable())
            applyDimming();
        pending = pending || inputsChanged();
        return;
    }
    if (pending || inputsChanged())
        recompute();
}

void TablePage::visibilityChanged()
{
    if (isVisible() && (pending || inputsChanged()))
        recompute();
}

void TablePage::refreshNow()
{
    if (pending || inputsChanged())
        recompute();
}

bool TablePage::refreshTable()
{
    // the applied table, compiled (9.9 terms: readTable of its lines joined with LF; none for an empty table), only when its
    // generation moved
    const std::uint32_t genNow = services.presets.tableGeneration (part);
    if (tableCompiled && genNow == compiledGeneration)
        return false;
    std::uint32_t gen = 0;
    const auto lines = services.presets.currentTable (part, gen);
    std::string joined;
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (i > 0)
            joined += '\n';
        joined += lines[i];
    }
    tableOk = false;
    *program = prg::emptyProgram();
    if (! lines.empty())
    {
        const auto result = std::make_unique<prg::ReadResult> (prg::readTable (joined));
        if (result->ok)
        {
            *program = result->program;
            tableOk = true;
        }
    }
    marks = tableOk ? prg::tableMarks (*program) : prg::TableMarks {};
    compiledGeneration = gen;
    tableCompiled = true;
    return true;
}

void TablePage::recompute()
{
    pending = false;
    const PartParams params = reader.read();
    const float clockValue = clockIndex >= 0 ? ctx.mirror.value (clockIndex) : 0.0f;
    bool playing = false;
    const float bpm = tempoInUse (playing);

    refreshTable();

    // the step speed with the tempo the part uses (the host's while it plays, else arp.tempo: UiFeed::hostBpm, 9.9.4.4)
    const int clockChoice = vs::ui::model::stepIndex (clockValue, 2);
    speed.rate = params.tickRate;
    speed.freeHz = static_cast<double> (params.tickFreeHz);
    speed.mult = params.tickMult;
    speed.sync = params.tickSync;
    speed.clockChoice = clockChoice;
    speed.bpm = static_cast<double> (bpm);
    speed.hostPlaying = playing;
    speed.hasTable = tableOk;
    speedSentence.setText (model::stepSpeedSentence (speed));

    // the display run (9.9.4.4): the engine's own code, at rest, idle first, the window rule
    TableTimelineView::Picture picture;
    picture.hasTable = tableOk;
    picture.bpm = static_cast<double> (bpm);
    picture.followTempo = params.tickRate == 2;
    picture.tempoNote = juce::String ("beats: ") + juce::String (static_cast<double> (bpm), std::fabs (bpm - std::round (bpm)) >= 0.05f ? 1 : 0) + " bpm"
                        + (playing ? " (host)" : " (Tempo when stopped)") + (params.tickRate == 2 ? ", steps start with the note" : "");
    picture.chipModel = params.chipModel;
    picture.variation = static_cast<double> (params.chipVariation) / 100.0;
    if (tableOk)
    {
        const auto figures = model::stepSpeedFigures (speed);
        const auto window = model::timelineWindow (figures.periodCycles, Part::kClockHz[static_cast<std::size_t> (clockChoice)]);
        host = eng::hostInputsAtRest (params, 60, 1.0);
        run.period = figures.periodCycles;
        run.noteOffTick = window.noteOffTick;
        run.policy = policyOf (params.restartPolicy);
        run.clockHz = Part::kClockHz[static_cast<std::size_t> (clockChoice)];
        run.authentic = params.chipResolution == 1;
        run.idleFirst = true;
        run.ticks = window.ticks;
        timelineRun->run (*program, host, run);
        ++runs;
        picture.model = timelineRun.get();
        for (int lane = 0; lane < prg::kNumLanes; ++lane)
            picture.laneUsed[static_cast<std::size_t> (lane)] = program->lanes[lane].numRows > 0;
    }
    timeline.setPicture (picture);

    seenGeneration = compiledGeneration;
    seenParams = params;
    seenClock = clockValue;
    seenBpm = bpm;
    seenPlaying = playing;
    everComputed = true;
    applyDimming();
}

void TablePage::resized()
{
    // left column: step speed, then shape; right column: what the table plays, then the table text (E6)
    speedPanel.setBounds (12, 12, 400, 380);
    shapePanel.setBounds (12, 404, 400, 296);
    playsPanel.setBounds (424, 12, 812, 324);
    textPanel.setBounds (424, 348, 812, 352);

    rate.setBounds (12, 36, 376, kLabelRow + 36);
    speedSentence.setBounds (12, 94, 376, 66); // four lines: Follow tempo says that each note starts its own steps
    clock.setBounds (12, 166, 376, kLabelRow + kSegment);
    sync.setBounds (12, 218, 376, kLabelRow + kSegment);
    freeHz.setBounds (12, 270, 376, 40);
    mult.setBounds (12, 320, 376, kLabelRow + kSegment);

    pwOffset.setBounds (12, 36, 376, 40);
    cutoffOffset.setBounds (12, 84, 376, 40);
    sweepDepth.setBounds (12, 132, 376, 40);
    restart.setBounds (12, 186, 376, kLabelRow + kSegment);
    restartSentence.setBounds (12, 238, 376, 40);

    timeline.setBounds (12, 36, 788, 276);
    text.setBounds (12, 36, 788, 304);
}

void TablePage::paintOverChildren (juce::Graphics&) {}
} // namespace bs::ui
