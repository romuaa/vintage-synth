#include "common/ui/frame/EditorFrame.h"

#include "common/ui/ClickFocus.h"

namespace vs::ui
{
namespace
{
using namespace metrics;
constexpr int kPopoverW = 300, kPopoverH = 196;
} // namespace

// ---- OutputPopover ----

OutputPopover::OutputPopover (UiContext& ctx)
    : fonts (ctx.theme),
      headerFont (ctx.theme.font (kTextHeader, true)),
      limiter (ctx, "master.limiter", "Limiter", -1),
      ceiling (ctx, "master.limiter.ceiling", "Ceiling", -1)
{
    setTitle ("Output settings");
    addAndMakeVisible (limiter);
    addAndMakeVisible (ceiling);
    setWantsKeyboardFocus (true);
}

void OutputPopover::setReduction (float gainMin)
{
    const float db = gainMin < 1.0f && gainMin > 0.0f ? -juce::Decibels::gainToDecibels (gainMin) : 0.0f;
    if (std::abs (db - reduction) >= 0.25f || (db <= 0.0f) != (reduction <= 0.0f))
    {
        reduction = db;
        repaint();
    }
}

void OutputPopover::resized()
{
    auto r = getLocalBounds().reduced (kPad);
    r.removeFromTop (24);
    limiter.setBounds (r.removeFromTop (kLabelRow + kSegment));
    r.removeFromTop (10);
    ceiling.setBounds (r.removeFromTop (42));
}

void OutputPopover::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colour (Tok::BgPanel));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (colour (Tok::BgTrack));
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    auto inner = r.reduced (static_cast<float> (kPad));
    g.setColour (colour (Tok::TextPrimary));
    g.setFont (headerFont);
    g.drawText (outputText, inner.removeFromTop (20.0f), juce::Justification::centredLeft, false);
    // Reduction meter 0 ... 12 dB at the bottom.
    auto meterArea = inner.removeFromBottom (30.0f);
    g.setFont (fonts.small);
    g.setColour (colour (Tok::TextSecondary));
    g.drawText (reductionText, meterArea.removeFromTop (14.0f), juce::Justification::centredLeft, false);
    auto bar = meterArea.reduced (0.0f, 3.0f);
    g.setColour (colour (Tok::BgTrack));
    g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (colour (Tok::Warn));
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, reduction / 12.0f)), 2.0f);
}

bool OutputPopover::keyPressed (const juce::KeyPress& k)
{
    if (k.getKeyCode() == juce::KeyPress::escapeKey && onClose)
    {
        onClose();
        return true;
    }
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> OutputPopover::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::dialogWindow);
}

// ---- LIMIT chip: shows the limiter state and opens the popover; writes nothing ----

class EditorFrame::LimitChip final : public juce::Component
{
public:
    LimitChip (EditorFrame& f) : frame (f)
    {
        setTitle ("Limiter (opens the output settings)");
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
        getProperties().set (helpIdProperty(), "ui.output");
        getProperties().set (helpLabelProperty(), "Output");
        setComponentID ("ui.limit");
    }
    void setOn (bool shouldBeOn)
    {
        if (on != shouldBeOn)
        {
            on = shouldBeOn;
            repaint();
        }
    }
    bool isOn() const noexcept { return on; }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto acc = colour (Tok::AccentGlobal);
        g.setColour (colour (Tok::BgWindow));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (acc);
        g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
        auto dot = r.removeFromLeft (r.getHeight()).withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (on ? colour (Tok::AccentGlobal) : colour (Tok::TextDisabled));
        g.fillEllipse (dot);
        g.setColour (on ? colour (Tok::TextPrimary) : colour (Tok::TextDisabled));
        g.setFont (frame.fonts.smallBold);
        g.drawText (on ? limitText : limitOffText, r, juce::Justification::centredLeft, false);
        if (hasKeyboardFocus (false))
            drawFocusRing (g, r, r.getHeight() * 0.5f);
    }
    void mouseDown (const juce::MouseEvent&) override
    {
        focusSurfaceOf (*this);
        frame.openOutputPopover();
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() != juce::KeyPress::returnKey && k.getKeyCode() != juce::KeyPress::spaceKey)
            return false;
        frame.openOutputPopover();
        return true;
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        juce::AccessibilityActions a;
        a.addAction (juce::AccessibilityActionType::press, [this] { frame.openOutputPopover(); });
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::button, std::move (a));
    }

