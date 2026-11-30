#include "bside/ui/TablePage.h"

namespace bs::ui
{
// Names, not `using namespace vs::ui`: that would make vs::ui::model visible next to bs::ui::model (9.9.1).
using vs::ui::colour;
using vs::ui::drawFittedText;
using vs::ui::PaintFonts;
using vs::ui::Panel;
using vs::ui::Placement;
using vs::ui::SegmentedSwitch;
using vs::ui::Slider;
using vs::ui::Tok;
using vs::ui::Toggle;
using vs::ui::UiContext;
using vs::ui::partPrefix;
using namespace vs::ui::metrics;

TablePage::TablePage (UiContext& c, int p, PageServices& s)
    : PageBase (c, p),
      services (s),
      fonts (c.theme),
      speedPanel (c.theme, "Step speed", p),
      shapePanel (c.theme, "Shape the table", p),
      playsPanel (c.theme, "What the table plays", p),
      textPanel (c.theme, "Table text", p),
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
      timeline (c, p, s),
      text (c, p, s)
{
    setTitle (juce::String ("Table, ") + (p == 0 ? "Lower" : "Upper") + " part");
    setComponentID (juce::String ("table.") + (p == 0 ? "lower" : "upper"));
    rate.setLargeStyle (22.0f, 40);

    for (auto* panel : { &speedPanel, &shapePanel, &playsPanel, &textPanel })
        addAndMakeVisible (*panel);
    for (auto* child : std::initializer_list<juce::Component*> { &rate, &clock, &sync, &freeHz, &mult })
        speedPanel.addAndMakeVisible (*child);
    for (auto* child : std::initializer_list<juce::Component*> { &pwOffset, &cutoffOffset, &sweepDepth, &restart })
        shapePanel.addAndMakeVisible (*child);
    playsPanel.addAndMakeVisible (timeline);
    textPanel.addAndMakeVisible (text);

    rateIndex = watch (prefixOf (p) + "tick.rate");
    updateStates();
    setSize (kPageWidth, kPageHeight);
}

TablePage::~TablePage() = default;

void TablePage::updateStates()
{
    // 9.9.8 (display only): Steps per beat while Tempo, the free rate while Free. The rules that read the table (tick.* and
    // the sweep depth while the part has no table) are E5's and E8's.
    const int mode = stepOf (rateIndex, 3);
    sync.setInactive (mode != 2);
    freeHz.setInactive (mode != 1);
    repaint();
}

void TablePage::resized()
{
    speedPanel.setBounds (12, 12, 606, 330);
    shapePanel.setBounds (630, 12, 606, 330);
    playsPanel.setBounds (12, 354, 1224, 150);
    textPanel.setBounds (12, 516, 1224, 184);

    rate.setBounds (12, 36, 582, kLabelRow + 40);
    clock.setBounds (12, 106, 582, kLabelRow + kSegment);
    sync.setBounds (12, 164, 582, kLabelRow + kSegment);
    freeHz.setBounds (12, 222, 582, 40);
    mult.setBounds (12, 270, 582, kLabelRow + kSegment);

    pwOffset.setBounds (12, 36, 582, 40);
    cutoffOffset.setBounds (12, 84, 582, 40);
    sweepDepth.setBounds (12, 132, 582, 40);
    restart.setBounds (12, 190, 582, kLabelRow + kSegment);

    timeline.setBounds (12, 36, 1200, 102);
    text.setBounds (12, 36, 1200, 136);
}

void TablePage::paintOverChildren (juce::Graphics&) {}
} // namespace bs::ui
