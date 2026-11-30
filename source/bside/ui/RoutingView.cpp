#include "bside/ui/RoutingView.h"

namespace bs::ui
{
namespace
{
// Local geometry (design px) of the 582 x 252 view
constexpr float kBoxW = 128.0f, kRowH = 40.0f, kPitch = 46.0f, kSwitchX = 140.0f, kSwitchW = 170.0f;
constexpr float kFilterX = 372.0f, kFilterW = 80.0f, kVolumeX = 492.0f, kVolumeW = 90.0f, kBoxesH = 132.0f, kLaneY = 150.0f;
constexpr float kNoteY = 164.0f, kMuteY = 190.0f;

juce::Rectangle<float> oscBox (int n) { return { 0.0f, static_cast<float> (n) * kPitch, kBoxW, kRowH }; }
juce::Rectangle<float> filterBox() { return { kFilterX, 0.0f, kFilterW, kBoxesH }; }
juce::Rectangle<float> volumeBox() { return { kVolumeX, 0.0f, kVolumeW, kBoxesH }; }
} // namespace

RoutingView::RoutingView (vs::ui::UiContext& c, int p, PageServices& s) : ctx (c), partIndex (p), svc (s)
{
    using vs::ui::SegmentedSwitch;
    setTitle (vs::ui::partPrefix (p) + "Signal path: which oscillators go through the filter");
    setInterceptsMouseClicks (false, true);
    setWantsKeyboardFocus (false);
    const auto prefix = prefixOf (p);
    for (int n = 0; n < 3; ++n)
    {
        const auto id = prefix + "osc" + juce::String (n + 1) + ".filter";
        oscFilter[static_cast<std::size_t> (n)] = std::make_unique<SegmentedSwitch> (c, id, juce::String(), p, juce::StringArray { "Direct", "Filter" });
        oscFilter[static_cast<std::size_t> (n)]->setTitle (vs::ui::partPrefix (p) + oscNames[n] + " goes through the filter");
        addAndMakeVisible (*oscFilter[static_cast<std::size_t> (n)]);
        waveIndex[static_cast<std::size_t> (n)] = c.mirror.indexOf (prefix + "osc" + juce::String (n + 1) + ".wave");
        filterIndex[static_cast<std::size_t> (n)] = c.mirror.indexOf (id);
        c.mirror.subscribe (waveIndex[static_cast<std::size_t> (n)], this);
        c.mirror.subscribe (filterIndex[static_cast<std::size_t> (n)], this);
    }
    osc3Mute = std::make_unique<SegmentedSwitch> (c, prefix + "osc3.mute", "Osc 3 when direct", p, juce::StringArray { "Heard", "Silent" });
    addAndMakeVisible (*osc3Mute);
    markLine = std::make_unique<MarkLine> (c, p, prefix + "routing.mark");
    addChildComponent (*markLine); // shown while the table routes
    muteIndex = c.mirror.indexOf (prefix + "osc3.mute");
    c.mirror.subscribe (muteIndex, this);
    modeIndex = c.mirror.indexOf (prefix + "filter.mode");
    c.mirror.subscribe (modeIndex, this);
    setSize (582, 252);
    refreshState();
}

RoutingView::~RoutingView()
{
    ctx.mirror.unsubscribe (this);
}

void RoutingView::mirrorChanged (int, bool valueChanged)
{
    if (valueChanged)
        refreshState();
}

void RoutingView::setLaneHasRows (int n, bool hasRows)
{
    if (n < 0 || n > 2 || laneRows[static_cast<std::size_t> (n)] == hasRows)
        return;
    laneRows[static_cast<std::size_t> (n)] = hasRows;
    refreshState();
}

void RoutingView::setTableRoute (bool hasRoute)
{
    if (tableRoute == hasRoute)
        return;
    tableRoute = hasRoute;
    refreshState();
}

float RoutingView::rowCentre (int n) const noexcept
{
    return static_cast<float> (n) * kPitch + kRowH * 0.5f;
}

void RoutingView::refreshState()
{
    anyFiltered = false;
    juce::String description;
    for (int n = 0; n < 3; ++n)
    {
        const auto i = static_cast<std::size_t> (n);
        auto& waveParam = ctx.mirror.parameter (waveIndex[i]);
        const float waveValue = ctx.mirror.value (waveIndex[i]);
        filtered[i] = vs::ui::model::stepIndex (ctx.mirror.value (filterIndex[i]), 2) == 1;
        grey[i] = vs::ui::model::stepIndex (waveValue, waveParam.getNumSteps()) == 0 && ! laneRows[i];
        waveText[i] = waveParam.getText (waveValue, 0);
        anyFiltered = anyFiltered || filtered[i];
        description << oscNames[n] << " " << waveText[i] << ", " << (filtered[i] ? "filtered" : "direct") << (n == 2 && ! filtered[2] && vs::ui::model::stepIndex (ctx.mirror.value (muteIndex), 2) == 1 ? ", silent" : "") << ". ";
    }
    // a direct Osc 3 that is silent is not heard: its line is grey (it still drives sync and ring)
    muted = vs::ui::model::stepIndex (ctx.mirror.value (muteIndex), 2) == 1;
    grey[2] = grey[2] || (! filtered[2] && muted);
    auto& modeParam = ctx.mirror.parameter (modeIndex);
    modeText = modeParam.getText (ctx.mirror.value (modeIndex), 0);
    description << "Filter passes " << modeText << "." << (tableRoute ? " The table can send oscillators through the filter while a note plays." : "");
    setDescription (description);
    layoutText();
    buildLines();
    repaint();
}

void RoutingView::layoutText()
{
    const auto& fonts = ctx.theme.fonts();
    for (int n = 0; n < 3; ++n)
    {
        const auto i = static_cast<std::size_t> (n);
        const auto box = oscBox (n);
        nameText[i].setLine (oscNames[n], fonts.textBold, box.withTrimmedLeft (10.0f).withHeight (box.getHeight() * 0.5f + 2.0f).withTrimmedTop (4.0f),
                             juce::Justification::centredLeft);
        waveLabel[i].setLine (waveText[i], fonts.small, box.withTrimmedLeft (10.0f).withTrimmedRight (4.0f).withTrimmedTop (box.getHeight() * 0.5f),
                              juce::Justification::centredLeft);
    }
    const auto f = filterBox(), v = volumeBox();
    // a bold word above the middle of the box and a small caption below it
    const auto word = [] (juce::Rectangle<float> box) { return juce::Rectangle<float> (box.getX(), box.getCentreY() - 22.0f, box.getWidth(), 20.0f); };
    const auto caption = [] (juce::Rectangle<float> box) { return juce::Rectangle<float> (box.getX(), box.getCentreY() + 1.0f, box.getWidth(), 16.0f); };
    filterLabel.setLine (filterWord, fonts.textBold, word (f), juce::Justification::centred);
    modeLabel.setLine (modeText, fonts.small, caption (f), juce::Justification::centred);
    volumeLabel.setLine (volumeWord, fonts.textBold, word (v), juce::Justification::centred);
    toOutLabel.setLine (toOut, fonts.small, caption (v), juce::Justification::centred);
    // while the table routes, the mark's line (badge and the table's routing) takes the note's row
    if (tableRoute)
        directLabel.clear();
    else
        directLabel.setLine (directNote, fonts.small, { 0.0f, kNoteY, 582.0f, 16.0f }, juce::Justification::centredLeft);
    silentLabel.setLine (silentNote, fonts.small, { 280.0f, kMuteY + 6.0f, 302.0f, 32.0f }, juce::Justification::topLeft);
}

void RoutingView::buildLines()
{
    // Each oscillator's line from its switch to the Filter box (filtered) or around it, along the lane under the boxes and up
    // into the Volume box (direct); filter -> volume. Stroked once here (dashed for the direct ones): paint() fills them.
    const float x0 = kSwitchX + kSwitchW + 6.0f;
    const juce::PathStrokeType stroke (2.0f);
    hops = 0;
    for (int n = 0; n < 3; ++n)
    {
        const auto i = static_cast<std::size_t> (n);
        const float cy = rowCentre (n);
        juce::Path line;
        line.startNewSubPath (x0, cy);
        if (filtered[i])
        {
            // a direct line from an oscillator above drops across this one: hop over it (a small arch), so the two never read
            // as joined
            for (int above = 0; above < n; ++above)
                if (! filtered[static_cast<std::size_t> (above)])
                {
                    const float dropX = x0 + 14.0f + static_cast<float> (above) * 10.0f;
                    line.lineTo (dropX - 4.0f, cy);
                    line.quadraticTo (dropX, cy - 9.0f, dropX + 4.0f, cy);
                    ++hops;
                }
            line.lineTo (kFilterX, cy);
            lineFill[i].clear();
            stroke.createStrokedPath (lineFill[i], line);
        }
        else
        {
            const float dropX = x0 + 14.0f + static_cast<float> (n) * 10.0f;
            const float upX = kVolumeX + kVolumeW * 0.5f + (static_cast<float> (n) - 1.0f) * 10.0f;
            line.lineTo (dropX, cy);
            line.lineTo (dropX, kLaneY);
            line.lineTo (upX, kLaneY);
            line.lineTo (upX, kBoxesH);
            juce::Path dashed;
            const float dashes[] { 6.0f, 4.0f };
            stroke.createDashedStroke (dashed, line, dashes, 2);
            lineFill[i] = dashed;
        }
    }
    juce::Path joint;
    joint.startNewSubPath (kFilterX + kFilterW, kBoxesH * 0.5f);
    joint.lineTo (kVolumeX, kBoxesH * 0.5f);
    mainFill.clear();
    stroke.createStrokedPath (mainFill, joint);
}

void RoutingView::resized()
{
    for (int n = 0; n < 3; ++n)
        oscFilter[static_cast<std::size_t> (n)]->setBounds (juce::roundToInt (kSwitchX), juce::roundToInt (static_cast<float> (n) * kPitch + (kRowH - vs::ui::metrics::kSegment) * 0.5f),
                                                          juce::roundToInt (kSwitchW), vs::ui::metrics::kSegment);
    osc3Mute->setBounds (0, juce::roundToInt (kMuteY), 260, vs::ui::metrics::kLabelRow + vs::ui::metrics::kSegment);
    markLine->setBounds (0, juce::roundToInt (kNoteY), 582, 16);
    layoutText();
    buildLines();
}

void RoutingView::paint (juce::Graphics& g)
{
    using namespace vs::ui;
    const auto accent = accentFor (partIndex);
    const auto lineColour = [&] (int n) {
        const auto i = static_cast<std::size_t> (n);
        if (grey[i])
            return colour (Tok::TextDisabled).withAlpha (0.6f);
        return filtered[i] ? accent : colour (Tok::TextSecondary);
    };
    const auto drawBox = [&] (juce::Rectangle<float> r, bool lit) {
        g.setColour (colour (Tok::BgWindow));
        g.fillRoundedRectangle (r, metrics::kRadiusControl);
        g.setColour (lit ? accent : colour (Tok::BgTrack));
        g.drawRoundedRectangle (r.reduced (0.5f), metrics::kRadiusControl, lit ? 1.5f : 1.0f);
    };
    for (int n = 0; n < 3; ++n)
    {
        const auto i = static_cast<std::size_t> (n);
        drawBox (oscBox (n), false);
        g.setColour (grey[i] ? colour (Tok::TextDisabled) : colour (Tok::TextPrimary));
        nameText[i].draw (g);
        g.setColour (colour (Tok::TextSecondary));
        waveLabel[i].draw (g);
        g.setColour (lineColour (n));
        g.fillPath (lineFill[i]);
    }
    drawBox (filterBox(), anyFiltered || tableRoute);
    g.setColour (anyFiltered || tableRoute ? colour (Tok::TextPrimary) : colour (Tok::TextDisabled));
    filterLabel.draw (g);
    g.setColour (colour (Tok::TextSecondary));
    modeLabel.draw (g);
    drawBox (volumeBox(), false);
    g.setColour (colour (Tok::TextPrimary));
    volumeLabel.draw (g);
    g.setColour (colour (Tok::TextSecondary));
    toOutLabel.draw (g);
    g.setColour (anyFiltered || tableRoute ? accent : colour (Tok::TextDisabled).withAlpha (0.6f));
    g.fillPath (mainFill);
    g.setColour (colour (Tok::TextSecondary));
    directLabel.draw (g);
    silentLabel.draw (g);
}

std::unique_ptr<juce::AccessibilityHandler> RoutingView::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}
} // namespace bs::ui