private:
    EditorFrame& frame;
    const juce::String limitText { "LIMIT" }, limitOffText { "LIMIT OFF" };
    bool on = true;
};

/** Covers the frame behind the popover: a click outside closes it. Behind a dialog (`dims`) it darkens the
    frame and swallows clicks: a dialog is closed only by its own buttons or Esc. */
class EditorFrame::Scrim final : public juce::Component
{
public:
    Scrim (EditorFrame& f, bool dimsFrame) : frame (f), dims (dimsFrame) { setAccessible (false); }
    void mouseDown (const juce::MouseEvent&) override
    {
        if (! dims)
            frame.closeOutputPopover();
    }
    void paint (juce::Graphics& g) override
    {
        if (dims)
            g.fillAll (colour (Tok::BgWindow).withAlpha (0.6f));
    }

private:
    EditorFrame& frame;
    const bool dims;
};

/** Ends the help line's timed message. */
class EditorFrame::MessageTimer final : public juce::Timer
{
public:
    explicit MessageTimer (EditorFrame& f) : frame (f) {}
    void timerCallback() override
    {
        stopTimer();
        frame.endMessage();
    }

private:
    EditorFrame& frame;
};

/** Tells the frame of every key press. A press of the mouse reaches the frame from every child (addMouseListener); a key
    goes to the focused component only, and up from there until one uses it, so the watch is a listener of each of them. */
class EditorFrame::KeyWatch final : public juce::KeyListener
{
public:
    explicit KeyWatch (EditorFrame& f) : frame (f) {}
    using juce::KeyListener::keyPressed;
    bool keyPressed (const juce::KeyPress& k, juce::Component*) override { return frame.keySeen (k); }

private:
    EditorFrame& frame;
};

// ---- EditorFrame ----

EditorFrame::EditorFrame (UiContext& c, std::vector<Page> p, juce::Component& preset, const ProductName& product)
    : ctx (c),
      fonts (c.theme),
      editingFont (c.theme.font (kTextEditing, true)),
      pages (std::move (p)),
      presetArea (preset),
      partSwitch (c.theme),
      rail (c.theme,
            [this] {
                std::vector<PageRail::Page> list;
                for (const auto& pg : pages)
                    list.push_back ({ pg.title, pg.icon });
                return list;
            }()),
      productBlock (c.theme, product),
      meter (c.theme),
      master (c, "master.volume", "Master", -1),
      helpLine (c.theme),
      bubble (c.theme),
      popover (c)
{
    setTitle ("Editor");
    limitChip = std::make_unique<LimitChip> (*this);
    scrim = std::make_unique<Scrim> (*this, false);
    dialogScrim = std::make_unique<Scrim> (*this, true);
    messageTimer = std::make_unique<MessageTimer> (*this);
    announce = [] (const juce::String& t) { juce::AccessibilityHandler::postAnnouncement (t, juce::AccessibilityHandler::AnnouncementPriority::high); };

    for (auto* comp : std::initializer_list<juce::Component*> { &rail, &productBlock, &partSwitch, &presetArea, &meter, &master, limitChip.get(), &chevron,
                                                                 &sizeButton, &helpLine })
        addAndMakeVisible (*comp);
    addChildComponent (*scrim);
    addChildComponent (popover);
    addChildComponent (*dialogScrim);
    addChildComponent (bubble);

    partSwitch.onPartChosen = [this] (int chosen) {
        if (onPartChosen)
            onPartChosen (chosen);
    };
    rail.onPageChosen = [this] (int i) {
        if (onPageChosen)
            onPageChosen (i);
    };
    meter.onClick = [this] { openOutputPopover(); };
    chevron.setTitle ("Output settings");
    chevron.onClick = [this] { isOutputPopoverOpen() ? closeOutputPopover() : openOutputPopover(); };
    chevron.getProperties().set (helpIdProperty(), "ui.output");
    chevron.getProperties().set (helpLabelProperty(), "Output");
    sizeButton.setTitle ("Window size");
    sizeButton.onClick = [this] {
        if (onSizeMenu)
            onSizeMenu();
    };
    sizeButton.getProperties().set (helpIdProperty(), "ui.size");
    sizeButton.getProperties().set (helpLabelProperty(), "Size");
    partSwitch.getProperties().set (helpIdProperty(), "ui.part");
    partSwitch.getProperties().set (helpLabelProperty(), "Edited part");
    presetArea.getProperties().set (helpIdProperty(), "ui.preset");
    presetArea.getProperties().set (helpLabelProperty(), "Program");
    popover.onClose = [this] { closeOutputPopover(); };

    limiterIndex = ctx.mirror.indexOf ("master.limiter");
    if (limiterIndex >= 0)
    {
        ctx.mirror.subscribe (limiterIndex, this);
        limitChip->setOn (model::stepIndex (ctx.mirror.value (limiterIndex), 2) == 1);
    }

    // Keyboard and screen-reader order (9.2.5): rail, top bar, page content, help, popover.
    int order = 1;
    for (auto* comp : std::initializer_list<juce::Component*> { &rail, &partSwitch, &presetArea, &meter, &master, limitChip.get(), &chevron,
                                                                 &sizeButton })
        comp->setExplicitFocusOrder (order++);
    firstPageFocusOrder = order;
    helpLine.setExplicitFocusOrder (order + 1);
    productBlock.setExplicitFocusOrder (order + 2); // static text: read after the help line, not a Tab stop
    popover.setExplicitFocusOrder (order + 3);

    addMouseListener (this, true); // hover help for every child
    keyWatch = std::make_unique<KeyWatch> (*this);
    watchKeys (*this);
    juce::Desktop::getInstance().addFocusChangeListener (this);
    setSize (kDesignWidth, kDesignHeight); // last: resized() places every child
}

