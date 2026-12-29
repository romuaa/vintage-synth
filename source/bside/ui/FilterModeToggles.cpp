#include "bside/ui/FilterModeToggles.h"

#include "common/ui/ClickFocus.h"

namespace bs::ui
{
namespace
{
const char* const kNames[3] { "Low", "Band", "High" };
const char* const kIds[3] { "filter.mode.low", "filter.mode.band", "filter.mode.high" };
const char* const kSpoken[3] { "filter passes low", "filter passes band", "filter passes high" };

/** Screen readers: the parameter's text ("Low+Band") as the value. */
class ModeValue final : public juce::AccessibilityTextValueInterface
{
public:
    ModeValue (vs::ui::BoundComponent& c, vs::ui::ParamHandle& h) : comp (c), handle (h) {}
    bool isReadOnly() const override { return false; }
    juce::String getCurrentValueAsString() const override { return comp.shownText(); }
    void setValueAsString (const juce::String& t) override
    {
        float v = 0.0f;
        if (handle.parse (t, v))
            vs::ui::model::writeOnce (handle, v);
    }

private:
    vs::ui::BoundComponent& comp;
    vs::ui::ParamHandle& handle;
};
} // namespace

/** One of the three buttons: a latching toggle's look (Toggle::paint), logic in the owner. */
class FilterModeToggles::Button final : public juce::Component
{
public:
    Button (FilterModeToggles& o, int bitIndex) : owner (o), bit (bitIndex)
    {
        setTitle (vs::ui::partPrefix (owner.getPart()) + kSpoken[bit]);
        setComponentID (kIds[bit]);
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
        vs::ui::setHelp (*this, owner.ctx.mirror.parameter (owner.getParamIndex()).paramID, kNames[bit], owner.ctx.help);
    }

    void resized() override
    {
        const auto area = getLocalBounds().toFloat().reduced (1.0f).reduced (4.0f, 0.0f);
        const auto& fonts = owner.ctx.theme.fonts();
        regular.setLine (kNames[bit], fonts.text, area, juce::Justification::centred);
        bold.setLine (kNames[bit], fonts.textBold, area, juce::Justification::centred);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace vs::ui;
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool on = owner.isOn (bit);
        const bool dimmed = owner.isInactive(); // not "inactive": that name hides the outer class's member for MSVC (C4458)
        g.setColour (on ? (dimmed ? owner.accent().withAlpha (metrics::kInactiveAlpha) : owner.accent()) : colour (Tok::BgWindow));
        g.fillRoundedRectangle (r, metrics::kRadiusControl);
        g.setColour (colour (Tok::BgTrack));
        g.drawRoundedRectangle (r.reduced (0.5f), metrics::kRadiusControl, 1.0f);
        g.setColour (on ? colour (Tok::TextOnAccent) : owner.textColour());
        (on ? bold : regular).draw (g);
        if (owner.getMarkerAlpha() > 0.0f)
            drawExternalMarker (g, r.reduced (2.0f), {}, owner.getMarkerAlpha(), owner.ctx.theme, false);
        if (hasKeyboardFocus (false))
            drawFocusRing (g, r, 4.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        vs::ui::focusSurfaceOf (*this);
        if (e.mods.isPopupMenu())
        {
            owner.showContextMenu();
            return;
        }
        owner.press (bit);
    }
    void mouseUp (const juce::MouseEvent&) override { owner.release(); }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const int code = k.getKeyCode();
        if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::returnKey)
        {
            // a held key repeats keyPressed: one flip per press, the next one only after the key went up
            if (heldKey != code)
            {
                heldKey = code;
                owner.flip (bit);
            }
            return true;
        }
        if (code == juce::KeyPress::rightKey || code == juce::KeyPress::leftKey)
        {
            if (auto* next = owner.buttons[static_cast<std::size_t> (juce::jlimit (0, kButtons - 1, bit + (code == juce::KeyPress::rightKey ? 1 : -1)))].get())
                next->grabKeyboardFocus();
            return true;
        }
        return false;
    }
    bool keyStateChanged (bool) override
    {
        if (heldKey != 0 && ! juce::KeyPress::isKeyCurrentlyDown (heldKey))
            heldKey = 0;
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override
    {
        heldKey = 0;
        repaint();
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        juce::AccessibilityActions actions;
        juce::Component::SafePointer<Button> self (this);
        actions.addAction (juce::AccessibilityActionType::toggle, [self] {
            if (self != nullptr)
                self->owner.flip (self->bit);
        });
        return std::make_unique<vs::ui::CheckableHandler> (*this, juce::AccessibilityRole::toggleButton, std::move (actions), [this] { return owner.isOn (bit); },
                                                          juce::AccessibilityHandler::Interfaces { std::make_unique<ModeValue> (owner, owner.handle) });
    }

private:
    FilterModeToggles& owner;
    int bit;
    int heldKey = 0;
    vs::ui::PreparedText regular, bold;
};

FilterModeToggles::FilterModeToggles (vs::ui::UiContext& c, int partIndex)
    : BoundComponent (c, prefixOf (partIndex) + "filter.mode", "Passes", partIndex, "FilterModeToggles", vs::ui::Placement::Primary, 8), model (handle)
{
    setTitle (vs::ui::partPrefix (partIndex) + "filter passes");
    setWantsKeyboardFocus (false);
    setInterceptsMouseClicks (false, true);
    for (int k = 0; k < kButtons; ++k)
    {
        buttons[static_cast<std::size_t> (k)] = std::make_unique<Button> (*this, k);
        addAndMakeVisible (*buttons[static_cast<std::size_t> (k)]);
    }
    refresh();
}

FilterModeToggles::~FilterModeToggles()
{
    model.cancel();
}

juce::Component& FilterModeToggles::button (int bit) noexcept
{
    return *buttons[static_cast<std::size_t> (juce::jlimit (0, kButtons - 1, bit))];
}

float FilterModeToggles::shownValue() const
{
    return model.isInGesture() ? handle.value() : BoundComponent::shownValue();
}

bool FilterModeToggles::isOn (int bit) const noexcept
{
    return model::filterModeHasBit (vs::ui::model::stepIndex (drawnValue(), 8), bit);
}

void FilterModeToggles::press (int bit)
{
    model.press (bit);
    refresh();
}

void FilterModeToggles::release()
{
    model.release();
    refresh();
}

void FilterModeToggles::flip (int bit)
{
    press (bit);
    release();
}

bool FilterModeToggles::showsMirroredValue (juce::String& why) const
{
    if (! BoundComponent::showsMirroredValue (why))
        return false;
    const int choice = vs::ui::model::stepIndex (ctx.mirror.value (handle.getIndex()), 8);
    for (int k = 0; k < kButtons; ++k)
        if (isOn (k) != model::filterModeHasBit (choice, k))
        {
            why << getComponentID() << ": button " << kNames[k] << " differs";
            return false;
        }
    return true;
}

void FilterModeToggles::resized()
{
    constexpr int gap = 6;
    const int w = (getWidth() - gap * (kButtons - 1)) / kButtons;
    for (int k = 0; k < kButtons; ++k)
        buttons[static_cast<std::size_t> (k)]->setBounds (k * (w + gap), 0, w, getHeight());
}

void FilterModeToggles::valueChanged()
{
    for (auto& b : buttons)
        if (b != nullptr)
        {
            b->repaint();
            if (auto* h = b->getAccessibilityHandler())
                h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        }
}

std::unique_ptr<juce::AccessibilityHandler> FilterModeToggles::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}
} // namespace bs::ui
