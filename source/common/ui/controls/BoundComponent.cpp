#include "common/ui/controls/BoundComponent.h"

#include "common/ui/ClickFocus.h"

#include <algorithm>

namespace vs::ui
{
namespace
{
const juce::String kInactiveSuffix { " (no effect in this mode)" };
} // namespace

/** Lays the override mark out when the control's size changes (subclasses own resized()). */
class BoundComponent::MarkLayout final : public juce::ComponentListener
{
public:
    explicit MarkLayout (BoundComponent& o) : owner (o) { owner.addComponentListener (this); }
    ~MarkLayout() override { owner.removeComponentListener (this); }
    void componentMovedOrResized (juce::Component&, bool, bool wasResized) override
    {
        if (wasResized)
            owner.layoutOverrideMark();
    }

private:
    BoundComponent& owner;
};

/** Over the badge: shows the mark's help when hovered (the editor's help reads the hovered component's help id); passes the
    mouse on to the control, so the badge never takes a click away from it. Draws nothing, not a screen-reader item (the mark
    is in the control's own description). */
class BoundComponent::MarkHover final : public juce::Component
{
public:
    explicit MarkHover (BoundComponent& o) : owner (o)
    {
        setAccessible (false);
        setWantsKeyboardFocus (false);
    }
    void mouseDown (const juce::MouseEvent& e) override { owner.mouseDown (e.getEventRelativeTo (&owner)); }
    void mouseDrag (const juce::MouseEvent& e) override { owner.mouseDrag (e.getEventRelativeTo (&owner)); }
    void mouseUp (const juce::MouseEvent& e) override { owner.mouseUp (e.getEventRelativeTo (&owner)); }
    void mouseDoubleClick (const juce::MouseEvent& e) override { owner.mouseDoubleClick (e.getEventRelativeTo (&owner)); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { owner.mouseWheelMove (e.getEventRelativeTo (&owner), w); }

private:
    BoundComponent& owner;
};

void setHelp (juce::Component& c, const juce::String& helpId, const juce::String& label, const HelpTexts& help)
{
    c.getProperties().set (helpIdProperty(), helpId);
    c.getProperties().set (helpLabelProperty(), label);
    if (const auto* text = help.find (helpId.toStdString()))
        c.setDescription (juce::String::fromUTF8 (text->c_str()));
}

juce::String partPrefix (int part)
{
    return part == 0 ? "Lower " : (part == 1 ? "Upper " : "");
}

BoundComponent::BoundComponent (UiContext& c, const juce::String& paramId, const juce::String& labelText, int partIndex,
                                const juce::String& controlType, Placement placement, int captions)
    : ctx (c), handle (c.mirror, c.mirror.indexOf (paramId)), label (labelText), part (partIndex), accentColour (accentFor (partIndex)),
      controlKind (controlType)
{
    jassert (handle.getIndex() >= 0); // unknown parameter ID
    ctx.mirror.subscribe (handle.getIndex(), this);
    ctx.mirror.addIdleClient (this);

    int choices = 0;
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&handle.param()))
        choices = choice->choices.size();
    ctx.registry.add ({ paramId, ctx.registry.page(), ctx.registry.part(), placement, controlType, captions, choices, this });

    setHelp (*this, paramId, label, ctx.help);
    setTitle (partPrefix (part) + label);
    setWantsKeyboardFocus (true);
    setComponentID (paramId);
}

BoundComponent::~BoundComponent()
{
    markLayout.reset();
    markHover.reset();
    ctx.mirror.unsubscribe (this);
    ctx.mirror.removeIdleClient (this);
}

void BoundComponent::setInactive (bool shouldBeInactive)
{
    if (inactive == shouldBeInactive)
        return;
    inactive = shouldBeInactive;
    auto description = getDescription().upToFirstOccurrenceOf (" (no effect in this mode)", false, false);
    setDescription (inactive ? description + " (no effect in this mode)" : description);
    refresh();
}

