#pragma once

// The Oscillators page of one part (docs/architecture.md 9.9.3.1): three identical strips, 10 primary controls each.
// Each strip: the header note (through the filter or direct), the oscillator scope (ScopeView fed by ChipScopeModel,
// 9.9.4.1) with its caption, the waveform, tuning, pulse width, sync and ring, and the loudness envelope (EnvelopeView
// with a shape from ChipEnvelopeModel, 9.9.4.2; its four handles are secondary bindings of the four sliders below it).
//
// Pictures are computed on the message thread only when an input changed: the scopes at the end of a mirror tick
// (mirrorIdle) when one of their 22 inputs moved (the 6 wave and pitch parameters of all three oscillators,
// macro.pw_offset, chip.model, chip.resolution, chip.clock); each envelope by its view when one of its four values
// moved. Inactive rules (display only): Pulse width needs a wave with Pulse, Ring a wave with Triangle, and the four
// envelope sliders (and the picture, dimmed) need the wave on or rows in the compiled table's wave lane N (read again
// when the part's table generation changes). The "set by table" marks (TableMarkSource) are set on the bound controls of the page
// (BoundComponent::setOverrideMark: the badge beside the label) and their captions are shown on lines reserved under the controls
// (MarkLine: waveform, tuning, pulse width, sync and ring together, the envelope under its picture), so a mark moves nothing.

#include "bside/ui/PageSupport.h"
#include "bside/ui/TableMarkSource.h"
#include "bside/ui/models/ChipEnvelopeModel.h"
#include "bside/ui/models/ChipScopeModel.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"
#include "common/ui/graphs/EnvelopeView.h"

#include <array>
#include <cstdint>

namespace bs::ui
{
class OscillatorsPage final : public PageBase, private vs::ui::ParamMirror::IdleClient
{
public:
    OscillatorsPage (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~OscillatorsPage() override;

    /** The controls and pictures of the strip `osc` (0 ... 2), for tests. */
    struct Strip
    {
        std::unique_ptr<vs::ui::Panel> panel;
        std::unique_ptr<vs::ui::ScopeView> scope;
        std::unique_ptr<vs::ui::EnvelopeView> envelope;
        std::unique_ptr<vs::ui::SegmentedSwitch> wave;
        std::unique_ptr<vs::ui::Slider> coarse, fine, pulseWidth, attack, decay, sustain, release;
        std::unique_ptr<vs::ui::Toggle> sync, ring;
        /** The marks' lines (9.9.7): under the scope, the waveform, the tuning (coarse and fine share one caption), the pulse width,
            the sync and ring pair (with the badge: the toggles draw none) and the envelope picture. */
        std::unique_ptr<MarkLine> scopeLine, waveLine, tuneLine, pwLine, syncRingLine, envelopeLine;
        model::ChipScopeModel scopeModel;
        model::ChipEnvelopeModel envelopeModel;
        juce::String scopeCaption; // wave name (and the width for waves with Pulse), or the Off sentence; made on recompute
        bool envelopeActive = true;
        int waveIndex = -1, filterIndex = -1;
    };
    Strip& getStrip (int osc) noexcept { return strips[static_cast<size_t> (osc)]; }
    const Strip& getStrip (int osc) const noexcept { return strips[static_cast<size_t> (osc)]; }

    PageServices& getServices() const noexcept { return services; }

    /** Times the three scopes were recomputed together (tests: pictures follow their inputs and nothing else). */
    int scopeComputations() const noexcept { return scopeCount; }
    /** The rows of wave lane `osc` in the compiled applied table (0 without a table). */
    int tableLaneRows (int osc) const noexcept { return laneRows[static_cast<size_t> (osc)]; }
    /** The caption the scope of `osc` shows for these values (the expectation of the follow tests). */
    /** `tableRows`: rows in the compiled table's wave lane of that oscillator (a table can play a wave whose control is Off). */
    static juce::String captionFor (int wave, float pulseWidthRegister, int tableRows = 0);

    /** Ends every open gesture of the page: its controls' and the envelope handles' (a graph handle is not a bound
        component, so PageBase alone would miss it, 9.1.2 rule 5). */
    void cancelInteraction() override;

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    void updateStates() override;
    void mirrorChanged (int index, bool valueChanged) override;
    void mirrorIdle (double nowMs) override;
    void recomputeScopes();
    void updateCaptions();
    void readTableLanes();
    void showMarks (const TableMarkSource::PartState& st);
    vs::ui::model::EnvelopeShape envelopeShape (int osc, const vs::ui::model::EnvelopeValues& v);

    PageServices& services;
    PartParamReader reader;
    vs::ui::PaintFonts fonts;
    std::array<Strip, 3> strips;
    std::vector<int> scopeInputs;
    std::vector<float> lastScopeKey;
    int clockIndex = -1;
    bool scopesDirty = true;
    int scopeCount = 0;
    std::uint32_t marksVersion = 0;
    bool tableRead = false;
    std::vector<vs::ui::BoundComponent*> markTargets; // every bound control of the page: where the table's marks go (9.9.7)
    std::array<int, 3> laneRows {};
    std::array<std::uint8_t, 3> tableWaveBits {}; // the waves the table's wave lanes write (TableMarkSource)
    // Captions made once (a literal converted to a juce::String in paint() allocates, 9.5).
    const juce::String filtered { "goes through the filter" }, direct { "goes direct (not filtered)" }, ringNote { "Ring: waves with Triangle only." },
        envelopeHeader { "LOUDNESS ENVELOPE" };
    std::array<juce::String, 3> syncNames, ringNames;
};
} // namespace bs::ui
