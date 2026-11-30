#pragma once

// The Oscillators page of one part (docs/architecture.md 9.9.3.1): three identical strips, 10 primary controls each.
// E1c: every control is real (bound, with help, caption and accessibility name) on a plain layout; the scope and
// the envelope picture are placeholders. E3 draws them (ScopeView with ChipScopeModel, EnvelopeView with
// ChipEnvelopeModel, handles as secondary bindings) and adds the table marks of E5/E8 where the contract says.

#include "bside/ui/PageSupport.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"

#include <array>

namespace bs::ui
{
class OscillatorsPage final : public PageBase
{
public:
    OscillatorsPage (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~OscillatorsPage() override;

    /** The three oscillators' controls of the strip `osc` (0 ... 2), for tests. */
    struct Strip
    {
        std::unique_ptr<vs::ui::Panel> panel;
        std::unique_ptr<PicturePlaceholder> scope, envelope;
        std::unique_ptr<vs::ui::SegmentedSwitch> wave;
        std::unique_ptr<vs::ui::Slider> coarse, fine, pulseWidth, attack, decay, sustain, release;
        std::unique_ptr<vs::ui::Toggle> sync, ring;
        int waveIndex = -1, filterIndex = -1;
    };
    Strip& getStrip (int osc) noexcept { return strips[static_cast<size_t> (osc)]; }

    PageServices& getServices() const noexcept { return services; }

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    void updateStates() override;

    PageServices& services;
    vs::ui::PaintFonts fonts;
    std::array<Strip, 3> strips;
    // Captions made once (a literal converted to a juce::String in paint() allocates, 9.5).
    const juce::String filtered { "goes through the filter" }, direct { "goes direct (not filtered)" }, ringNote { "Ring: waves with Triangle only" },
        envelopeHeader { "LOUDNESS ENVELOPE" };
    std::array<juce::String, 3> syncNames, ringNames;
};
} // namespace bs::ui