EditorFrame::~EditorFrame()
{
    stopTimer();
    messageTimer->stopTimer();
    if (dialog != nullptr)
        removeChildComponent (dialog.get());
    unwatchKeys (*this); // the preset area and the pages may live longer
    if (watchedParent != nullptr)
        watchedParent->removeKeyListener (keyWatch.get());
    juce::Desktop::getInstance().removeFocusChangeListener (this);
    removeMouseListener (this);
    ctx.mirror.unsubscribe (this);
}

juce::Rectangle<int> EditorFrame::pageArea() const
{
    return { kRail, kTopBar, kDesignWidth - kRail, kDesignHeight - kTopBar - kHelpLine };
}

void EditorFrame::resized()
{
    // Fixed logical layout (9.2.4): the editor scales this whole component.
    rail.setBounds (0, kTopBar, kRail, kDesignHeight - kTopBar - kHelpLine);
    helpLine.setBounds (0, kDesignHeight - kHelpLine, kDesignWidth, kHelpLine);
    // The name block: the bottom of the rail, one gutter above the help line, inside the rail's gutters (9.3.8).
    productBlock.setBounds (kGutter, kDesignHeight - kHelpLine - kGutter - ProductBlock::kHeight, kRail - 2 * kGutter, ProductBlock::kHeight);
    partSwitch.setBounds (kGutter, 8, 200, 32);
    presetArea.setBounds (396, 8, 510, 32);
    meter.setBounds (918, 6, 96, 36);
    master.setBounds (1024, 6, 150, 36);
    limitChip->setBounds (1184, 10, 70, 28);
    chevron.setBounds (1258, 10, 26, 28);
    sizeButton.setBounds (1290, 10, 58, 28);
    scrim->setBounds (getLocalBounds());
    dialogScrim->setBounds (getLocalBounds().withTrimmedBottom (kHelpLine)); // the help line stays readable: it explains the dialog
    popover.setBounds (kDesignWidth - kGutter - kPopoverW, kTopBar + 4, kPopoverW, kPopoverH);
    for (auto& e : pageComponents)
        e.component->setBounds (pageArea());
}

bool EditorFrame::isPartPage() const
{
    return page >= 0 && static_cast<size_t> (page) < pages.size() && pages[static_cast<size_t> (page)].partPage;
}

void EditorFrame::addPageComponent (int pageIndex, int partIndex, juce::Component& comp)
{
    pageComponents.push_back ({ pageIndex, partIndex, &comp });
    comp.setExplicitFocusOrder (firstPageFocusOrder);
    addChildComponent (comp);
    watchKeys (comp);
    comp.setBounds (pageArea());
    // Overlays stay above the pages.
    scrim->toFront (false);
    popover.toFront (false);
    dialogScrim->toFront (false);
    if (dialog != nullptr)
        dialog->toFront (false);
    bubble.toFront (false);
}

