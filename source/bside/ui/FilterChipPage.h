#pragma once

// The Filter + Chip page of one part (docs/architecture.md 9.9.3.2): the filter, what goes through it, the chip; 15 primary
// controls. The filter picture is the shared ResponseCurveView fed by ChipFilterResponse (9.9.4.3: the chip filter's own
// response for the part's model and variation, the cutoff offset included, Model A at the operating point of a note held at
// rest, the other model dashed), with the cutoff handle
// (cutoff left and right, resonance up and down: secondary bindings). The three mode toggles (FilterModeToggles) and the routing
// picture (RoutingView, which holds the four oscN.filter / osc3.mute switches) belong to this page too. The table-dependent rules (no `route` in the
// "no oscillator goes through the filter" dimming, the lanes that have rows) and the SET BY TABLE marks come from TableMarkSource.

#include "bside/ui/FilterModeToggles.h"
#include "bside/ui/PageSupport.h"
#include "bside/ui/RoutingView.h"
#include "bside/ui/TableMarkSource.h"
#include "bside/ui/models/ChipFilterResponse.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"
#include "common/ui/graphs/GraphView.h"

#include <memory>
#include <vector>

namespace bs::ui
{
class FilterChipPage final : public PageBase, private vs::ui::ParamMirror::IdleClient
{
public:
    FilterChipPage (vs::ui::UiContext& ctx, int part, PageServices& services);
    ~FilterChipPage() override;

    PageServices& getServices() const noexcept { return services; }

    // ---- the picture (tests) ----
    vs::ui::ResponseCurveView& getCurveView() noexcept { return curveView; }
    vs::ui::GraphHandle& getHandle() noexcept { return *handle; }
    const model::ChipFilterResponse& getResponse() const noexcept { return response; }
    FilterModeToggles& getModeToggles() noexcept { return toggles; }
    RoutingView& getRouting() noexcept { return *routing; }
    /** The combination's name drawn beside the toggles: "Passes: Low+Band". */
    const juce::String& getPassesCaption() const noexcept { return passesCaption; }
    /** How often the response was recomputed (once per change of an input, not per tick). */
    int curveUpdates() const noexcept { return response.updates(); }
    /** Where the handle is drawn for these parameters (the cutoff parameter's own frequency, clamped to the plot; on the curve). */
    juce::Point<float> handlePositionFor (const PartParams& params) const;
    /** The handle's horizontal map (px in the curve's coordinates -> the cutoff parameter's normalised value) for the
        part's model and variation shown now: the lowest register that reaches the frequency at px (clamped to the plot). */
    float cutoffValueAtPx (float px) const;

    /** Ends the open gestures of the bound controls and of the cutoff handle (a graph handle is not a bound component). */
    void cancelInteraction() override;

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void updateStates() override;
    void mirrorChanged (int index, bool valueChanged) override;
    void mirrorIdle (double nowMs) override;
    void readTable();
    void showMarks (const TableMarkSource::PartState& st);
    /** The part's parameters as the mirror shows them; with `live`, the cutoff and resonance as the parameters hold them now
        (a drag writes them before the next tick). */
    PartParams paramsNow (bool live) const;
    void recomputeCurve (bool live);
    void placeHandle (bool live);

    PageServices& services;
    vs::ui::PaintFonts fonts;
    PartParamReader reader;
    vs::ui::Panel filterPanel, routingPanel, chipPanel;
    FilterModeToggles toggles;
    vs::ui::ResponseCurveView curveView;
    model::ChipFilterResponse response;
    vs::ui::GraphHandle* handle = nullptr;
    std::unique_ptr<RoutingView> routing;
    vs::ui::SegmentedSwitch topology, chipModel, volumeClick, resolution;
    vs::ui::Slider cutoff, resonance, keyFollow, softer, variation, volume;
    std::unique_ptr<juce::Component> modelANote; // "On Model A a higher number can give a lower Hz."; visible on Model A only
    /** The marks' lines (9.9.7), reserved under the controls: the mode toggles (with the badge: the buttons draw none), under the
        curve, the cutoff, the resonance, key follow, velocity to cutoff and the chip volume. The routing's is the routing view's. */
    MarkLine modeLine, curveLine, cutoffLine, resonanceLine, keyFollowLine, softerLine, volumeLine;

    int modeIndex = -1, modelIndex = -1, osc1FilterIndex = -1, osc2FilterIndex = -1, osc3FilterIndex = -1, topologyIndex = -1, cutoffIndex = -1, resonanceIndex = -1;
    std::vector<int> curveInputs;
    std::vector<vs::ui::BoundComponent*> markTargets; // every bound control of the page: where the table's marks go (9.9.7)
    std::uint32_t marksVersion = 0;
    bool marksRead = false, tableRoute = false;
    bool curveDirty = false;
    double preparedRate = 0.0;
    struct Inputs
    {
        int model = -1, resonance = -1, mode = -1, resolution = -1;
        float cutoff = -1.0f, variation = -1.0f, offset = -1.0f;
        double operatingPoint = -1.0; // Model A's (ChipFilterResponse::operatingPoint): the routing, waves and sustain levels
    } lastInputs;

    const juce::String modelA { "Model A: a warm filter that distorts when pushed and differs from chip to chip." }, modelB { "Model B: a clean filter." },
        fadeNote { "Changing Model, Filter for, Resolution or Volume click fades this part's notes for 3 ms, then plays on." },
        dragHint { "Drag the dot: cutoff left and right, resonance up and down. Dashed: the other chip model at the same setting." },
        movesNote { "How the filter moves during a note: the table's filter lane (Table page) and the Cutoff offset there." },
        otherWord { "same setting (dashed)" },
        perNoteNote { "Per note: every note has its own filter." },
        sharedNote { "Shared: all notes of this part go through one filter, as on the chip. Notes colour each other." };
    juce::String mainLabel, otherLabel, passesCaption;
};
} // namespace bs::ui
