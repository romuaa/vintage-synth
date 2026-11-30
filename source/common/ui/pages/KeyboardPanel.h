#pragma once

// The "Keyboard layout" panel of the Play page (docs/architecture.md 9.3.4, 9.9.1), shared by every
// instrument: the key mode switch (`key.mode`), the keyboard strip with the split marker and the held
// and sounding keys (`key.split_point`; the keys play notes), the balance (`mix.balance`), the
// sentence that explains the key mode and the caption under the strip. It is the panel itself (a
// Panel), so the page's component tree is the same as when the page built the panel. The inactive
// rule of the balance (9.3.9: no effect in Whole) is applied here (display only).

#include "common/engine/UiFeed.h"
#include "common/ui/PaintFonts.h"
#include "common/ui/controls/Panel.h"
#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"
#include "common/ui/graphs/KeyboardStrip.h"

namespace vs::ui
{
class KeyboardPanel final : public Panel, private ParamMirror::Listener
{
public:
    /** `notes`: where the keyboard strip's keys play (the processor's UiNotes; nullptr: silent). */
    KeyboardPanel (UiContext& ctx, const UiFeed& feed, UiNotes* notes);
    ~KeyboardPanel() override;

    KeyboardStrip& getStrip() noexcept { return strip; }
    SegmentedSwitch& getModeSwitch() noexcept { return mode; }
    Slider& getBalance() noexcept { return balance; }
    /** The sentence beside the mode switch as drawn now. */
    const juce::String& modeSentence() const noexcept { return sentence; }
    static juce::String sentenceFor (int keyMode);

    /** The caption under the strip. Unset: the default (how the strip is played). Message thread. */
    void setCaption (const juce::String& text);
    const juce::String& getCaption() const noexcept { return caption; }
    static juce::String defaultCaption();

    void cancelInteraction();

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    void mirrorChanged (int index, bool valueChanged) override;
    void updateStates();

    UiContext& ctx;
    SegmentedSwitch mode;
    KeyboardStrip strip;
    Slider balance;
    juce::String sentence, caption;
    PaintFonts fonts;
    int modeIndex = -1;
};
} // namespace vs::ui
