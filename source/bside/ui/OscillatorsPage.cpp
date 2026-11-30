#include "bside/ui/OscillatorsPage.h"

#include "bside/params/PartParamList.h"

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

namespace
{
constexpr int kStripW = 400, kStripGap = 12, kStripH = 688;

/** Waves that contain Pulse (9.9.3.1): Pulse, Tri+Pulse, Saw+Pulse, Tri+Saw+Pulse. */
bool hasPulse (int wave) { return wave == 3 || wave == 6 || wave == 7 || wave == 8; }
/** Waves that contain Triangle: Triangle, Tri+Saw, Tri+Pulse, Tri+Saw+Pulse. */
bool hasTriangle (int wave) { return wave == 1 || wave == 5 || wave == 6 || wave == 8; }
} // namespace

OscillatorsPage::OscillatorsPage (UiContext& c, int p, PageServices& s) : PageBase (c, p), services (s), fonts (c.theme)
{
    setTitle (juce::String ("Oscillators, ") + (p == 0 ? "Lower" : "Upper") + " part");
    setComponentID (juce::String ("oscillators.") + (p == 0 ? "lower" : "upper"));
    const auto pre = prefixOf (p);

    for (int n = 1; n <= 3; ++n)
    {
        auto& st = strips[static_cast<size_t> (n - 1)];
        const juce::String osc = "osc" + juce::String (n) + ".";
        const int source = n == 1 ? 3 : (n == 2 ? 1 : 2); // the source of N's sync and ring: 3 for 1, 1 for 2, 2 for 3
        syncNames[static_cast<size_t> (n - 1)] = "Sync to Osc " + juce::String (source);
        ringNames[static_cast<size_t> (n - 1)] = "Ring by Osc " + juce::String (source);

        st.panel = std::make_unique<Panel> (c.theme, "Oscillator " + juce::String (n), p);
        st.scope = std::make_unique<PicturePlaceholder> (c.theme, "Wave picture: step E3", "Oscillator " + juce::String (n) + " wave picture");
        st.envelope = std::make_unique<PicturePlaceholder> (c.theme, "Envelope picture: step E3", "Oscillator " + juce::String (n) + " envelope picture");
        st.wave = std::make_unique<SegmentedSwitch> (c, pre + osc + "wave", "Waveform", p);
        st.wave->setRowLayout ({ 5, 4 });
        st.coarse = std::make_unique<Slider> (c, pre + osc + "coarse", "Coarse tune (semitones)", p, Slider::Style::Horizontal, true);
        st.fine = std::make_unique<Slider> (c, pre + osc + "fine", "Fine tune", p, Slider::Style::Horizontal, true);
        st.pulseWidth = std::make_unique<Slider> (c, pre + osc + "pw", "Pulse width", p);
        st.sync = std::make_unique<Toggle> (c, pre + osc + "sync", syncNames[static_cast<size_t> (n - 1)], p);
        st.ring = std::make_unique<Toggle> (c, pre + osc + "ring", ringNames[static_cast<size_t> (n - 1)], p);
        st.attack = std::make_unique<Slider> (c, pre + osc + "attack", "Attack", p);
        st.decay = std::make_unique<Slider> (c, pre + osc + "decay", "Decay", p);
        st.sustain = std::make_unique<Slider> (c, pre + osc + "sustain", "Sustain", p);
        st.release = std::make_unique<Slider> (c, pre + osc + "release", "Release", p);

        addAndMakeVisible (*st.panel);
        for (auto* child : std::initializer_list<juce::Component*> { st.scope.get(), st.wave.get(), st.coarse.get(), st.fine.get(), st.pulseWidth.get(),
                                                                     st.sync.get(), st.ring.get(), st.envelope.get(), st.attack.get(), st.decay.get(),
                                                                     st.sustain.get(), st.release.get() })
            st.panel->addAndMakeVisible (*child);
        st.waveIndex = watch (pre + osc + "wave");
        st.filterIndex = watch (pre + osc + "filter");
    }
    updateStates();
    setSize (kPageWidth, kPageHeight);
}

OscillatorsPage::~OscillatorsPage() = default;

void OscillatorsPage::updateStates()
{
    // 9.9.3.1 (display only): Pulse width needs a wave with Pulse, Ring a wave with Triangle. The envelope's rule (silent
    // wave and no table lane) needs the compiled table: E8.
    for (auto& st : strips)
    {
        const int wave = stepOf (st.waveIndex, 9);
        st.pulseWidth->setInactive (! hasPulse (wave));
        st.ring->setInactive (! hasTriangle (wave));
    }
    repaint();
}

void OscillatorsPage::resized()
{
    for (int i = 0; i < 3; ++i)
    {
        auto& st = strips[static_cast<size_t> (i)];
        st.panel->setBounds (12 + i * (kStripW + kStripGap), 12, kStripW, kStripH);
        st.scope->setBounds (12, 36, 376, 100);
        st.wave->setBounds (12, 144, 376, kLabelRow + 2 * kSegment + 4);
        st.coarse->setBounds (12, 232, 376, 40);
        st.fine->setBounds (12, 278, 376, 40);
        st.pulseWidth->setBounds (12, 324, 376, 40);
        st.sync->setBounds (12, 374, 182, kRow);
        st.ring->setBounds (206, 374, 182, kRow);
        st.envelope->setBounds (12, 448, 376, 130);
        st.attack->setBounds (12, 590, 182, 40);
        st.decay->setBounds (206, 590, 182, 40);
        st.sustain->setBounds (12, 636, 182, 40);
        st.release->setBounds (206, 636, 182, 40);
    }
}

void OscillatorsPage::paintOverChildren (juce::Graphics& g)
{
    for (int i = 0; i < 3; ++i)
    {
        const auto& st = strips[static_cast<size_t> (i)];
        const auto panel = st.panel->getBounds().toFloat();
        const bool through = ctx.mirror.value (st.filterIndex) >= 0.5f;
        g.setColour (colour (Tok::TextSecondary));
        g.setFont (fonts.small);
        drawFittedText (g, through ? filtered : direct, panel.withHeight (static_cast<float> (kHeader)).reduced (static_cast<float> (kPad), 0.0f),
                        juce::Justification::centredRight);
        drawFittedText (g, ringNote, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + 408.0f, 376.0f, 16.0f), juce::Justification::centredRight);
        g.setFont (fonts.smallBold);
        drawFittedText (g, envelopeHeader, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + 428.0f, 376.0f, 16.0f), juce::Justification::centredLeft);
    }
}
} // namespace bs::ui
