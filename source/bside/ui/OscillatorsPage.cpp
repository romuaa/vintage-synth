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
// The strip from the top (panel coordinates). Each control the table can mark has a line reserved under it (kLine high) for the
// mark's caption, so a mark appearing moves nothing; the scope and the envelope picture are shorter than before for them.
constexpr int kLine = 14;
constexpr int kCaptionY = 32, kScopeY = 48, kScopeH = 62, kScopeLineY = 112, kWaveY = 130, kWaveLineY = 209, kCoarseY = 226, kFineY = 268,
              kTuneLineY = 309, kPwY = 326, kPwLineY = 367, kToggleY = 384, kToggleLineY = 418, kEnvelopeHeaderY = 436, kEnvelopeY = 454,
              kEnvelopeH = 108, kEnvelopeLineY = 564, kAttackY = 584, kSustainY = 630;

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
        const auto lineId = pre + osc + "mark.";
        st.scopeLine = std::make_unique<MarkLine> (c, p, lineId + "scope");
        st.waveLine = std::make_unique<MarkLine> (c, p, lineId + "wave");
        st.tuneLine = std::make_unique<MarkLine> (c, p, lineId + "tune");
        st.pwLine = std::make_unique<MarkLine> (c, p, lineId + "pw");
        st.syncRingLine = std::make_unique<MarkLine> (c, p, lineId + "sync_ring");
        st.envelopeLine = std::make_unique<MarkLine> (c, p, lineId + "envelope");

        addAndMakeVisible (*st.panel);
        for (auto* child : std::initializer_list<juce::Component*> { st.scope.get(), st.wave.get(), st.coarse.get(), st.fine.get(), st.pulseWidth.get(),
                                                                     st.sync.get(), st.ring.get(), st.envelope.get(), st.attack.get(), st.decay.get(),
                                                                     st.sustain.get(), st.release.get() })
            st.panel->addAndMakeVisible (*child);
        for (auto* line : { st.scopeLine.get(), st.waveLine.get(), st.tuneLine.get(), st.pwLine.get(), st.syncRingLine.get(), st.envelopeLine.get() })
            st.panel->addChildComponent (*line); // shown while it has a caption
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

    TableMarkSource::collect (*this, markTargets);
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
    // The compiled applied table's rows per wave lane and its marks come from the one shared source (TableMarkSource: once per
    // part and table generation); this page only takes what it shows from it.
    const auto& st = services.marks->update (part);
    tableRead = true;
    marksVersion = st.version;
    laneRows = st.laneRows;
    tableWaveBits = st.tableWaveBits;
    TableMarkSource::apply (st, markTargets);
    showMarks (st);
}

void OscillatorsPage::showMarks (const TableMarkSource::PartState& st)
{
    for (auto& s : strips)
    {
        TableMarkSource::showPictureNote (st, { s.wave.get(), s.pulseWidth.get() }, *s.scopeLine); // the scope draws the controls' values
        TableMarkSource::showCaption (st, *s.wave, *s.waveLine);
        TableMarkSource::showCaption (st, *s.coarse, *s.tuneLine); // coarse and fine have the same caption (the note name)
        if (! s.tuneLine->isVisible())
            TableMarkSource::showCaption (st, *s.fine, *s.tuneLine);
        TableMarkSource::showCaption (st, *s.pulseWidth, *s.pwLine);
        TableMarkSource::showGroup (st, { { s.sync.get(), "sync" }, { s.ring.get(), "ring" } }, true, *s.syncRingLine);
        TableMarkSource::showCaption (st, *s.attack, *s.envelopeLine); // one caption for the whole envelope, under its picture
        // the envelope's handles are secondary bindings of the four sliders: the table's while `adsr` marks them
        const bool owned = TableMarkSource::find (st, s.attack->getParamIndex()) != nullptr;
        for (int h = 0; h < s.envelope->numHandles(); ++h)
            TableMarkSource::markHandle (s.envelope->getHandle (h), part, owned);
    }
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
    if (! tableRead || services.marks->update (part).version != marksVersion)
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
    // 9.9.3.1 (display only): Pulse width needs a wave with Pulse, Ring a wave with Triangle, the control's or one the table's wave
    // lane writes (the control's width is heard when the table plays a pulse wave and its pulse lane does not set the width); the
    // loudness envelope has no effect while the wave is Off and the compiled table has no rows in this oscillator's wave lane.
    for (size_t n = 0; n < strips.size(); ++n)
    {
        auto& st = strips[n];
        const int wave = stepOf (st.waveIndex, 9);
        st.pulseWidth->setInactive (! hasPulse (wave) && (tableWaveBits[n] & 0x40) == 0);
        st.ring->setInactive (! hasTriangle (wave) && (tableWaveBits[n] & 0x10) == 0);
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
        st.scopeLine->setBounds (12, kScopeLineY, 376, kLine);
        st.wave->setBounds (12, kWaveY, 376, kLabelRow + 2 * kSegment + 4);
        st.waveLine->setBounds (12, kWaveLineY, 376, kLine);
        st.coarse->setBounds (12, kCoarseY, 376, 40);
        st.fine->setBounds (12, kFineY, 376, 40);
        st.tuneLine->setBounds (12, kTuneLineY, 376, kLine);
        st.pulseWidth->setBounds (12, kPwY, 376, 40);
        st.pwLine->setBounds (12, kPwLineY, 376, kLine);
        st.sync->setBounds (12, kToggleY, 182, kRow);
        st.ring->setBounds (206, kToggleY, 182, kRow);
        // the sync and ring caption shares its line with the ring note (right): it gets the rest of the width
        const int noteW = juce::roundToInt (vs::ui::PreparedText::widthOf (ringNote, ctx.theme.fonts().small)) + 2;
        st.syncRingLine->setBounds (12, kToggleLineY, 376 - noteW - 8, kLine);
        st.envelope->setBounds (12, kEnvelopeY, 376, kEnvelopeH);
        st.envelopeLine->setBounds (12, kEnvelopeLineY, 376, kLine);
        st.attack->setBounds (12, kAttackY, 182, 40);
        st.decay->setBounds (206, kAttackY, 182, 40);
        st.sustain->setBounds (12, kSustainY, 182, 40);
        st.release->setBounds (206, kSustainY, 182, 40);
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
        drawFittedText (g, ringNote, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + static_cast<float> (kToggleLineY), 376.0f, static_cast<float> (kLine)),
                        juce::Justification::centredRight);
        g.setFont (fonts.smallBold);
        drawFittedText (g, envelopeHeader, juce::Rectangle<float> (panel.getX() + 12.0f, panel.getY() + static_cast<float> (kEnvelopeHeaderY), 376.0f, 16.0f),
                        juce::Justification::centredLeft);
    }
}
} // namespace bs::ui
