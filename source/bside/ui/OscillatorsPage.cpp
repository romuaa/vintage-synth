#include "bside/ui/OscillatorsPage.h"

#include "bside/engine/Part.h"
#include "bside/params/PartParamList.h"
#include "bside/program/TableReader.h"

#include <cmath>

namespace bs::ui
{
// Names, not `using namespace vs::ui`: that would make vs::ui::model visible next to bs::ui::model (9.9.1).
using vs::ui::colour;
using vs::ui::drawFittedText;
using vs::ui::EnvelopeView;
using vs::ui::PaintFonts;
using vs::ui::Panel;
using vs::ui::ScopeView;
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
constexpr int kCaptionY = 36, kScopeY = 52, kScopeH = 84, kEnvelopeY = 448, kEnvelopeH = 130;

/** Waves that contain Pulse (9.9.3.1): Pulse, Tri+Pulse, Saw+Pulse, Tri+Saw+Pulse. */
bool hasPulse (int wave) { return wave == 3 || wave == 6 || wave == 7 || wave == 8; }
/** Waves that contain Triangle: Triangle, Tri+Saw, Tri+Pulse, Tri+Saw+Pulse. */
bool hasTriangle (int wave) { return wave == 1 || wave == 5 || wave == 6 || wave == 8; }

/** A stepped 0 ... 15 setting from its normalised value (the nearest setting: a handle moves smoothly, 9.9.3.1). */
int settingOf (float normalised) { return static_cast<int> (std::lround (std::clamp (normalised, 0.0f, 1.0f) * 15.0f)); }
} // namespace

juce::String OscillatorsPage::captionFor (int wave, float pulseWidthRegister, int tableRows)
{
    if (wave <= kOscWaveOff || wave >= static_cast<int> (kOscWaveLabels.size()))
        return tableRows > 0 ? "Off here: the table sets this oscillator's wave at each note"
                             : "Off: silent (its pitch can still drive sync or ring)";
    juce::String text (kOscWaveLabels[static_cast<size_t> (wave)]);
    if (hasPulse (wave))
        text << ", width " << juce::String (pulseWidthRegister / static_cast<float> (bs::map::kPulseWidthMax) * 100.0f, 1) << " %";
    return text;
}

