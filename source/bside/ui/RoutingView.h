#pragma once

// "What goes through the filter" (docs/architecture.md 9.9.4.5): three oscillator boxes with their `oscN.filter` switches, lines
// into the Filter box or around it to the Volume box, `osc3.mute` below. The four switches are children of this view (they stay
// the primary controls of their parameters; the page lays the view out). A line is grey when its oscillator's wave is Off and
// its lane has no rows. The page tells the view which lanes the compiled table uses (`setLaneHasRows`: no lane by
// default) and whether the table has a `route` (`setTableRoute`).

#include "bside/ui/PageSupport.h"
#include "bside/ui/TableMarkSource.h"
#include "common/ui/PreparedText.h"
#include "common/ui/controls/SegmentedSwitch.h"

#include <array>
#include <memory>

namespace bs::ui
{
class RoutingView final : public juce::Component, private vs::ui::ParamMirror::Listener
{
public:
    RoutingView (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~RoutingView() override;

    int getPart() const noexcept { return partIndex; }
    PageServices& getServices() const noexcept { return svc; }

    /** The primary controls inside the picture: `oscN.filter` (n = 0 ... 2) and `osc3.mute`. */
    vs::ui::SegmentedSwitch& getOscFilter (int n) noexcept { return *oscFilter[static_cast<std::size_t> (n)]; }
    vs::ui::SegmentedSwitch& getOsc3Mute() noexcept { return *osc3Mute; }

    /** Whether oscillator n (0 ... 2) goes through the filter, and whether its line is drawn grey (wave Off, lane without
        rows), from the values shown now (tests). */
    bool throughFilter (int n) const noexcept { return filtered[static_cast<std::size_t> (n)]; }
    bool lineIsGrey (int n) const noexcept { return grey[static_cast<std::size_t> (n)]; }
    /** How many hops the drawing has (a direct line crossing a filtered one is drawn over it with a small arch). */
    int crossingsDrawn() const noexcept { return hops; }
    /** The compiled table's lane n has rows (the lane drives the oscillator even while its wave is Off). */
    void setLaneHasRows (int n, bool hasRows);
    /** The compiled table's filter lane writes the routing (`route`): the filter can be fed by the table while a note plays. */
    void setTableRoute (bool hasRoute);
    bool tableRoutes() const noexcept { return tableRoute; }
    /** The line of the table's `route` mark (9.9.7): the badge and the routing the table writes, on the note's row (it replaces the
        note while the table routes). The page sets it. */
    MarkLine& getMarkLine() noexcept { return *markLine; }
    /** The accessibility text of the picture: which oscillators are filtered and the filter's passes. */
    juce::String summary() const { return getDescription(); }

    void resized() override;
    void paint (juce::Graphics&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void mirrorChanged (int index, bool valueChanged) override;
    void refreshState();
    void layoutText();
    void buildLines();
    float rowCentre (int n) const noexcept;

    vs::ui::UiContext& ctx;
    int partIndex;
    PageServices& svc;
    std::array<std::unique_ptr<vs::ui::SegmentedSwitch>, 3> oscFilter;
    std::unique_ptr<vs::ui::SegmentedSwitch> osc3Mute;
    std::unique_ptr<MarkLine> markLine;
    std::array<int, 3> waveIndex {}, filterIndex {};
    int modeIndex = -1, muteIndex = -1;
    bool muted = false;
    std::array<bool, 3> filtered {}, grey {}, laneRows {};
    std::array<juce::String, 3> waveText;
    juce::String modeText;
    bool anyFiltered = false, tableRoute = false;
    int hops = 0;

    juce::String oscNames[3] { "Osc 1", "Osc 2", "Osc 3" };
    const juce::String filterWord { "Filter" }, volumeWord { "Volume" }, toOut { "to out" },
        directNote { "Direct oscillators skip the filter and go straight to the volume." },
        routeNote { "The table's route command can change this while a note plays. Direct skips the filter." },
        silentNote { "Silent makes oscillator 3 a hidden source for sync and ring." };
    std::array<vs::ui::PreparedText, 3> nameText, waveLabel;
    vs::ui::PreparedText filterLabel, modeLabel, volumeLabel, toOutLabel, directLabel, silentLabel;
    std::array<juce::Path, 3> lineFill;   // each oscillator's line, stroked (dashed when direct)
    juce::Path mainFill;                  // filter -> volume
};
} // namespace bs::ui
