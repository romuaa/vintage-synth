#pragma once

// What every parameter-bound control shares (docs/architecture.md 9.2.1): the mirror subscription,
// the parameter handle, the registry entry, help and accessibility text, the inactive state and the
// external-change marker. A control prepares everything it draws when its value changes
// (mirrorChanged); paint() only draws.

#include "common/ui/ControlRegistry.h"
#include "common/ui/HelpTexts.h"
#include "common/ui/ParamHandle.h"
#include "common/ui/ParamMirror.h"
#include "common/ui/PreparedText.h"
#include "common/ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace vs::ui
{
/** Everything a control needs from its editor. */
struct UiContext
{
    ParamMirror& mirror;
    const Theme& theme;
    ControlRegistry& registry;
    const HelpTexts& help;
};

/** Component property names the editor's help system reads (hover and focus). */
inline juce::Identifier helpIdProperty() { return "vsHelpId"; }
inline juce::Identifier helpLabelProperty() { return "vsHelpLabel"; }

/** Marks `c` as having help text `helpId` (a parameter or `ui.*` id) shown as "label: text". */
void setHelp (juce::Component& c, const juce::String& helpId, const juce::String& label, const HelpTexts& help);

/** "Lower ", "Upper " or "" (part pages name their part in every accessibility name). */
juce::String partPrefix (int part);

/** A page (or other content) whose open gestures must end when it is hidden (9.1.2 rule 5). */
class InteractiveContent
{
public:
    virtual ~InteractiveContent() = default;
    virtual void cancelInteraction() = 0;
};

/** Accessibility handler that reports a checkable state (toggles, rail buttons). */
class CheckableHandler final : public juce::AccessibilityHandler
{
public:
    CheckableHandler (juce::Component& c, juce::AccessibilityRole roleIn, juce::AccessibilityActions actionsIn, std::function<bool()> isChecked,
                      Interfaces interfacesIn = {})
        : juce::AccessibilityHandler (c, roleIn, std::move (actionsIn), std::move (interfacesIn)), checked (std::move (isChecked))
    {
    }
    juce::AccessibleState getCurrentState() const override
    {
        auto s = juce::AccessibilityHandler::getCurrentState().withCheckable();
        return checked && checked() ? s.withChecked() : s;
    }

private:
    std::function<bool()> checked;
};

class BoundComponent : public juce::Component,
                       public ParamMirror::Listener,
                       public ParamMirror::IdleClient,
                       public BoundControl
{
public:
    BoundComponent (UiContext& ctx, const juce::String& paramId, const juce::String& label, int part, const juce::String& controlType,
                    Placement placement = Placement::Primary, int captions = 0);
    ~BoundComponent() override;

    int getParamIndex() const noexcept { return handle.getIndex(); }
    const juce::String& getLabel() const noexcept { return label; }
    int getPart() const noexcept { return part; }
    /** Display only (9.3.9): dimmed, still editable; accessibility says "(no effect in this mode)". */
    void setInactive (bool shouldBeInactive);
    bool isInactive() const noexcept { return inactive; }
    void setAccent (juce::Colour c);

    /** The value this control shows: the user's own during a gesture, else the mirror's. */
    virtual float shownValue() const;
    juce::String shownText() const { return handle.textFor (shownValue()); }
    /** What paint() draws: prepared by refresh() when the value changed (tests check these). */
    float drawnValue() const noexcept { return drawn; }
    const juce::String& drawnText() const noexcept { return drawnString; }
    bool showsMirroredValue (juce::String& why) const override;
    float getMarkerAlpha() const noexcept { return markerAlpha; }

    // ParamMirror
    void mirrorChanged (int index, bool valueChanged) override;
    void mirrorIdle (double nowMs) override;

    /** Ends any open gesture (called before the editor goes away, and by the destructor). */
    virtual void cancelInteraction() {}

    /** A display-only mark (docs/architecture.md 9.9.1, 9.9.7): something other than this control decides the
        value the sound uses (B-Side: the sound's table). Draws a small `badge`, outlined in the control's accent,
        beside the control's label (after the label's text, never over the value text); when the badge does not fit
        there, `shortBadge` (if given); when neither fits, or the control has no label row (a toggle), no badge is
        drawn on the control and the page shows it. The control's own value stays visible. `caption` is the plain
        phrase a screen reader hears (it is added to the accessibility description, with the help text of `helpId`
        when given); the page draws any visible caption itself. Hovering the badge shows the help of `helpId`.
        The control stays editable. Never set: nothing is drawn and nothing changes. Message thread. */
    void setOverrideMark (const juce::String& caption, const juce::String& badge = "SET BY TABLE", const juce::String& shortBadge = {},
                          const juce::String& helpId = {});
    void clearOverrideMark();
    bool hasOverrideMark() const noexcept { return overrideMarked; }
    const juce::String& getOverrideCaption() const noexcept { return overrideCaption; }
    /** The badge as drawn now (empty when the control draws none) and where (component coordinates). */
    const juce::String& getDrawnOverrideBadge() const noexcept { return drawnBadge; }
    juce::Rectangle<float> getOverrideBadgeArea() const noexcept { return markBadgeArea; }

    /** Also refreshes the value text when parameter `paramIndex` (a mirror index) changes: for a text that
        depends on another parameter (B-Side: the cutoff in Hz depends on the chip model). None by default.
        Message thread, outside a mirror tick. A subclass that overrides mirrorChanged calls the base. */
    void addTextDependency (int paramIndex);

    void paintOverChildren (juce::Graphics&) override;

protected:
    /** Prepares the drawn value and text from shownValue(), then valueChanged(). Call after every
        change (mirror notification or own interaction). */
    void refresh();
    /** Called by refresh(): prepare further drawing data and repaint. */
    virtual void valueChanged() { repaint(); }
    virtual void idle (double) {}
    virtual bool isInGesture() const { return false; }
    void showContextMenu();
    void showTypedEntry (juce::Rectangle<int> where);
    void closeTypedEntry();
    void typed (float normalised);
    juce::Colour accent() const noexcept { return accentColour; }
    juce::Colour textColour() const noexcept { return inactive ? colour (Tok::TextDisabled) : colour (Tok::TextPrimary); }

    UiContext& ctx;
    ParamHandle handle;
    juce::String label;
    int part;
    bool inactive = false;
    float markerAlpha = 0.0f;
    float drawn = 0.0f;
    juce::String drawnString;
    juce::Colour accentColour;
    std::unique_ptr<juce::TextEditor> entry;

    /** Where the override mark's badge may go (component coordinates); the badge is drawn at the left of it, or at the
        right for the default. Default: after the label's text on the top label row for a labelled slider or segmented
        switch (left of the widest value text of a slider), nothing for a toggle or an unlabelled switch, else the top row. */
    virtual juce::Rectangle<float> overrideBadgeSpace() const;

private:
    class MarkLayout;
    class MarkHover;
    void layoutOverrideMark();
    void describeOverrideMark();

    juce::String controlKind; // the registry's control type ("Slider", "Toggle", ...): the default badge place
    bool overrideMarked = false;
    juce::String overrideCaption, overrideBadge, overrideShortBadge, overrideHelpId, drawnBadge, appliedMarkSuffix;
    juce::Rectangle<float> markBadgeArea;
    PreparedText markBadgeText;
    std::unique_ptr<MarkLayout> markLayout; // made by the first setOverrideMark: lays the mark out on resize
    std::unique_ptr<MarkHover> markHover;   // over the badge: its help on hover (made when a help id is given)
    std::vector<int> textDependencies;      // addTextDependency (mirror indices)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BoundComponent)
};

/** Draws the external-change marker: a ring around `thumb` (round for a thumb or handle, else a
    rounded rectangle) and, if `badge` is not empty, an "AUTO" badge there (alpha fades). */
void drawExternalMarker (juce::Graphics& g, juce::Rectangle<float> thumb, juce::Rectangle<float> badge, float alpha, const Theme& theme,
                         bool round = true);
} // namespace vs::ui
