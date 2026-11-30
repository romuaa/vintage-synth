#pragma once

// The Table page of one part (docs/architecture.md 9.9.3.3): step speed, the offsets and the note start, what the table plays
// and the table text; 8 primary controls per part, and `chip.clock` (shared by both parts, placed on both pages).
// E1c: every control is real (bound, help, caption, accessibility) on a plain layout; the timeline and the text editor
// are placeholders. E5 draws the timeline and the step speed sentence and applies the inactive rules that read the
// table; E6 builds the text editor in the panel at the bottom (and edits this file to place it).

#include "bside/ui/PageSupport.h"
#include "bside/ui/TableTextEditor.h"
#include "bside/ui/TableTimelineView.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"

namespace bs::ui
{
class TablePage final : public PageBase
{
public:
    TablePage (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~TablePage() override;

    PageServices& getServices() const noexcept { return services; }

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    void updateStates() override;

    PageServices& services;
    vs::ui::PaintFonts fonts;
    vs::ui::Panel speedPanel, shapePanel, playsPanel, textPanel;
    vs::ui::SegmentedSwitch rate, clock, sync, mult, restart;
    vs::ui::Slider freeHz, pwOffset, cutoffOffset, sweepDepth;
    TableTimelineView timeline;
    TableTextEditor text;
    int rateIndex = -1;
};
} // namespace bs::ui