juce::Component* EditorFrame::currentPageComponent() const
{
    const bool partPage = isPartPage();
    for (const auto& e : pageComponents)
        if (e.page == page && (! partPage || e.part == part))
            return e.component;
    return nullptr;
}

void EditorFrame::showPage (int pageIndex, int partIndex)
{
    page = juce::jlimit (0, static_cast<int> (pages.size()) - 1, pageIndex);
    part = partIndex == 1 ? 1 : 0;
    auto* shown = currentPageComponent();
    for (auto& e : pageComponents)
    {
        // A page that goes away ends its open gestures first (keyboard page switch mid-drag,
        // a session restore changing the page).
        if (e.component != shown && e.component->isVisible())
            if (auto* content = dynamic_cast<InteractiveContent*> (e.component))
                content->cancelInteraction();
        // Hiding what has the focus would hand it to the first control of the frame, a page button that uses the space bar.
        if (e.component != shown && e.component->hasKeyboardFocus (true))
            focusSurfaceOf (*e.component);
        e.component->setVisible (e.component == shown);
    }
    partSwitch.setPart (part);
    if (! isPartPage() && partSwitch.hasKeyboardFocus (false))
        focusSurfaceOf (partSwitch);
    partSwitch.setVisible (isPartPage());
    rail.setCurrent (page, isPartPage() ? part : -1);
    helpLine.setBanner (isPartPage() ? banner : juce::String());
    bubble.setVisible (false);
    if (! messageStays())
        showHint();
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::structureChanged);
    repaint();
}

void EditorFrame::setBanner (const juce::String& text)
{
    banner = text;
    helpLine.setBanner (isPartPage() ? banner : juce::String());
}

void EditorFrame::updateMeters (float peakLeft, float peakRight, float limiterGainMin, double nowMs)
{
    meter.update (peakLeft, peakRight, nowMs);
    popover.setReduction (limiterGainMin);
}

void EditorFrame::openOutputPopover()
{
    scrim->setVisible (true);
    popover.setVisible (true);
    scrim->toFront (false);
    popover.toFront (true);
}

void EditorFrame::closeOutputPopover()
{
    if (popover.hasKeyboardFocus (true))
        focusSurfaceOf (popover); // as in showPage
    popover.setVisible (false);
    scrim->setVisible (false);
}

void EditorFrame::openDialog (std::unique_ptr<juce::Component> d, juce::Component* returnFocusTo)
{
    // Opened with a key, its first control gets the focus. Opened by a press, the window itself does: its first control is
    // the name field, which would take the space bar and every other key from the host (ClickFocus.h). A window opened again after a failed save (R29) follows
    // the input that saved, the last one before it.
    closeDialog();
    closeOutputPopover();
    closedDialog.reset(); // the one closed before: nothing of it runs any more
    dialog = std::move (d);
    returnFocus = returnFocusTo;
    dialogScrim->setVisible (true);
    dialogScrim->toFront (false);
    // Centred over the editor, below the top bar (docs/ui/wireframes/save/05-...).
    dialog->setTopLeftPosition ((kDesignWidth - dialog->getWidth()) / 2, kTopBar + 64);
    dialog->setExplicitFocusOrder (popover.getExplicitFocusOrder() + 1);
    addAndMakeVisible (*dialog);
    watchKeys (*dialog);
    bubble.setVisible (false);
    bubble.toFront (false);
    dialog->toFront (! lastInputWasPress);
    if (lastInputWasPress)
        focusSurface (*dialog);
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::structureChanged);
}

void EditorFrame::closeDialog()
{
    if (dialog == nullptr)
        return;
    if (dialog->hasKeyboardFocus (true))
        focusSurfaceOf (*dialog); // as in showPage; `returnFocus` takes it from there
    dialog->setVisible (false);
    removeChildComponent (dialog.get());
    closedDialog = std::move (dialog);
    dialogScrim->setVisible (false);
    focusReturnedTo = returnFocus;
    if (auto* c = returnFocus.getComponent(); c != nullptr && c->isShowing())
        c->grabKeyboardFocus();
    returnFocus = nullptr;
    if (auto* h = getAccessibilityHandler())
        h->notifyAccessibilityEvent (juce::AccessibilityEvent::structureChanged);
}