void BoundComponent::setOverrideMark (const juce::String& caption, const juce::String& badge, const juce::String& shortBadge, const juce::String& helpId)
{
    if (overrideMarked && caption == overrideCaption && badge == overrideBadge && shortBadge == overrideShortBadge && helpId == overrideHelpId)
        return;
    overrideMarked = true;
    overrideCaption = caption;
    overrideBadge = badge;
    overrideShortBadge = shortBadge;
    overrideHelpId = helpId;
    if (markLayout == nullptr)
        markLayout = std::make_unique<MarkLayout> (*this);
    if (helpId.isNotEmpty())
    {
        if (markHover == nullptr)
        {
            markHover = std::make_unique<MarkHover> (*this);
            addChildComponent (*markHover);
        }
        markHover->getProperties().set (helpIdProperty(), helpId);
        markHover->getProperties().set (helpLabelProperty(), badge.isNotEmpty() ? badge.substring (0, 1) + badge.substring (1).toLowerCase() : label);
    }
    else if (markHover != nullptr)
        markHover->setVisible (false);
    layoutOverrideMark();
    describeOverrideMark();
    repaint();
}

void BoundComponent::clearOverrideMark()
{
    if (! overrideMarked)
        return;
    overrideMarked = false;
    overrideCaption.clear();
    overrideBadge.clear();
    overrideShortBadge.clear();
    overrideHelpId.clear();
    drawnBadge.clear();
    markBadgeArea = {};
    markBadgeText.clear();
    if (markHover != nullptr)
        markHover->setVisible (false);
    describeOverrideMark();
    repaint();
}

void BoundComponent::describeOverrideMark()
{
    // Description = help text [+ " (" mark ")"] [+ inactive suffix]: the suffix applied last time is cut off and the new one added,
    // so setInactive (which cuts at its own suffix) keeps the mark.
    auto d = getDescription();
    if (inactive && d.endsWith (kInactiveSuffix))
        d = d.dropLastCharacters (kInactiveSuffix.length());
    if (appliedMarkSuffix.isNotEmpty() && d.endsWith (appliedMarkSuffix))
        d = d.dropLastCharacters (appliedMarkSuffix.length());
    appliedMarkSuffix.clear();
    if (overrideMarked)
    {
        juce::String help;
        if (overrideHelpId.isNotEmpty())
            if (const auto* text = ctx.help.find (overrideHelpId.toStdString()))
                help = juce::String::fromUTF8 (text->c_str());
        appliedMarkSuffix << " (" << overrideCaption << (help.isNotEmpty() ? ". " + help : juce::String()) << ")";
        d << appliedMarkSuffix;
    }
    if (inactive)
        d << kInactiveSuffix;
    setDescription (d);
}

