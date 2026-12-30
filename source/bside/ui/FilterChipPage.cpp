#include "bside/ui/FilterChipPage.h"

#include "bside/params/PartMappings.h"
#include "common/ui/ClickFocus.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bs::ui
{
// Names, not `using namespace vs::ui`: that would make vs::ui::model visible next to bs::ui::model (9.9.1).
using vs::ui::colour;
using vs::ui::drawFittedText;
using vs::ui::GraphHandle;
using vs::ui::PaintFonts;
using vs::ui::Panel;
using vs::ui::ResponseCurveView;
using vs::ui::SegmentedSwitch;
using vs::ui::Slider;
using vs::ui::Tok;
using vs::ui::UiContext;
using namespace vs::ui::metrics;

namespace
{
/** The value text of the cutoff is "2.41 kHz (1100)" (9.9.5): its slot is wider than a slider's default (84 px). */
constexpr float kCutoffValueSlot = 128.0f;

// The filter panel from the top (panel coordinates). kLine: a line for a mark's caption or a note.
constexpr int kLine = 14, kTogglesY = 36, kModeLineY = 66, kCurveY = 84, kCurveH = 266, kDragHintY = 352, kCurveLineY = 368, kCutoffY = 388,
              kModelANoteY = 445, kKeyFollowY = 462, kSofterY = 520, kTopologyY = 580, kTopologyNoteY = 630, kMovesNoteY = 650;

bool sameFloat (float a, float b) noexcept
{
    return ! (a < b) && ! (a > b);
}

/** One line of small grey text that is also static text for a screen reader (shown only while it applies). */
class NoteLine final : public juce::Component
{
public:
    NoteLine (const vs::ui::Theme& theme, const juce::String& textIn) : font (theme.font (kTextSmall)), text (textIn)
    {
        setInterceptsMouseClicks (false, false);
        setTitle (text);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (vs::ui::colour (Tok::TextSecondary));
        g.setFont (font);
        g.drawText (text, getLocalBounds().toFloat(), juce::Justification::centredLeft, true);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    juce::Font font;
    juce::String text;
};
} // namespace

FilterChipPage::FilterChipPage (UiContext& c, int p, PageServices& s)
    : PageBase (c, p),
      services (s),
      fonts (c.theme),
      reader (c.mirror, p),
      filterPanel (c.theme, "Filter", p),
      routingPanel (c.theme, "What goes through the filter", p),
      chipPanel (c.theme, "Chip", p),
      toggles (c, p),
      curveView (c.theme),
      topology (c, prefixOf (p) + "filter.topology", "Filter for", p, { "Per note", "Shared" }),
      chipModel (c, prefixOf (p) + "chip.model", "Model", p),
      volumeClick (c, prefixOf (p) + "chip.volume_dc", "Volume click", p),
      resolution (c, prefixOf (p) + "chip.resolution", "Resolution", p),
      cutoff (c, prefixOf (p) + "filter.cutoff", "Cutoff", p),
      resonance (c, prefixOf (p) + "filter.resonance", "Resonance", p),
      keyFollow (c, prefixOf (p) + "filter.key_follow", "Key follow", p),
      softer (c, prefixOf (p) + "vel.cutoff", "Playing softer closes the filter by", p),
      variation (c, prefixOf (p) + "chip.variation", "Chip variation (Model A only)", p),
      volume (c, prefixOf (p) + "chip.volume", "Chip volume", p),
      modeLine (c, p, prefixOf (p) + "filter.mode.mark"),
      curveLine (c, p, prefixOf (p) + "filter.curve.mark"),
      cutoffLine (c, p, prefixOf (p) + "filter.cutoff.mark"),
      resonanceLine (c, p, prefixOf (p) + "filter.resonance.mark"),
      keyFollowLine (c, p, prefixOf (p) + "filter.key_follow.mark"),
      softerLine (c, p, prefixOf (p) + "vel.cutoff.mark"),
      volumeLine (c, p, prefixOf (p) + "chip.volume.mark")
{
    setTitle (juce::String ("Filter + Chip, ") + (p == 0 ? "Lower" : "Upper") + " part");
    setComponentID (juce::String ("filter.") + (p == 0 ? "lower" : "upper"));
    routing = std::make_unique<RoutingView> (c, p, s);
    vs::ui::setHelp (*routing, "ui.routing", "What goes through the filter", c.help);

    for (auto* panel : { &filterPanel, &routingPanel, &chipPanel })
        addAndMakeVisible (*panel);
    for (auto* child : std::initializer_list<juce::Component*> { &toggles, &curveView, &cutoff, &resonance, &keyFollow, &softer, &topology })
        filterPanel.addAndMakeVisible (*child);
    routingPanel.addAndMakeVisible (*routing);
    modelANote = std::make_unique<NoteLine> (c.theme, "On Model A a higher number can give a lower Hz.");
    filterPanel.addChildComponent (*modelANote); // shown on Model A only
    for (auto* line : { &modeLine, &curveLine, &cutoffLine, &resonanceLine, &keyFollowLine, &softerLine })
        filterPanel.addChildComponent (*line); // shown while it has a caption
    chipPanel.addChildComponent (volumeLine);
    for (auto* child : std::initializer_list<juce::Component*> { &chipModel, &variation, &volume, &volumeClick, &resolution })
        chipPanel.addAndMakeVisible (*child);

    cutoff.setValueSlotWidth (kCutoffValueSlot);
    curveView.setAccent (vs::ui::accentFor (p));
    curveView.setTitle (vs::ui::partPrefix (p) + "Filter response");
    vs::ui::setHelp (curveView, "ui.filter_curve", "Filter curve", c.help);

    modeIndex = watch (prefixOf (p) + "filter.mode");
    modelIndex = watch (prefixOf (p) + "chip.model");
    osc1FilterIndex = watch (prefixOf (p) + "osc1.filter");
    osc2FilterIndex = watch (prefixOf (p) + "osc2.filter");
    osc3FilterIndex = watch (prefixOf (p) + "osc3.filter");
    topologyIndex = watch (prefixOf (p) + "filter.topology");
    cutoffIndex = ctx.mirror.indexOf (prefixOf (p) + "filter.cutoff");
    resonanceIndex = ctx.mirror.indexOf (prefixOf (p) + "filter.resonance");
    // 9.9.3.2: the cutoff's text is the cutoff in Hz of the part's chip model and variation (9.9.5), so it is refreshed when
    // either changes.
    cutoff.addTextDependency (modelIndex);
    cutoff.addTextDependency (ctx.mirror.indexOf (prefixOf (p) + "chip.variation"));

    // The picture's inputs: everything ChipFilterResponse::effectiveCutoff, operatingPoint and update read (the routing, waves
    // and sustain levels set Model A's operating point). It is recomputed once at the end of a tick in which one of them
    // changed what the picture uses, nothing else.
    for (const char* suffix : { "filter.cutoff", "filter.resonance", "filter.mode", "chip.model", "chip.variation", "macro.cutoff_offset", "chip.resolution",
                                "osc1.filter", "osc2.filter", "osc3.filter", "osc1.wave", "osc2.wave", "osc3.wave", "osc1.sustain", "osc2.sustain", "osc3.sustain" })
    {
        const int index = ctx.mirror.indexOf (prefixOf (p) + suffix);
        curveInputs.push_back (index);
        ctx.mirror.subscribe (index, this);
    }

    // The cutoff handle (9.9.3.2, secondary bindings of `filter.cutoff` and `filter.resonance`): x = the lowest register that
    // reaches the frequency under the pointer, y = resonance, 200 px = the full range.
    handle = &curveView.addHandle (std::make_unique<GraphHandle> (
        c, "Filter cutoff", p, prefixOf (p) + "filter.cutoff", [this] (float px) { return cutoffValueAtPx (px); }, prefixOf (p) + "filter.resonance", 200.0f,
        [this] { return handlePositionFor (paramsNow (false)); }));
    handle->setDescription (handle->getDescription() + " Left and Right move the cutoff by 1 % of its range, Up and Down move the resonance (Shift: finer)."
                                                      " The Resonance slider sets it step by step.");
    handle->onChange = [this] {
        // The dragging handle redraws from the values it just wrote; everything else follows at the next tick.
        recomputeCurve (true);
    };
    curveView.setCurves ([this] (double hz) { return response.mainDb (hz); }, [this] (double hz) { return response.otherDb (hz); });

    ctx.mirror.addIdleClient (this);
    TableMarkSource::collect (*this, markTargets);
    readTable();
    updateStates();
    setSize (kPageWidth, kPageHeight);
    preparedRate = static_cast<double> (services.feed.internalRate.load (std::memory_order_relaxed));
    response.prepare (preparedRate);
    recomputeCurve (false);
}

FilterChipPage::~FilterChipPage()
{
    ctx.mirror.removeIdleClient (this);
    curveView.cancelInteraction();
}

void FilterChipPage::cancelInteraction()
{
    PageBase::cancelInteraction();
    curveView.cancelInteraction();
}

PartParams FilterChipPage::paramsNow (bool live) const
{
    auto params = reader.read();
    if (live)
    {
        // A drag writes the parameters before the mirror's next tick: read them as the parameters hold them (converted as
        // PartParamReader does).
        const auto plain = [this] (int index) { return ctx.mirror.parameter (index).convertFrom0to1 (ctx.mirror.parameter (index).getValue()); };
        params.filterCutoff = vs::map::sanitiseParam (plain (cutoffIndex), 0.0f, 2047.0f, 1024.0f);
        params.filterResonance = vs::map::sanitiseIndex (plain (resonanceIndex), 0, 15, 0);
    }
    return params;
}

float FilterChipPage::cutoffValueAtPx (float px) const
{
    // The pointer is where the dot is drawn (a vertical drag, a click, a fine drag that has not moved it half a pixel): the
    // cutoff is what it is. The "lowest register reaching the frequency" rule below would otherwise pull it to a lower
    // register on Model A, where several registers give one frequency, and open a second, unwanted gesture.
    if (handle != nullptr && std::abs (px - handle->getCentre().x) < 0.5f)
        return ctx.mirror.parameter (cutoffIndex).getValue();
    const auto& axis = curveView.frequencyAxis();
    const double hz = axis.valueAt (axis.clampPx (px));
    const auto params = reader.read();
    const double reg = bs::map::cutoffRegisterForHz (model::ChipFilterResponse::modelOf (params.chipModel), static_cast<double> (bs::map::percentToFraction (params.chipVariation)), hz);
    return vs::ui::model::clamp01 (static_cast<float> (reg / static_cast<double> (bs::map::kCutoffMax)));
}

juce::Point<float> FilterChipPage::handlePositionFor (const PartParams& params) const
{
    const auto& xa = curveView.frequencyAxis();
    const auto& ya = curveView.dbAxis();
    const auto plot = curveView.plotArea();
    const double hz = std::clamp (model::ChipFilterResponse::parameterHz (params), xa.lo, xa.hi);
    const float x = xa.clampPx (xa.positionOf (hz));
    const float y = std::clamp (ya.positionOf (response.mainDb (hz)), plot.getY(), plot.getBottom());
    return { x, y };
}

void FilterChipPage::placeHandle (bool live)
{
    if (handle == nullptr || curveView.plotArea().isEmpty())
        return;
    handle->setCentre (handlePositionFor (paramsNow (live && handle->getModel().isInGesture())));
}

void FilterChipPage::recomputeCurve (bool live)
{
    const auto params = paramsNow (live);
    const double reg = model::ChipFilterResponse::effectiveCutoff (params);
    Inputs now;
    now.model = params.chipModel;
    now.resonance = params.filterResonance;
    now.mode = params.filterMode;
    now.resolution = params.chipResolution;
    now.cutoff = static_cast<float> (reg);
    now.variation = params.chipVariation;
    now.offset = params.macroCutoffOffset;
    now.operatingPoint = model::ChipFilterResponse::operatingPoint (params);
    const bool same = lastInputs.model == now.model && lastInputs.resonance == now.resonance && lastInputs.mode == now.mode
                      && lastInputs.resolution == now.resolution && sameFloat (lastInputs.cutoff, now.cutoff)
                      && sameFloat (lastInputs.variation, now.variation) && sameFloat (lastInputs.offset, now.offset)
                      && ! (lastInputs.operatingPoint < now.operatingPoint) && ! (lastInputs.operatingPoint > now.operatingPoint);
    if (! same)
    {
        lastInputs = now;
        response.update (params, reg);
        curveView.setCurves ([this] (double hz) { return response.mainDb (hz); }, [this] (double hz) { return response.otherDb (hz); });
        curveView.setNote (params.filterMode == 0 ? juce::String ("Nothing passes") : juce::String());
        // what the picture shows now, for a screen reader: the passes, the cutoff in the parameter's own text, the resonance, the model
        const auto modeText = ctx.mirror.parameter (modeIndex).getText (ctx.mirror.parameter (modeIndex).convertTo0to1 (static_cast<float> (params.filterMode)), 0);
        auto& cutoffParam = ctx.mirror.parameter (cutoffIndex);
        // the cutoff the curve is drawn at: the parameter's with the cutoff offset (effectiveCutoff), in the parameter's own text
        const bool offset = std::abs (params.macroCutoffOffset) > 0.0f;
        curveView.setDescription ((params.filterMode == 0 ? juce::String ("Nothing passes") : "Passes " + modeText) + ", cutoff "
                                  + cutoffParam.getText (vs::ui::model::clamp01 (static_cast<float> (reg / static_cast<double> (bs::map::kCutoffMax))), 0)
                                  + (offset ? juce::String (" (with the Cutoff offset)") : juce::String()) + ", resonance " + juce::String (params.filterResonance) + ", "
                                  + (params.chipModel == 0 ? "Model A, variation " + juce::String (juce::roundToInt (params.chipVariation)) + " %" : juce::String ("Model B")));
        const bool a = params.chipModel == 0;
        mainLabel = a ? "Model A, variation " + juce::String (juce::roundToInt (params.chipVariation)) + " %" : juce::String ("Model B");
        otherLabel = (a ? juce::String ("Model B, ") : juce::String ("Model A, variation 50 %, ")) + otherWord;
        repaint (curveView.getBoundsInParent().translated (filterPanel.getX(), filterPanel.getY()));
    }
    placeHandle (live);
}

void FilterChipPage::mirrorChanged (int index, bool valueChanged)
{
    if (valueChanged && std::find (curveInputs.begin(), curveInputs.end(), index) != curveInputs.end())
        curveDirty = true;
    PageBase::mirrorChanged (index, valueChanged);
}

void FilterChipPage::readTable()
{
    // the table's part of the page (one shared source per part and table generation): the marks, the lanes that have rows and
    // whether the filter lane writes the routing (`route`)
    const auto& st = services.marks->update (part);
    marksVersion = st.version;
    marksRead = true;
    tableRoute = st.hasRoute;
    for (int n = 0; n < 3; ++n)
        routing->setLaneHasRows (n, st.laneRows[static_cast<std::size_t> (n)] > 0);
    routing->setTableRoute (st.hasRoute);
    TableMarkSource::apply (st, markTargets);
    showMarks (st);
}

void FilterChipPage::showMarks (const TableMarkSource::PartState& st)
{
    // the mode toggles draw no badge: the line under them has it
    if (const auto* e = TableMarkSource::find (st, toggles.getParamIndex()))
        modeLine.set (e->caption, e->shortCaption, e->badge, e->helpId);
    else
        modeLine.set ({});
    TableMarkSource::showPictureNote (st, { &cutoff, &resonance, &toggles }, curveLine); // the curve draws the controls' values
    TableMarkSource::showCaption (st, cutoff, cutoffLine);
    TableMarkSource::showCaption (st, resonance, resonanceLine);
    TableMarkSource::showCaption (st, keyFollow, keyFollowLine);
    TableMarkSource::showCaption (st, softer, softerLine);
    TableMarkSource::showCaption (st, volume, volumeLine);
    // the curve's dot is a secondary binding of the cutoff and the resonance: the table's while it sets either (not while it only
    // sweeps from the cutoff: the dot is then where the sweep starts)
    const auto* cut = TableMarkSource::find (st, cutoff.getParamIndex());
    const bool owned = (cut != nullptr && cut->badge != "MOVED BY TABLE") || TableMarkSource::find (st, resonance.getParamIndex()) != nullptr;
    if (handle != nullptr)
        TableMarkSource::markHandle (*handle, part, owned);
    TableMarkSource::showGroup (st, { { &routing->getOscFilter (0), "Osc 1" }, { &routing->getOscFilter (1), "Osc 2" }, { &routing->getOscFilter (2), "Osc 3" } },
                                false, routing->getMarkLine());
}

void FilterChipPage::mirrorIdle (double)
{
    if (! marksRead || services.marks->update (part).version != marksVersion)
    {
        readTable();
        updateStates();
    }
    // The internal rate: the shell writes it in prepareToPlay; the filters are prepared again when it changed, never per tick.
    const double rate = static_cast<double> (services.feed.internalRate.load (std::memory_order_relaxed));
    if (rate > 1000.0 && std::abs (rate - preparedRate) > 0.5)
    {
        preparedRate = rate;
        response.prepare (rate);
        lastInputs = {};
        curveDirty = true;
    }
    if (curveDirty)
    {
        curveDirty = false;
        recomputeCurve (false);
    }
}

void FilterChipPage::updateStates()
{
    // 9.9.3.2 (display only): the variation acts on Model A only; Osc 3 when direct matters while Osc 3 is direct. The
    // rule that reads the compiled table (no `route`) is applied below.
    variation.setInactive (stepOf (modelIndex, 2) != 0);
    modelANote->setVisible (stepOf (modelIndex, 2) == 0);
    // 9.9.3.2, the part that needs no table: while all three oscillators go direct nothing reaches the filter, so everything
    // about it except "Filter for" has no effect. (The table's `route` command can send an oscillator through: it lifts the dimming.)
    const bool nothingFiltered = ! tableRoute && stepOf (osc1FilterIndex, 2) == 0 && stepOf (osc2FilterIndex, 2) == 0 && stepOf (osc3FilterIndex, 2) == 0;
    for (auto* control : std::initializer_list<vs::ui::BoundComponent*> { &toggles, &cutoff, &resonance, &keyFollow, &softer })
        control->setInactive (nothingFiltered);
    // the combination's name beside the toggles: the parameter's own text for the choice shown
    passesCaption = "Passes: " + ctx.mirror.parameter (modeIndex).getText (ctx.mirror.value (modeIndex), 0);
    routing->getOsc3Mute().setInactive (stepOf (osc3FilterIndex, 2) == 1);
    // only the sentences and the caption this page draws itself (the controls and pictures repaint themselves)
    const auto filter = filterPanel.getBounds(), chipBounds = chipPanel.getBounds();
    repaint (juce::Rectangle<int> (filter.getX() + 294, filter.getY() + 36, 300, kSegment));
    repaint (juce::Rectangle<int> (filter.getX() + 12, filter.getY() + kTopologyNoteY, 582, 16));
    repaint (juce::Rectangle<int> (chipBounds.getX() + 12, chipBounds.getY() + 92, 582, 32));
}

void FilterChipPage::mouseDown (const juce::MouseEvent&) { vs::ui::focusSurfaceUnlessInside (*this); } // the first control is a mode toggle

void FilterChipPage::resized()
{
    filterPanel.setBounds (12, 12, 606, 688);
    routingPanel.setBounds (630, 12, 606, 300);
    chipPanel.setBounds (630, 324, 606, 376);

    // Filter: the three toggles (the combination's name beside them) and their mark's line, the curve, the sliders with a line
    // under each for its mark's caption (reserved: a mark appearing moves nothing), "Filter for"
    toggles.setBounds (12, kTogglesY, 270, kSegment);
    modeLine.setBounds (12, kModeLineY, 582, kLine);
    curveView.setBounds (12, kCurveY, 582, kCurveH);
    curveLine.setBounds (12, kCurveLineY, 582, kLine);
    cutoff.setBounds (12, kCutoffY, 282, 40);
    resonance.setBounds (312, kCutoffY, 282, 40);
    cutoffLine.setBounds (12, kCutoffY + 41, 282, kLine);
    resonanceLine.setBounds (312, kCutoffY + 41, 282, kLine);
    modelANote->setBounds (12, kModelANoteY, 582, kLine); // under the cutoff, Model A only
    // full width: the long label "Playing softer closes the filter by" and the badge after it need the room
    keyFollow.setBounds (12, kKeyFollowY, 582, 40);
    keyFollowLine.setBounds (12, kKeyFollowY + 41, 582, kLine);
    softer.setBounds (12, kSofterY, 582, 40);
    softerLine.setBounds (12, kSofterY + 41, 582, kLine);
    topology.setBounds (12, kTopologyY, 282, kLabelRow + kSegment);

    routing->setBounds (12, 36, 582, 252);

    chipModel.setBounds (12, 36, 582, kLabelRow + kSegment);
    variation.setBounds (12, 138, 582, 40);
    volume.setBounds (12, 186, 582, 40);
    volumeLine.setBounds (12, 227, 582, kLine);
    volumeClick.setBounds (12, 246, 282, kLabelRow + kSegment);
    resolution.setBounds (312, 246, 282, kLabelRow + kSegment);
    placeHandle (false);
}

void FilterChipPage::paintOverChildren (juce::Graphics& g)
{
    g.setColour (colour (Tok::TextSecondary));
    const auto filter = filterPanel.getBounds().toFloat(), chipBounds = chipPanel.getBounds().toFloat();
    g.setFont (fonts.text);
    drawFittedText (g, passesCaption, juce::Rectangle<float> (filter.getX() + 294.0f, filter.getY() + static_cast<float> (kTogglesY), 300.0f, static_cast<float> (kSegment)),
                    juce::Justification::centredLeft);
    g.setFont (fonts.small);
    drawFittedText (g, dragHint, juce::Rectangle<float> (filter.getX() + 12.0f, filter.getY() + static_cast<float> (kDragHintY), 582.0f, 16.0f), juce::Justification::centredLeft);
    drawFittedText (g, stepOf (topologyIndex, 2) == 0 ? perNoteNote : sharedNote,
                    juce::Rectangle<float> (filter.getX() + 12.0f, filter.getY() + static_cast<float> (kTopologyNoteY), 582.0f, 16.0f), juce::Justification::centredLeft);
    drawFittedText (g, movesNote, juce::Rectangle<float> (filter.getX() + 12.0f, filter.getY() + static_cast<float> (kMovesNoteY), 582.0f, 16.0f),
                    juce::Justification::centredLeft);
    drawFittedText (g, fadeNote, juce::Rectangle<float> (chipBounds.getX() + 12.0f, chipBounds.getY() + 304.0f, 582.0f, 16.0f), juce::Justification::centredLeft);
    drawFittedText (g, stepOf (modelIndex, 2) == 0 ? modelA : modelB, juce::Rectangle<float> (chipBounds.getX() + 12.0f, chipBounds.getY() + 92.0f, 582.0f, 32.0f),
                    juce::Justification::centredLeft);
    // The two curves' names, at the top left of the plot: the solid one in the part's colour, the dashed one grey
    const auto plot = curveView.plotArea().translated (filter.getX() + 12.0f, filter.getY() + static_cast<float> (kCurveY));
    g.setColour (vs::ui::accentFor (part));
    drawFittedText (g, mainLabel, juce::Rectangle<float> (plot.getX() + 66.0f, plot.getY() + 4.0f, 280.0f, 14.0f), juce::Justification::centredLeft);
    g.setColour (colour (Tok::TextSecondary));
    drawFittedText (g, otherLabel, juce::Rectangle<float> (plot.getX() + 66.0f, plot.getY() + 19.0f, 280.0f, 14.0f), juce::Justification::centredLeft);
}
} // namespace bs::ui