void EditorFrame::showMessage (const juce::String& text, int ms, model::MessageKind kind)
{
    queuedMessages.clear();
    bubble.setVisible (false);
    stopTimer(); // no help bubble over the message
    helpLine.showMessage (text, model::messageLabel (kind));
    shownKind = kind;
    messageTimer->startTimer (juce::jmax (1, ms));
    // A result is heard when it appears: what was saved (the sentence says so), or that nothing was.
    if (announce && kind == model::MessageKind::Saved)
        announce (text);
    else if (announce && kind == model::MessageKind::NotSaved)
        announce (juce::String (model::messageLabel (kind)) + ": " + text);
}

void EditorFrame::queueMessage (const juce::String& text, int ms, model::MessageKind kind)
{
    if (! helpLine.isMessage())
    {
        showMessage (text, ms, kind);
        return;
    }
    queuedMessages.push_back ({ text, ms, kind });
}

bool EditorFrame::messageFits (const juce::String& text, model::MessageKind kind) const
{
    return helpLine.messageFits (text, model::messageLabel (kind));
}

void EditorFrame::showQueuedMessage()
{
    auto next = std::move (queuedMessages.front());
    queuedMessages.erase (queuedMessages.begin());
    auto rest = std::move (queuedMessages); // showMessage drops the queue: the rest comes back after it
    showMessage (next.text, next.ms, next.kind);
    queuedMessages = std::move (rest);
}

juce::Timer& EditorFrame::getMessageTimer() noexcept { return *messageTimer; }

int EditorFrame::messageMilliseconds() const noexcept
{
    return messageTimer->isTimerRunning() ? messageTimer->getTimerInterval() : 0;
}

void EditorFrame::endMessage()
{
    messageTimer->stopTimer();
    if (! helpLine.isMessage())
        return;
    if (! queuedMessages.empty())
    {
        showQueuedMessage(); // R26: the warning follows its confirmation, for its own time
        return;
    }
    auto* source = hovered.getComponent();
    hovered = nullptr;
    hoveredLabel.clear();
    if (source == nullptr)
        showHint(); // nothing hovered: the page hint
    else
        hoverHelp (source); // that control's help again
}

void EditorFrame::mirrorChanged (int index, bool)
{
    if (index == limiterIndex)
        limitChip->setOn (model::stepIndex (ctx.mirror.value (limiterIndex), 2) == 1);
}