OscillatorsPage::OscillatorsPage (UiContext& c, int p, PageServices& s) : PageBase (c, p), services (s), reader (c.mirror, p), fonts (c.theme)
{
    setTitle (juce::String ("Oscillators, ") + (p == 0 ? "Lower" : "Upper") + " part");
    setComponentID (juce::String ("oscillators.") + (p == 0 ? "lower" : "upper"));
    const auto pre = prefixOf (p);

    for (int n = 1; n <= 3; ++n)
    {
        auto& st = strips[static_cast<size_t> (n - 1)];
        const juce::String osc = "osc" + juce::String (n) + ".";
        const juce::String name = "Oscillator " + juce::String (n);
        const int source = n == 1 ? 3 : (n == 2 ? 1 : 2); // the source of N's sync and ring: 3 for 1, 1 for 2, 2 for 3
        syncNames[static_cast<size_t> (n - 1)] = "Sync to Osc " + juce::String (source);
        ringNames[static_cast<size_t> (n - 1)] = "Ring by Osc " + juce::String (source);

        st.panel = std::make_unique<Panel> (c.theme, name, p);
        st.scope = std::make_unique<ScopeView> (c.theme);
        st.scope->setTitle (partPrefix (p) + name + " wave");
        st.scope->setAccent (vs::ui::accentFor (p));
        vs::ui::setHelp (*st.scope, "ui.osc_scope", name + " wave", c.help);
        const int strip = n - 1;
        st.envelope = std::make_unique<EnvelopeView> (
            c, p, EnvelopeView::Ids { pre + osc + "attack", pre + osc + "decay", pre + osc + "sustain", pre + osc + "release", {} }, name + " envelope",
            [this, strip] (const vs::ui::model::EnvelopeValues& v) { return envelopeShape (strip, v); });
        vs::ui::setHelp (*st.envelope, "ui.env_graph", name + " envelope", c.help);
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

    // The scopes' inputs (9.9.4.1): the 6 wave and pitch parameters of all three oscillators (the sources of sync and
    // ring), the pulse width offset, the model, the resolution and the chip clock. The two waves already watched above
    // are not subscribed twice.
    for (int n = 1; n <= 3; ++n)
        for (const char* suffix : { "wave", "coarse", "fine", "pw", "sync", "ring" })
            scopeInputs.push_back (c.mirror.indexOf (pre + "osc" + juce::String (n) + "." + suffix));
    for (const char* suffix : { "macro.pw_offset", "chip.model", "chip.resolution" })
        scopeInputs.push_back (c.mirror.indexOf (pre + suffix));
    clockIndex = c.mirror.indexOf (kChipClockId);
    scopeInputs.push_back (clockIndex);
    for (const int index : scopeInputs)
    {
        jassert (index >= 0);
        bool watched = false;
        for (const auto& st : strips)
            watched = watched || index == st.waveIndex;
        if (! watched)
            c.mirror.subscribe (index, this);
    }
    c.mirror.addIdleClient (this);

    readTableLanes();
    recomputeScopes();
    updateStates();
    setSize (kPageWidth, kPageHeight);
}

OscillatorsPage::~OscillatorsPage()
{
    cancelInteraction();
    ctx.mirror.removeIdleClient (this);
}

vs::ui::model::EnvelopeShape OscillatorsPage::envelopeShape (int osc, const vs::ui::model::EnvelopeValues& v)
{
    // The part's parameters as the engine reads them, with the four values the view draws (during a drag: the dragged
    // ones) as the nearest settings.
    PartParams params = reader.read();
    int* const attack[3] { &params.osc1Attack, &params.osc2Attack, &params.osc3Attack };
    int* const decay[3] { &params.osc1Decay, &params.osc2Decay, &params.osc3Decay };
    int* const sustain[3] { &params.osc1Sustain, &params.osc2Sustain, &params.osc3Sustain };
    int* const release[3] { &params.osc1Release, &params.osc2Release, &params.osc3Release };
    const auto i = static_cast<size_t> (osc);
    *attack[i] = settingOf (v.attack);
    *decay[i] = settingOf (v.decay);
    *sustain[i] = settingOf (v.sustain);
    *release[i] = settingOf (v.release);
    auto& m = strips[i].envelopeModel;
    m.update (params, osc);
    return m.shape();
}

void OscillatorsPage::recomputeScopes()
{
    ++scopeCount;
    const PartParams params = reader.read();
    const std::uint32_t clockHz = bs::Part::kClockHz[stepOf (clockIndex, 2)];
    lastScopeKey.clear();
    for (const int index : scopeInputs)
        lastScopeKey.push_back (ctx.mirror.value (index));
    for (int n = 0; n < 3; ++n)
    {
        auto& st = strips[static_cast<size_t> (n)];
        st.scopeModel.update (params, clockHz, n);
        st.scope->setSamples (st.scopeModel.samples().data(), model::ChipScopeModel::kPoints, {});
    }
    updateCaptions();
}

void OscillatorsPage::updateCaptions()
{
    // The caption depends on the wave, the chip's pulse width and the table's lane; the flat line of an Off oscillator is
    // dimmed (it draws the chip's held output, which is no sound).
    for (size_t n = 0; n < strips.size(); ++n)
    {
        auto& st = strips[n];
        const int wave = stepOf (st.waveIndex, 9);
        st.scopeCaption = captionFor (wave, st.scopeModel.pulseWidth(), laneRows[n]);
        st.scope->setDescription (st.scopeCaption);
        st.scope->setAccent (vs::ui::accentFor (part).withAlpha (wave == kOscWaveOff ? 0.35f : 1.0f));
    }
    repaint();
}

void OscillatorsPage::cancelInteraction()
{
    PageBase::cancelInteraction();
    for (auto& st : strips)
        st.envelope->cancelInteraction();
}

void OscillatorsPage::readTableLanes()
{
    // The compiled applied table (9.9 terms): readTable of its lines joined with LF; none for an empty table.
    std::uint32_t gen = 0;
    const auto lines = services.presets.currentTable (part, gen);
    tableGen = gen;
    tableRead = true;
    laneRows = {};
    if (lines.empty())
        return;
    std::string text;
    for (size_t k = 0; k < lines.size(); ++k)
    {
        if (k > 0)
            text += '\n';
        text += lines[k];
    }
    const auto compiled = vs::bside::program::readTable (text);
    if (! compiled.ok)
        return;
    for (size_t n = 0; n < 3; ++n)
        laneRows[n] = compiled.program.lanes[n].numRows;
}

void OscillatorsPage::mirrorChanged (int index, bool valueChanged)
{
    if (! valueChanged)
        return;
    for (const int i : scopeInputs)
        if (i == index)
            scopesDirty = true;
    PageBase::mirrorChanged (index, valueChanged);
}

void OscillatorsPage::mirrorIdle (double)
{
    if (! tableRead || services.presets.tableGeneration (part) != tableGen)
    {
        readTableLanes();
        updateStates();
        updateCaptions();
    }
    if (! scopesDirty)
        return;
    scopesDirty = false;
    bool same = lastScopeKey.size() == scopeInputs.size();
    for (size_t k = 0; same && k < scopeInputs.size(); ++k)
        same = vs::ui::model::sameBits (lastScopeKey[k], ctx.mirror.value (scopeInputs[k]));
    if (! same)
        recomputeScopes();
}

void OscillatorsPage::updateStates()
{
    // 9.9.3.1 (display only): Pulse width needs a wave with Pulse, Ring a wave with Triangle; the loudness envelope has
    // no effect while the wave is Off and the compiled table has no rows in this oscillator's wave lane.
    for (size_t n = 0; n < strips.size(); ++n)
    {
        auto& st = strips[n];
        const int wave = stepOf (st.waveIndex, 9);
        st.pulseWidth->setInactive (! hasPulse (wave));
        st.ring->setInactive (! hasTriangle (wave));
        st.envelopeActive = wave != kOscWaveOff || laneRows[n] > 0;
        for (auto* s : { st.attack.get(), st.decay.get(), st.sustain.get(), st.release.get() })
            s->setInactive (! st.envelopeActive);
        st.envelope->setAlpha (st.envelopeActive ? 1.0f : 0.45f);
    }
    repaint();
}

void OscillatorsPage::resized()
{
    for (int i = 0; i < 3; ++i)
    {
        auto& st = strips[static_cast<size_t> (i)];
        st.panel->setBounds (12 + i * (kStripW + kStripGap), 12, kStripW, kStripH);
        st.scope->setBounds (12, kScopeY, 376, kScopeH);
        st.wave->setBounds (12, 144, 376, kLabelRow + 2 * kSegment + 4);
        st.coarse->setBounds (12, 232, 376, 40);
        st.fine->setBounds (12, 278, 376, 40);
        st.pulseWidth->setBounds (12, 324, 376, 40);
        st.sync->setBounds (12, 374, 182, kRow);
        st.ring->setBounds (206, 374, 182, kRow);
        st.envelope->setBounds (12, kEnvelopeY, 376, kEnvelopeH);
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
        // The scope's caption, on its own row above the picture (wave name and width, or the Off sentence): inside the
        // picture it would cross the wave's top.
        drawFittedText (g, st.scopeCaption, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + static_cast<float> (kCaptionY), 376.0f, 14.0f),
                        juce::Justification::centredLeft);
        drawFittedText (g, ringNote, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + 408.0f, 376.0f, 16.0f), juce::Justification::centredRight);
        g.setFont (fonts.smallBold);
        drawFittedText (g, envelopeHeader, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + 428.0f, 376.0f, 16.0f), juce::Justification::centredLeft);
    }
}
} // namespace bs::ui
