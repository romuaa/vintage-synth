#include "bside/ui/PlayPartPanels.h"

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

PlayPartPanels::PlayPartPanels (UiContext& c, int p, PageServices& s)
    : Panel (c.theme, p == 0 ? "Lower part" : "Upper part", p),
      ctx (c),
      services (s),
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
      level (c, prefixOf (p) + "mix.level", "Level", p)
{
    for (auto* child : std::initializer_list<juce::Component*> { &voices, &unisonVoices, &glideMode, &detune, &glideTime, &bend, &wheelVibrato,
                                                                 &vibratoRate, &velVolume, &pan, &level })
        addAndMakeVisible (*child);
    assignIndex = ctx.mirror.indexOf (prefixOf (p) + "assign.mode");
    portaIndex = ctx.mirror.indexOf (prefixOf (p) + "porta.time");
    ctx.mirror.subscribe (assignIndex, this);
    ctx.mirror.subscribe (portaIndex, this);
    updateStates();
}

PlayPartPanels::~PlayPartPanels()
{
    cancelInteraction();
    ctx.mirror.unsubscribe (this);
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
    // Two columns of 270 px; the bottom of the panel is E7's (the Table steps line).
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
