#include "bside/ui/PlayPartPanels.h"

#include "common/ui/PreparedText.h"

#include <cstring>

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


// ---- the "Table steps" line and its link (9.9.8) -----------------------------------------------------------------------------

/** The read-only line "Table steps: <figures>": display only (static text, no mouse, no focus). */
class TableStepsLine final : public juce::Component
{
public:
    TableStepsLine (const vs::ui::Theme& theme, int part)
        : fonts (theme), caption ("Table steps: ")
    {
        setComponentID (part == 0 ? "play.lower.table_steps" : "play.upper.table_steps");
        setInterceptsMouseClicks (false, false);
    }
    void setText (const juce::String& figures)
    {
        if (figures == text && prepared)
            return;
        text = figures;
        setTitle (caption + text);
        layoutText();
        repaint();
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    }
    const juce::String& getText() const noexcept { return text; }
    void resized() override { layoutText(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (colour (Tok::BgWindow));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), kRadiusControl);
        g.setColour (colour (Tok::BgTrack));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), kRadiusControl, 1.0f);
        g.setColour (colour (Tok::TextSecondary));
        captionText.draw (g);
        g.setColour (colour (Tok::TextPrimary));
        valueText.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    void layoutText()
    {
        prepared = true;
        const auto inner = getLocalBounds().toFloat().reduced (10.0f, 0.0f);
        const float captionW = vs::ui::PreparedText::widthOf (caption, fonts.text) + 2.0f;
        captionText.setLine (caption, fonts.text, inner, juce::Justification::centredLeft);
        // the link sits on the right: keep clear of it
        valueText.setLine (text, fonts.textBold, inner.withTrimmedLeft (captionW).withTrimmedRight (kLinkWidth), juce::Justification::centredLeft);
    }

public:
    static constexpr float kLinkWidth = 110.0f;

private:
    vs::ui::PaintFonts fonts;
    juce::String caption, text;
    bool prepared = false;
    vs::ui::PreparedText captionText, valueText;
};

/** "Table page >": a link (role hyperlink, focusable; click, Return, Space and the accessibility press open the Table page). */
class TableLink final : public juce::Component
{
public:
    TableLink (const vs::ui::Theme& theme, int partIndex, std::function<void()> onOpenIn)
        : fonts (theme), part (partIndex), onOpen (std::move (onOpenIn))
    {
        setTitle (juce::String ("Table page, ") + (partIndex == 0 ? "Lower" : "Upper") + " part");
        setComponentID (partIndex == 0 ? "play.lower.table_link" : "play.upper.table_link");
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void open()
    {
        if (onOpen)
            onOpen();
    }
    void resized() override
    {
        label.setLine (juce::String::fromUTF8 ("Table page >"), fonts.textBold, getLocalBounds().toFloat().reduced (4.0f, 0.0f), juce::Justification::centredRight);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (isMouseOver (true) ? colour (Tok::TextPrimary) : vs::ui::accentFor (part));
        label.draw (g);
        if (hasKeyboardFocus (false))
            vs::ui::drawFocusRing (g, getLocalBounds().toFloat().reduced (1.0f), kRadiusControl);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() && getLocalBounds().contains (e.getPosition()))
            open();
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::returnKey || k.getKeyCode() == juce::KeyPress::spaceKey)
        {
            open();
            return true;
        }
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        juce::AccessibilityActions actions;
        juce::Component::SafePointer<TableLink> self (this);
        actions.addAction (juce::AccessibilityActionType::press, [self] {
            if (self != nullptr)
                self->open();
        });
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::hyperlink, std::move (actions));
    }

private:
    vs::ui::PaintFonts fonts;
    int part;
    std::function<void()> onOpen;
    vs::ui::PreparedText label;
};

