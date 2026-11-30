#pragma once

// The Filter + Chip page of one part (docs/architecture.md 9.9.3.2): the filter, what goes through it, the chip; 15 primary
// controls. E1c: every control is real (bound, help, caption, accessibility) on a plain layout; the response picture,
// the routing picture and the three mode toggles are placeholders. E4 builds them (ResponseCurveView with
// ChipFilterResponse and its cutoff handle, RoutingView, FilterModeToggles).

#include "bside/ui/PageSupport.h"
#include "bside/ui/RoutingView.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"

namespace bs::ui
{
class FilterChipPage final : public PageBase
{
public:
    FilterChipPage (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~FilterChipPage() override;

    PageServices& getServices() const noexcept { return services; }

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    void updateStates() override;

    PageServices& services;
    vs::ui::PaintFonts fonts;
    vs::ui::Panel filterPanel, routingPanel, chipPanel;
    PicturePlaceholder curve;
    std::unique_ptr<RoutingView> routing;
    vs::ui::SegmentedSwitch passes, topology, chipModel, volumeClick, resolution, osc3Mute;
    vs::ui::SegmentedSwitch oscFilter[3];
    vs::ui::Slider cutoff, resonance, keyFollow, softer, variation, volume;
    int modelIndex = -1, osc3FilterIndex = -1;
    const juce::String modelA { "Model A: a warm filter that distorts when pushed and differs from chip to chip." }, modelB { "Model B: a clean filter." },
        fadeNote { "Changing Model, Filter for, Resolution or Volume click fades this part's notes for 3 ms, then plays on." },
        dragHint { "Drag the dot: cutoff left and right, resonance up and down. Dashed: the other chip model at the same setting." },
        directNote { "Direct oscillators skip the filter and go straight to the volume." };
    juce::String oscNames[3] { "Osc 1", "Osc 2", "Osc 3" };
};
} // namespace bs::ui