void EditorFrame::paint (juce::Graphics& g)
{
    g.fillAll (colour (Tok::BgWindow));
    const bool partPage = isPartPage();
    const int tintPart = partPage ? part : -1;

    // Top bar in the part tint on part pages.
    g.setColour (partPage ? tintFor (tintPart) : colour (Tok::BgPanel));
    g.fillRect (0, 0, kDesignWidth, kTopBar);

    auto text = juce::Rectangle<float> (224.0f, 8.0f, 164.0f, 32.0f);
    if (partPage)
    {
        g.setColour (accentFor (part));
        g.setFont (editingFont);
        g.drawText (part == 0 ? editingLower : editingUpper, text, juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (colour (Tok::TextPrimary));
        g.setFont (fonts.textBold);
        g.drawText (showingWhole, juce::Rectangle<float> (kGutter, 8.0f, 200.0f, 32.0f), juce::Justification::centredLeft, true);
        for (int p = 0; p < 2; ++p)
        {
            auto chip = juce::Rectangle<float> (224.0f + 74.0f * static_cast<float> (p), 14.0f, 68.0f, 20.0f);
            g.setColour (accentFor (p));
            g.fillRoundedRectangle (chip, 10.0f);
            g.setColour (colour (Tok::TextOnAccent));
            g.setFont (fonts.smallBold);
            g.drawText (p == 0 ? lowerText : upperText, chip, juce::Justification::centred, false);
        }
    }
}

void EditorFrame::paintOverChildren (juce::Graphics& g)
{
    // Frame line in the edited part's colour (part pages), and the banner.
    const bool partPage = isPartPage();
    g.setColour (partPage ? accentFor (part) : colour (Tok::BgTrack));
    g.fillRect (0, kTopBar - 2, kDesignWidth, 2);
    g.drawRect (getLocalBounds().withTrimmedBottom (kHelpLine), partPage ? 2 : 1);
}

// ---- Help: hover and focus ----

juce::Component* EditorFrame::helpSourceAt (juce::Component* c) const
{
    for (auto* p = c; p != nullptr && p != this; p = p->getParentComponent())
        if (p->getProperties().contains (helpIdProperty()))
            return p;
    return nullptr;
}

void EditorFrame::hoverHelp (juce::Component* c)
{
    auto* source = helpSourceAt (c);
    // A control may change its label while it stays the hovered one (the category chips name the chip under the pointer).
    const auto label = source != nullptr ? source->getProperties()[helpLabelProperty()].toString() : juce::String();
    if (source == hovered.getComponent() && label == hoveredLabel)
        return;
    hovered = source;
    hoveredLabel = label;
    bubble.setVisible (false);
    stopTimer();
    if (messageStays())
        return; // endMessage shows this control's help after it
    messageTimer->stopTimer(); // another control: its help replaces a message (R13)
    if (helpLine.isMessage() && ! queuedMessages.empty())
    {
        showQueuedMessage(); // the confirmation ends, the warning behind it (R26) is the important part and is shown
        return;
    }
    if (source == nullptr)
    {
        showHint();
        return;
    }
    const auto id = source->getProperties()[helpIdProperty()].toString();
    const auto* text = ctx.help.find (id.toStdString());
    helpLine.show (label, text != nullptr ? juce::String::fromUTF8 (text->c_str()) : juce::String());
    startTimer (kBubbleDelayMs);
}

bool EditorFrame::messageStays() const
{
    return helpLine.isMessage() && shownKind != model::MessageKind::Note && messageTimer->isTimerRunning();
}

void EditorFrame::showHint()
{
    if (page >= 0 && static_cast<size_t> (page) < pages.size())
        helpLine.showHint (pages[static_cast<size_t> (page)].hint);
}

void EditorFrame::timerCallback()
{
    stopTimer();
    auto* source = hovered.getComponent();
    if (source == nullptr || ! source->isShowing() || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        return;
    const auto id = source->getProperties()[helpIdProperty()].toString();
    if (const auto* text = ctx.help.find (id.toStdString()))
        bubble.showFor (juce::String::fromUTF8 (text->c_str()), getLocalArea (source, source->getLocalBounds()), getLocalBounds().reduced (4));
}

void EditorFrame::mouseMove (const juce::MouseEvent& e)
{
    hoverHelp (e.eventComponent);
}

void EditorFrame::mouseEnter (const juce::MouseEvent& e)
{
    hoverHelp (e.eventComponent);
}

void EditorFrame::mouseExit (const juce::MouseEvent& e)
{
    if (e.eventComponent == this && ! getLocalBounds().contains (e.getEventRelativeTo (this).getPosition()))
        hoverHelp (nullptr);
}

void EditorFrame::mouseDown (const juce::MouseEvent&)
{
    lastInputWasPress = true;
    // Hidden while dragging.
    stopTimer();
    bubble.setVisible (false);
}

void EditorFrame::globalFocusChanged (juce::Component* focused)
{
    if (focused != nullptr && isParentOf (focused))
        hoverHelp (focused);
}

// ---- Keys ----

void EditorFrame::watchKeys (juce::Component& root)
{
    root.addKeyListener (keyWatch.get());
    for (auto* child : root.getChildren())
        watchKeys (*child);
}

void EditorFrame::unwatchKeys (juce::Component& root)
{
    root.removeKeyListener (keyWatch.get());
    for (auto* child : root.getChildren())
        unwatchKeys (*child);
}

void EditorFrame::parentHierarchyChanged()
{
    auto* parent = getParentComponent();
    if (parent == watchedParent.getComponent())
        return;
    if (watchedParent != nullptr)
        watchedParent->removeKeyListener (keyWatch.get());
    watchedParent = parent;
    if (parent != nullptr)
        parent->addKeyListener (keyWatch.get());
}

bool EditorFrame::keySeen (const juce::KeyPress& k)
{
    lastInputWasPress = false;
    // The focus can be behind an open dialog: the plugin window got the system's focus after the dialog opened, or JUCE could
    // not give it back to what had it. Esc and Tab are the dialog's all the same.
    if (dialog != nullptr && ! dialog->hasKeyboardFocus (true)
        && (k.isKeyCode (juce::KeyPress::escapeKey) || k.isKeyCode (juce::KeyPress::tabKey)))
        return dialog->keyPressed (k);
    return false;
}
} // namespace vs::ui