PlayPartPanels::PlayPartPanels (UiContext& c, int p, PageServices& s)
    : Panel (c.theme, p == 0 ? "Lower part" : "Upper part", p),
      ctx (c),
      services (s),
      partIndex (p == 1 ? 1 : 0),
      voices (c, prefixOf (p) + "assign.mode", "Voices", p),
      unisonVoices (c, prefixOf (p) + "assign.unison_voices", "Unison voices", p),
      glideMode (c, prefixOf (p) + "porta.mode", "Glide", p, { "Always", "Legato only" }),
      detune (c, prefixOf (p) + "unison.detune", "Unison detune", p),
      glideTime (c, prefixOf (p) + "porta.time", "Glide time", p),
      bend (c, prefixOf (p) + "bend.range", "Pitch bend range", p),
      wheelVibrato (c, prefixOf (p) + "mod.wheel_vibrato", "Mod wheel vibrato", p),
      vibratoRate (c, prefixOf (p) + "vibrato.rate", "Vibrato speed", p),
      velVolume (c, prefixOf (p) + "vel.volume", "Playing softer makes it quieter by", p),
      pan (c, prefixOf (p) + "mix.pan", juce::String::fromUTF8 ("Pan L \xe2\x86\x94 R"), p, Slider::Style::Horizontal, true),
      level (c, prefixOf (p) + "mix.level", "Level", p),
      reader (c.mirror, p),
      stepsLine (std::make_unique<TableStepsLine> (c.theme, p)),
      link (std::make_unique<TableLink> (c.theme, p, [this] {
          if (onOpenTable)
              onOpenTable();
      }))
{
    for (auto* child : std::initializer_list<juce::Component*> { &voices, &unisonVoices, &glideMode, &detune, &glideTime, &bend, &wheelVibrato,
                                                                 &vibratoRate, &velVolume, &pan, &level })
        addAndMakeVisible (*child);
    addAndMakeVisible (*stepsLine);
    addAndMakeVisible (*link);
    setHelp (*stepsLine, "ui.table_steps", "Table steps", c.help);
    setHelp (*link, "ui.table_steps", "Table steps", c.help);
    clockIndex = ctx.mirror.indexOf ("chip.clock");
    arpTempoIndex = ctx.mirror.indexOf ("arp.tempo");
    assignIndex = ctx.mirror.indexOf (prefixOf (p) + "assign.mode");
    portaIndex = ctx.mirror.indexOf (prefixOf (p) + "porta.time");
    ctx.mirror.subscribe (assignIndex, this);
    ctx.mirror.subscribe (portaIndex, this);
    updateStates();
    refreshLine();
    ctx.mirror.addIdleClient (this);
}

PlayPartPanels::~PlayPartPanels()
{
    cancelInteraction();
    ctx.mirror.removeIdleClient (this);
    ctx.mirror.unsubscribe (this);
}

juce::Component& PlayPartPanels::getStepsLine() noexcept { return *stepsLine; }
juce::Component& PlayPartPanels::getTableLink() noexcept { return *link; }

float PlayPartPanels::tempoInUse (bool& hostPlays) const noexcept
{
    // the same rule as the Table page: the host's tempo while it plays, else arp.tempo (UiFeed::hostBpm, 9.9.4.4)
    hostPlays = services.feed.hostPlaying.load (std::memory_order_relaxed);
    if (hostPlays || arpTempoIndex < 0)
        return services.feed.hostBpm.load (std::memory_order_relaxed);
    return ctx.mirror.parameter (arpTempoIndex).convertFrom0to1 (ctx.mirror.value (arpTempoIndex));
}

void PlayPartPanels::mirrorIdle (double)
{
    refreshLine();
}

