#pragma once

// The three latching toggles of `<p>.filter.mode` (docs/architecture.md 9.9.4.6; model: models/FilterModeBits.h): Low, Band and
// High, combinable as on the chip. Toggle k flips bit k of the choice's bits and writes the resulting choice in one gesture;
// all three off is the choice Off: the filtered oscillators are silent. THE primary control of `filter.mode` (registry
// control name "FilterModeToggles", label "Passes"); the page names the combination beside it.
// Accessibility: three toggle buttons ("Lower filter passes low", ...) with the parameter's text as value, each a keyboard
// target (Space or Return flips it, Left and Right move between them); the group itself takes no mouse and no keys.

#include "bside/ui/PageSupport.h"
#include "bside/ui/models/FilterModeBits.h"
#include "common/ui/controls/SegmentedSwitch.h"

#include <array>
#include <memory>

namespace bs::ui
{
class FilterModeToggles final : public vs::ui::BoundComponent
{
public:
    static constexpr int kButtons = 3;

    FilterModeToggles (vs::ui::UiContext& ctx, int part);
    ~FilterModeToggles() override;

    /** The button of bit 0 (low), 1 (band) or 2 (high). */
    juce::Component& button (int bit) noexcept;
    /** Whether button `bit` is drawn on (from the value shown now). */
    bool isOn (int bit) const noexcept;
    /** A press and release of button `bit` (a mouse click, Space): one gesture. */
    void flip (int bit);
    /** The two halves of a click. */
    void press (int bit);
    void release();
    bool isInGesture() const override { return model.isInGesture(); }
    void cancelInteraction() override { model.cancel(); }
    bool showsMirroredValue (juce::String& why) const override;

    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    /** No badge on the buttons: the page shows the mark's badge and caption on the line under them (9.9.7). */
    juce::Rectangle<float> overrideBadgeSpace() const override { return {}; }

private:
    class Button;

    float shownValue() const override;
    void valueChanged() override;

    model::FilterModeToggleModel model;
    std::array<std::unique_ptr<Button>, kButtons> buttons;
};
} // namespace bs::ui
