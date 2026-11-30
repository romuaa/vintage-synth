#pragma once

// The Table page of one part (docs/architecture.md 9.9.3.3): step speed, the offsets and the note start, what the table plays
// and the table text; 8 primary controls per part, and `chip.clock` (shared by both parts, placed on both pages).
//
// Left column: the Step speed panel first (F17: the page's first control in reading order), with the sentence of 9.9.8 under the
// switch (real figures: the steps per second of the chosen mode at the tempo the part uses), then "Shape the table" (the live
// offsets, the sweep depth and how each note starts, with the policy's sentence). Right column: "What the table plays" (the
// timeline, 9.9.4.4) and "Table text" (the text editor: step E6 builds TableTextEditor and places it in `textPanel`; this
// page keeps that panel as one bounded member, `textPanel` holding `text`, laid out in resized()).
//
// Derived state (message thread, on the mirror's tick): the page is an idle client of the mirror and recomputes the compiled
// table, its TableMarks, the timeline run and the sentence only when an input changed: the table generation, the part's
// parameters or chip.clock, the tempo or whether the host plays. While the page is hidden the work waits until it is shown.

#include "bside/program/Program.h"
#include "bside/program/TableMarks.h"
#include "bside/ui/PageSupport.h"
#include "bside/ui/TableTextEditor.h"
#include "bside/ui/TableTimelineView.h"
#include "bside/ui/models/StepSpeedText.h"
#include "bside/ui/models/TableTimelineModel.h"
#include "common/ui/PreparedText.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"

#include <cstdint>
#include <memory>

namespace bs::ui
{
/** A line of text on a page (a sentence under a control): display only, role static text with the text as its name. */
class SentenceView final : public juce::Component
{
public:
    SentenceView (const vs::ui::Theme& theme, const juce::String& id, int maxLines);
    void setText (const juce::String& t);
    const juce::String& getText() const noexcept { return text; }
    void paint (juce::Graphics&) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::Font font;
    int lines;
    juce::String text;
    vs::ui::PreparedText prepared;
};

class TablePage final : public PageBase, private vs::ui::ParamMirror::IdleClient
{
public:
    TablePage (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~TablePage() override;

    PageServices& getServices() const noexcept { return services; }

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    void visibilityChanged() override;

    // ---- read by the tests (and E8) ----
    /** Recomputes now if an input changed (what the next mirror tick would do while the page is shown). */
    void refreshNow();
    bool hasTable() const noexcept { return tableOk; }
    const vs::bside::program::Program& compiledTable() const noexcept { return *program; }
    const vs::bside::program::TableMarks& tableMarks() const noexcept { return marks; }
    const model::TableTimelineModel& timelineModel() const noexcept { return *timelineRun; }
    const model::TimelineRun& lastRun() const noexcept { return run; }
    const vs::bside::engine::HostInputs& lastHost() const noexcept { return host; }
    const model::StepSpeed& stepSpeed() const noexcept { return speed; }
    /** Display runs made since the page was built (a run happens only when an input changed). */
    int runsMade() const noexcept { return runs; }
    const TableTimelineView& getTimeline() const noexcept { return timeline; }
    /** The table text editor (E6) in the "Table text" panel. */
    TableTextEditor& getTextEditor() noexcept { return text; }
    const SentenceView& getSpeedSentence() const noexcept { return speedSentence; }
    const SentenceView& getRestartSentence() const noexcept { return restartSentence; }
    const vs::ui::SegmentedSwitch& getRate() const noexcept { return rate; }
    const vs::ui::SegmentedSwitch& getClock() const noexcept { return clock; }
    const vs::ui::SegmentedSwitch& getSync() const noexcept { return sync; }
    const vs::ui::SegmentedSwitch& getMult() const noexcept { return mult; }
    const vs::ui::SegmentedSwitch& getRestart() const noexcept { return restart; }
    const vs::ui::Slider& getFreeHz() const noexcept { return freeHz; }
    const vs::ui::Slider& getPwOffset() const noexcept { return pwOffset; }
    const vs::ui::Slider& getCutoffOffset() const noexcept { return cutoffOffset; }
    const vs::ui::Slider& getSweepDepth() const noexcept { return sweepDepth; }

private:
    void updateStates() override;
    void mirrorIdle (double nowMs) override;
    /** True when an input of the derived state changed since the last recompute (reads the inputs; cheap). */
    bool inputsChanged();
    /** The tempo the part's Tempo rate uses (BSideProcessor::hostOrArpTempo's rule): the host's while it plays with a tempo and a
        position (UiFeed::hostPlaying and hostBpm, which the shell writes under that same condition), else arp.tempo from the mirror
        (so the page follows a tempo change while no audio runs). */
    float tempoInUse (bool& hostPlays) const noexcept;
    void recompute();
    /** Compiles the applied table and its TableMarks when its generation moved; true when it did. */
    bool refreshTable();
    void applyDimming();

    PageServices& services;
    vs::ui::PaintFonts fonts;
    PartParamReader reader;
    vs::ui::Panel speedPanel, shapePanel, playsPanel, textPanel;
    vs::ui::SegmentedSwitch rate, clock, sync, mult, restart;
    vs::ui::Slider freeHz, pwOffset, cutoffOffset, sweepDepth;
    SentenceView speedSentence, restartSentence;
    TableTimelineView timeline;
    TableTextEditor text; // step E6: the table text editor, in textPanel
    int rateIndex = -1, clockIndex = -1, restartIndex = -1, arpTempoIndex = -1;

    // inputs seen by the last recompute
    PartParams seenParams {};
    float seenClock = -1.0f;
    std::uint32_t seenGeneration = 0;
    float seenBpm = -1.0f;
    bool seenPlaying = false, everComputed = false, pending = true;

    // derived
    std::unique_ptr<vs::bside::program::Program> program; // the compiled table (empty program: none)
    bool tableOk = false, tableCompiled = false;
    std::uint32_t compiledGeneration = 0;
    vs::bside::program::TableMarks marks;
    std::unique_ptr<model::TableTimelineModel> timelineRun;
    model::TimelineRun run;
    vs::bside::engine::HostInputs host;
    model::StepSpeed speed;
    int runs = 0;
};
} // namespace bs::ui