void PlayPartPanels::refreshLine()
{
    // the inputs of the line; rebuilt only when one of them changed
    const PartParams params = reader.read();
    const int clockChoice = vs::ui::model::stepIndex (clockIndex >= 0 ? ctx.mirror.value (clockIndex) : 0.0f, 2);
    const std::uint32_t gen = services.presets.tableGeneration (partIndex);
    bool playing = false;
    const float bpm = tempoInUse (playing);
    if (lineBuilt && params.tickRate == speed.rate && params.tickMult == speed.mult && params.tickSync == speed.sync
        && clockChoice == speed.clockChoice && playing == speed.hostPlaying && gen == seenGeneration
        && std::memcmp (&params.tickFreeHz, &seenFreeHz, sizeof (float)) == 0 && std::memcmp (&bpm, &seenBpm, sizeof (float)) == 0)
        return;
    if (! lineBuilt || gen != seenGeneration)
        speed.hasTable = ! services.presets.currentTable (partIndex).empty();
    speed.rate = params.tickRate;
    speed.freeHz = static_cast<double> (params.tickFreeHz);
    speed.mult = params.tickMult;
    speed.sync = params.tickSync;
    speed.clockChoice = clockChoice;
    speed.bpm = static_cast<double> (bpm);
    speed.hostPlaying = playing;
    seenGeneration = gen;
    seenFreeHz = params.tickFreeHz;
    seenBpm = bpm;
    lineBuilt = true;
    ++rebuilds;
    stepsLineText = juce::String::fromUTF8 (model::stepSpeedPlayLine (speed).c_str());
    stepsLine->setText (stepsLineText);
}

void PlayPartPanels::cancelInteraction()
{
    cancelAllBelow (*this);
}

void PlayPartPanels::mirrorChanged (int, bool valueChanged)
{
    if (valueChanged)
        updateStates();
}

void PlayPartPanels::updateStates()
{
    // 9.9.3.4 (display only): the unison controls need Unison, the glide mode needs a glide time.
    const bool unison = vs::ui::model::stepIndex (ctx.mirror.value (assignIndex), 3) == 1;
    unisonVoices.setInactive (! unison);
    detune.setInactive (! unison);
    glideMode.setInactive (std::fpclassify (ctx.mirror.value (portaIndex)) == FP_ZERO);
}

void PlayPartPanels::resized()
{
    Panel::resized();
    // Two columns of 270 px; the Table steps line runs under both (9.9.8).
    voices.setBounds (12, 36, 270, kLabelRow + kSegment);
    unisonVoices.setBounds (12, 90, 270, kLabelRow + kSegment);
    detune.setBounds (12, 144, 270, 40);
    glideTime.setBounds (12, 192, 270, 40);
    glideMode.setBounds (12, 240, 270, kLabelRow + kSegment);
    bend.setBounds (312, 36, 270, 40);
    wheelVibrato.setBounds (312, 84, 270, 40);
    vibratoRate.setBounds (312, 132, 270, 40);
    velVolume.setBounds (312, 180, 270, 40);
    pan.setBounds (312, 228, 270, 40);
    level.setBounds (312, 276, 270, 40);
    stepsLine->setBounds (12, 328, 582, 32);
    link->setBounds (594 - static_cast<int> (TableStepsLine::kLinkWidth) - 6, 328, static_cast<int> (TableStepsLine::kLinkWidth), 32);
}

BSidePlayPage::BSidePlayPage (UiContext& c, const vs::UiFeed& feed, vs::UiNotes* notes, PageServices& services)
    : keyboard (c, feed, notes), parts { PlayPartPanels (c, 0, services), PlayPartPanels (c, 1, services) }
{
    setTitle ("Play");
    setComponentID ("play");
    keyboard.setCaption ("Whole = one sound on all keys (Lower). Dual = both sounds on every key.");
    addAndMakeVisible (keyboard);
    for (int p = 0; p < 2; ++p)
    {
        parts[p].onOpenTable = [this, p] {
            if (onOpenTable)
                onOpenTable (p);
        };
        addAndMakeVisible (parts[p]);
    }
    setSize (kPageWidth, kPageHeight);
}

BSidePlayPage::~BSidePlayPage()
{
    cancelInteraction();
}

void BSidePlayPage::cancelInteraction()
{
    keyboard.cancelInteraction();
    for (auto& panel : parts)
        panel.cancelInteraction();
}

void BSidePlayPage::resized()
{
    keyboard.setBounds (12, 12, 1224, 306);
    parts[0].setBounds (12, 330, 606, 370);
    parts[1].setBounds (630, 330, 606, 370);
}

void BSidePlayPage::paint (juce::Graphics& g)
{
    g.fillAll (colour (Tok::BgWindow));
}
} // namespace bs::ui
