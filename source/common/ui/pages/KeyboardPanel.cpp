#include "common/ui/pages/KeyboardPanel.h"

namespace vs::ui
{
using namespace metrics;

juce::String KeyboardPanel::sentenceFor (int keyMode)
{
    switch (keyMode)
    {
        case 1: return "Dual: both sounds play together on every key.";
        case 2: return "Split: Lower plays below the split key, Upper plays from it upwards.";
        default: return "Whole: one sound, the Lower part, on every key.";
    }
}

juce::String KeyboardPanel::defaultCaption()
{
    return "Press the keys to play. Drag the Split pill to choose the split key. Keys you hold are tinted in the part's colour; a small bar at the foot of a key shows a note sounding.";
}

KeyboardPanel::KeyboardPanel (UiContext& c, const UiFeed& feed, UiNotes* notes)
    : Panel (c.theme, "Keyboard layout", -1),
      ctx (c),
      mode (c, "key.mode", {}, -1, { "Whole", "Dual", "Split" }),
      strip (c, feed, notes),
      balance (c, "mix.balance", juce::String::fromUTF8 ("Balance Lower \xe2\x86\x94 Upper"), -1, Slider::Style::Horizontal, true),
      caption (defaultCaption()),
      fonts (c.theme)
{
    mode.setTitle ("Key mode");
    mode.getProperties().set (helpLabelProperty(), "Key mode");
    addAndMakeVisible (mode);
    addAndMakeVisible (strip);
    addAndMakeVisible (balance);

    modeIndex = ctx.mirror.indexOf ("key.mode");
    ctx.mirror.subscribe (modeIndex, this);
    updateStates();
}

KeyboardPanel::~KeyboardPanel()
{
    cancelInteraction(); // also called by PlayPage's destructor before: ending gestures twice is harmless (each ends only an open one)
    ctx.mirror.unsubscribe (this);
}

void KeyboardPanel::cancelInteraction()
{
    strip.cancelInteraction();
    mode.cancelInteraction();
    balance.cancelInteraction();
}

void KeyboardPanel::setCaption (const juce::String& text)
{
    if (text == caption)
        return;
    caption = text;
    repaint();
}

void KeyboardPanel::mirrorChanged (int, bool valueChanged)
{
    if (valueChanged)
        updateStates();
}

void KeyboardPanel::updateStates()
{
    // 9.3.9 (display only: the controls stay editable).
    const int keyMode = model::stepIndex (ctx.mirror.value (modeIndex), 3);
    balance.setInactive (keyMode == 0);
    const auto next = sentenceFor (keyMode);
    if (next != sentence)
    {
        sentence = next;
        repaint();
    }
}

void KeyboardPanel::resized()
{
    Panel::resized();
    mode.setBounds (12, 38, 330, kSegment + 4);
    balance.setBounds (880, 34, 332, 40);
    strip.setBounds (12, 86, 1200, 186);
}

void KeyboardPanel::paintOverChildren (juce::Graphics& g)
{
    g.setColour (colour (Tok::TextPrimary));
    g.setFont (fonts.text);
    const auto r = getLocalBounds().toFloat();
    drawFittedText (g, sentence, juce::Rectangle<float> (r.getX() + 360.0f, r.getY() + 38.0f, 500.0f, 32.0f), juce::Justification::centredLeft);
    g.setColour (colour (Tok::TextSecondary));
    g.setFont (fonts.small);
    drawFittedText (g, caption, juce::Rectangle<float> (r.getX() + 12.0f, r.getBottom() - 22.0f, 1200.0f, 16.0f), juce::Justification::centredLeft);
}
} // namespace vs::ui