juce::Rectangle<float> BoundComponent::overrideBadgeSpace() const
{
    const auto r = getLocalBounds().toFloat();
    const bool labelRow = controlKind == "Slider" || controlKind == "SegmentedSwitch";
    if (controlKind == "Toggle" || (labelRow && (label.isEmpty() || r.getHeight() < static_cast<float> (metrics::kLabelRow) * 2.0f)))
        return {}; // no label row: the page shows the badge outside the control
    if (! labelRow)
        return r.withHeight (juce::jmin (16.0f, r.getHeight()));
    // after the label's text, left of the widest value text a slider can show (the text at five places of its range and now:
    // the badge never moves while the value changes)
    const float left = PreparedText::widthOf (label, ctx.theme.fonts().text) + 6.0f;
    float valueW = 0.0f;
    if (controlKind == "Slider")
    {
        const auto& font = ctx.theme.fonts().textBold;
        for (const float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            valueW = juce::jmax (valueW, PreparedText::widthOf (handle.textFor (v), font));
        valueW = juce::jmax (valueW, PreparedText::widthOf (drawnString, font)) + 8.0f;
    }
    const float right = r.getWidth() - valueW;
    return right > left ? juce::Rectangle<float> (left, 0.0f, right - left, static_cast<float> (metrics::kLabelRow)) : juce::Rectangle<float>();
}

void BoundComponent::layoutOverrideMark()
{
    if (! overrideMarked)
        return;
    const auto space = overrideBadgeSpace();
    const auto& badgeFont = ctx.theme.fonts().badgeBold;
    const bool labelRow = controlKind == "Slider" || controlKind == "SegmentedSwitch";
    drawnBadge.clear();
    markBadgeArea = {};
    for (const auto* candidate : { &overrideBadge, &overrideShortBadge })
    {
        if (candidate->isEmpty() || space.isEmpty())
            continue;
        const float w = PreparedText::widthOf (*candidate, badgeFont) + 10.0f;
        if (w > space.getWidth())
            continue;
        const float h = juce::jmin (14.0f, space.getHeight());
        markBadgeArea = { labelRow ? space.getX() : space.getRight() - w, space.getCentreY() - h * 0.5f, w, h };
        drawnBadge = *candidate;
        break;
    }
    if (drawnBadge.isNotEmpty())
        markBadgeText.setLine (drawnBadge, badgeFont, markBadgeArea, juce::Justification::centred);
    else
        markBadgeText.clear();
    if (markHover != nullptr)
    {
        markHover->setBounds (markBadgeArea.getSmallestIntegerContainer());
        markHover->setVisible (overrideHelpId.isNotEmpty() && drawnBadge.isNotEmpty());
    }
}

void BoundComponent::paintOverChildren (juce::Graphics& g)
{
    if (! overrideMarked || drawnBadge.isEmpty())
        return;
    // outlined in the control's accent (not a warning fill: the mark is information, not an error)
    const auto c = inactive ? accent().withAlpha (metrics::kInactiveAlpha) : accent();
    g.setColour (colour (Tok::BgPanel));
    g.fillRoundedRectangle (markBadgeArea, markBadgeArea.getHeight() * 0.5f);
    g.setColour (c);
    g.drawRoundedRectangle (markBadgeArea.reduced (0.5f), markBadgeArea.getHeight() * 0.5f, 1.0f);
    markBadgeText.draw (g);
}

void BoundComponent::addTextDependency (int paramIndex)
{
    jassert (paramIndex >= 0 && paramIndex != handle.getIndex());
    if (paramIndex < 0 || paramIndex == handle.getIndex()
        || std::find (textDependencies.begin(), textDependencies.end(), paramIndex) != textDependencies.end())
        return;
    textDependencies.push_back (paramIndex);
    ctx.mirror.subscribe (paramIndex, this);
}

void BoundComponent::setAccent (juce::Colour c)
{
    accentColour = c;
    repaint();
}

float BoundComponent::shownValue() const
{
    return ctx.mirror.value (handle.getIndex());
}

void BoundComponent::refresh()
{
    drawn = shownValue();
    drawnString = handle.textFor (drawn);
    valueChanged();
}

bool BoundComponent::showsMirroredValue (juce::String& why) const
{
    // What is drawn (prepared at the last notification), not a fresh read of the mirror.
    const float mirrored = ctx.mirror.value (handle.getIndex());
    if (! model::sameBits (drawn, mirrored))
    {
        why << getComponentID() << ": draws " << drawn << ", parameter " << mirrored;
        return false;
    }
    const auto text = handle.textFor (mirrored);
    if (drawnString != text)
    {
        why << getComponentID() << ": text " << drawnString << " vs " << text;
        return false;
    }
    return true;
}

void BoundComponent::mirrorChanged (int index, bool valueChanged)
{
    // A text dependency (addTextDependency): refreshed when its value changed, not on the ticks in which the mirror
    // only fades that parameter's external-change marker (ParamMirror::tick notifies those with valueChanged false).
    // The marker drawn here stays this control's own parameter's.
    if (index != handle.getIndex() && std::find (textDependencies.begin(), textDependencies.end(), index) != textDependencies.end())
    {
        if (valueChanged)
            refresh();
        return;
    }
    markerAlpha = ctx.mirror.markerAlpha (handle.getIndex(), ctx.mirror.lastTickTime());
    refresh();
}

void BoundComponent::mirrorIdle (double nowMs)
{
    idle (nowMs);
}

void BoundComponent::typed (float normalised)
{
    model::writeOnce (handle, normalised);
    refresh();
}

void BoundComponent::showContextMenu()
{
    juce::PopupMenu menu;
    std::unique_ptr<juce::HostProvidedContextMenu> hostMenu;
    if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto* host = editor->getHostContext())
            hostMenu = host->getContextMenuForParameter (&handle.param());
    menu.addItem (1, "Reset to default");
    menu.addItem (2, "Type a value...");
    if (hostMenu != nullptr)
    {
        menu.addSeparator();
        menu.addSectionHeader ("Host");
        auto hostItems = hostMenu->getEquivalentPopupMenu();
        menu.addSubMenu ("Host", hostItems);
    }
    juce::Component::SafePointer<BoundComponent> self (this);
    std::shared_ptr<juce::HostProvidedContextMenu> keepHost (std::move (hostMenu));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [self, keepHost] (int result) {
        if (self == nullptr || result == 0)
            return;
        if (result == 1)
            self->typed (self->handle.defaultValue());
        else if (result == 2)
            self->showTypedEntry (self->getLocalBounds());
    });
}

