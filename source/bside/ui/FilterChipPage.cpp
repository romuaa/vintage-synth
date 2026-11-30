#include "bside/ui/FilterChipPage.h"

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

FilterChipPage::FilterChipPage (UiContext& c, int p, PageServices& s)
    : PageBase (c, p),
      services (s),
      fonts (c.theme),
      filterPanel (c.theme, "Filter", p),
      routingPanel (c.theme, "What goes through the filter", p),
      chipPanel (c.theme, "Chip", p),
      curve (c.theme, "Filter curve: step E4", "Filter response picture"),
      passes (c, prefixOf (p) + "filter.mode", "Passes", p),
      topology (c, prefixOf (p) + "filter.topology", "Filter for", p, { "Per note", "Shared" }),
      chipModel (c, prefixOf (p) + "chip.model", "Model", p),
      volumeClick (c, prefixOf (p) + "chip.volume_dc", "Volume click", p),
      resolution (c, prefixOf (p) + "chip.resolution", "Resolution", p),
      osc3Mute (c, prefixOf (p) + "osc3.mute", "Osc 3 when direct", p, { "Heard", "Silent" }),
      oscFilter { SegmentedSwitch (c, prefixOf (p) + "osc1.filter", {}, p, { "Direct", "Filter" }),
                  SegmentedSwitch (c, prefixOf (p) + "osc2.filter", {}, p, { "Direct", "Filter" }),
                  SegmentedSwitch (c, prefixOf (p) + "osc3.filter", {}, p, { "Direct", "Filter" }) },
      cutoff (c, prefixOf (p) + "filter.cutoff", "Cutoff", p),
      resonance (c, prefixOf (p) + "filter.resonance", "Resonance", p),
      keyFollow (c, prefixOf (p) + "filter.key_follow", "Key follow", p),
      softer (c, prefixOf (p) + "vel.cutoff", "Playing softer closes the filter by", p),
      variation (c, prefixOf (p) + "chip.variation", "Chip variation (Model A only)", p),
      volume (c, prefixOf (p) + "chip.volume", "Chip volume", p)
{
    setTitle (juce::String ("Filter + Chip, ") + (p == 0 ? "Lower" : "Upper") + " part");
    setComponentID (juce::String ("filter.") + (p == 0 ? "lower" : "upper"));
    routing = std::make_unique<RoutingView> (c, p, s);

    for (auto* panel : { &filterPanel, &routingPanel, &chipPanel })
        addAndMakeVisible (*panel);
    for (auto* child : std::initializer_list<juce::Component*> { &passes, &curve, &cutoff, &resonance, &keyFollow, &softer, &topology })
        filterPanel.addAndMakeVisible (*child);
    routingPanel.addAndMakeVisible (*routing);
    for (auto& sw : oscFilter)
        routingPanel.addAndMakeVisible (sw);
    routingPanel.addAndMakeVisible (osc3Mute);
    for (auto* child : std::initializer_list<juce::Component*> { &chipModel, &variation, &volume, &volumeClick, &resolution })
        chipPanel.addAndMakeVisible (*child);

    for (int n = 0; n < 3; ++n)
        oscFilter[n].setTitle (partPrefix (p) + oscNames[n] + " goes through the filter");

    modelIndex = watch (prefixOf (p) + "chip.model");
    // 9.9.3.2: the cutoff's text is the cutoff in Hz of the part's chip model and variation (9.9.5), so it is refreshed when
    // either changes.
    cutoff.addTextDependency (modelIndex);
    cutoff.addTextDependency (ctx.mirror.indexOf (prefixOf (p) + "chip.variation"));
    osc3FilterIndex = watch (prefixOf (p) + "osc3.filter");
    updateStates();
    setSize (kPageWidth, kPageHeight);
}

FilterChipPage::~FilterChipPage() = default;

void FilterChipPage::updateStates()
{
    // 9.9.3.2 (display only): the variation acts on Model A only; Osc 3 when direct matters while Osc 3 is direct. The
    // rules that read the compiled table (no oscillator through the filter and no `route`) are E8's.
    variation.setInactive (stepOf (modelIndex, 2) != 0);
    osc3Mute.setInactive (stepOf (osc3FilterIndex, 2) == 1);
    repaint();
}

void FilterChipPage::resized()
{
    filterPanel.setBounds (12, 12, 606, 688);
    routingPanel.setBounds (630, 12, 606, 300);
    chipPanel.setBounds (630, 324, 606, 376);

    passes.setBounds (12, 36, 582, kLabelRow + kSegment);
    curve.setBounds (12, 96, 582, 270);
    cutoff.setBounds (12, 400, 282, 40);
    resonance.setBounds (312, 400, 282, 40);
    keyFollow.setBounds (12, 450, 282, 40);
    softer.setBounds (312, 450, 282, 40);
    topology.setBounds (12, 540, 282, kLabelRow + kSegment);

    routing->setBounds (12, 36, 582, 150);
    for (int n = 0; n < 3; ++n)
        oscFilter[n].setBounds (150, 40 + n * 46, 240, kSegment);
    osc3Mute.setBounds (12, 230, 260, kLabelRow + kSegment);

    chipModel.setBounds (12, 36, 582, kLabelRow + kSegment);
    variation.setBounds (12, 138, 582, 40);
    volume.setBounds (12, 186, 582, 40);
    volumeClick.setBounds (12, 236, 282, kLabelRow + kSegment);
    resolution.setBounds (312, 236, 282, kLabelRow + kSegment);
}

void FilterChipPage::paintOverChildren (juce::Graphics& g)
{
    g.setColour (colour (Tok::TextSecondary));
    g.setFont (fonts.small);
    const auto filter = filterPanel.getBounds().toFloat(), routingBounds = routingPanel.getBounds().toFloat(), chipBounds = chipPanel.getBounds().toFloat();
    drawFittedText (g, dragHint, juce::Rectangle<float> (filter.getX() + 12.0f, filter.getY() + 372.0f, 582.0f, 16.0f), juce::Justification::centredLeft);
    drawFittedText (g, fadeNote, juce::Rectangle<float> (chipBounds.getX() + 12.0f, chipBounds.getY() + 300.0f, 582.0f, 16.0f), juce::Justification::centredLeft);
    drawFittedText (g, directNote, juce::Rectangle<float> (routingBounds.getX() + 12.0f, routingBounds.getY() + 196.0f, 582.0f, 16.0f),
                    juce::Justification::centredLeft);
    drawFittedText (g, stepOf (modelIndex, 2) == 0 ? modelA : modelB, juce::Rectangle<float> (chipBounds.getX() + 12.0f, chipBounds.getY() + 92.0f, 582.0f, 32.0f),
                    juce::Justification::centredLeft);
    g.setFont (fonts.textBold);
    for (int n = 0; n < 3; ++n)
        drawFittedText (g, oscNames[n], juce::Rectangle<float> (routingBounds.getX() + 24.0f, routingBounds.getY() + 40.0f + static_cast<float> (n * 46), 110.0f, 28.0f),
                        juce::Justification::centredLeft);
}
} // namespace bs::ui