void BoundComponent::showTypedEntry (juce::Rectangle<int> where)
{
    entry = std::make_unique<juce::TextEditor>();
    entry->setFont (ctx.theme.font (metrics::kText));
    entry->setText (shownText(), false);
    entry->selectAll();
    entry->setBounds (where.withSizeKeepingCentre (juce::jmax (where.getWidth(), 80), juce::jmin (where.getHeight(), 24)));
    entry->setTitle ("Type a value for " + getTitle());
    juce::Component::SafePointer<BoundComponent> self (this);
    entry->onReturnKey = [self] {
        if (self == nullptr || self->entry == nullptr)
            return;
        float v = 0.0f;
        if (self->handle.parse (self->entry->getText(), v))
            self->typed (v); // unreadable text changes nothing
        juce::MessageManager::callAsync ([self] { if (self != nullptr) self->closeTypedEntry(); });
    };
    entry->onEscapeKey = [self] {
        juce::MessageManager::callAsync ([self] { if (self != nullptr) self->closeTypedEntry(); });
    };
    entry->onFocusLost = entry->onEscapeKey;
    addAndMakeVisible (*entry);
    entry->grabKeyboardFocus();
}

void BoundComponent::closeTypedEntry()
{
    // Removing a focused field hands the focus to this control. One whose click gives it no focus (it uses the space bar,
    // or its buttons do) must not get it that way either.
    if (entry != nullptr && entry->hasKeyboardFocus (true)
        && (! getWantsKeyboardFocus() || ! getMouseClickGrabsKeyboardFocus()))
        focusSurfaceOf (*this);
    entry.reset();
}

void drawExternalMarker (juce::Graphics& g, juce::Rectangle<float> thumb, juce::Rectangle<float> badge, float alpha, const Theme& theme,
                         bool round)
{
    if (alpha <= 0.0f)
        return;
    // A dashed outline in the marker colour: never the focus ring's solid white.
    juce::Path outline, dashed;
    if (round)
        outline.addEllipse (thumb.expanded (1.5f));
    else
        outline.addRoundedRectangle (thumb, 3.0f);
    const float dashes[] { 3.0f, 2.5f };
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
    g.setColour (colour (Tok::Marker).withAlpha (alpha));
    g.fillPath (dashed);
    if (! badge.isEmpty())
    {
        g.setColour (colour (Tok::Marker).withAlpha (alpha));
        g.fillRoundedRectangle (badge, badge.getHeight() * 0.5f);
        g.setColour (colour (Tok::TextOnAccent).withAlpha (alpha));
        g.setFont (theme.fonts().badgeBold);
        g.drawText ("AUTO", badge, juce::Justification::centred, false);
    }
}
} // namespace vs::ui
