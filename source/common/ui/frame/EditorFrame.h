#pragma once

// The editor frame (docs/architecture.md 9.2.2, 9.3.8, 9.2.4): a fixed logical canvas of
// 1360 x 784 px (scaled as a whole by the editor), with the top bar (part switch, "Editing: ..."
// or "Showing: whole instrument", the preset area, output meter, Master slider, LIMIT chip and
// output chevron, Size menu), the page rail, the page area, the help line and the hover bubble,
// and the output popover. The frame writes exactly three parameters: master.volume (top bar) and
// master.limiter / master.limiter.ceiling (popover). Everything is laid out from the grid, never
// from measured text.

#include "common/ui/controls/SegmentedSwitch.h"
#include "common/ui/controls/Slider.h"
#include "common/ui/frame/FrameParts.h"
#include "common/ui/models/SaveModel.h"

namespace vs::ui
{
/** The output popover: limiter Off/On, ceiling, gain-reduction meter 0-12 dB. */
class OutputPopover final : public juce::Component
{
public:
    explicit OutputPopover (UiContext& ctx);
    /** Smallest limiter gain since the last update (linear). */
    void setReduction (float gainMin);
    float reductionDb() const noexcept { return reduction; }
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    std::function<void()> onClose;
    SegmentedSwitch& limiterSwitch() noexcept { return limiter; }
    Slider& ceilingSlider() noexcept { return ceiling; }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    PaintFonts fonts;
    juce::Font headerFont; // made once: paint() allocates nothing (9.5)
    const juce::String outputText { "OUTPUT" }, reductionText { "Limiter reduction" };
    SegmentedSwitch limiter;
    Slider ceiling;
    float reduction = 0.0f;
};

class EditorFrame final : public juce::Component,
                          private juce::Timer,
                          private juce::FocusChangeListener,
                          private ParamMirror::Listener
{
public:
    struct Page
    {
        juce::String name;  // saved in the session ("sound")
        juce::String title; // shown ("Sound")
        PageIcon icon;
        bool partPage;      // shows the edited part's parameters
        juce::String hint;  // the help line's text while nothing is hovered
    };

    /** `presetArea`: the preset component shown in the top bar (owned by the caller). `product`: the name block
        at the bottom of the page rail (9.3.8); the caller makes it from getName() and its own version. */
    EditorFrame (UiContext& ctx, std::vector<Page> pages, juce::Component& presetArea, const ProductName& product);
    ~EditorFrame() override;

    /** Pages are added in the order of `pages` (owned by the caller), shown one at a time. */
    void addPageComponent (int pageIndex, int part, juce::Component& page);
    void showPage (int pageIndex, int part);
    int getPage() const noexcept { return page; }
    int getPart() const noexcept { return part; }
    /** The page component shown now. */
    juce::Component* currentPageComponent() const;

    std::function<void (int)> onPageChosen, onPartChosen;
    std::function<void()> onSizeMenu;

    /** A warning shown at the right of the help row while a part page is shown (empty: none). */
    void setBanner (const juce::String& text);
    juce::String getBanner() const { return banner; }

    /** Called by the editor's tick (at most 30 times per second): meters from the UI feed. */
    void updateMeters (float peakLeft, float peakRight, float limiterGainMin, double nowMs);

    /** Ends every open gesture of the frame's controls (editor closing). */
    void cancelInteraction()
    {
        master.cancelInteraction();
        popover.limiterSwitch().cancelInteraction();
        popover.ceilingSlider().cancelInteraction();
    }

    void openOutputPopover();
    void closeOutputPopover();
    bool isOutputPopoverOpen() const { return popover.isVisible(); }

    /** A timed message in the help line (docs/architecture.md 6b.6, R13): shown for `ms` milliseconds or until
        another control is hovered or focused, whichever comes first, after the label of its `kind`. A result, "SAVED" or
        "NOT SAVED", is not ended by a hover, a focus change or another page: it stays its whole time, and the hovered
        control's help follows it; it is announced to a screen reader when it appears. */
    void showMessage (const juce::String& text, int ms, model::MessageKind kind = model::MessageKind::Note);
    /** How a "SAVED" (the sentence) or "NOT SAVED" message is announced to a screen reader. Default:
        AccessibilityHandler::postAnnouncement (high priority). Tests install one that records the text. */
    void setAnnouncer (std::function<void (const juce::String&)> announcer) { announce = std::move (announcer); }
    /** A message that follows the one showing now (R26: the warning of R19 after its confirmation), for `ms` of its
        own; shown at once if no message is showing. A new showMessage drops what is queued. Hovering a control ends
        the message showing now (unless it is "SAVED" or "NOT SAVED") and the next one takes its place: the queued warning is
        never dropped by a hover. */
    void queueMessage (const juce::String& text, int ms, model::MessageKind kind = model::MessageKind::Note);
    /** True if `text` fits the help row whole after the label of `kind` (R26 made exact: measured before it is shown). */
    bool messageFits (const juce::String& text, model::MessageKind kind) const;
    /** Messages waiting behind the one showing (tests). */
    int queuedMessageCount() const noexcept { return static_cast<int> (queuedMessages.size()); }
    bool isShowingMessage() const noexcept { return helpLine.isMessage(); }
    /** How long the message shown now stays, as it asked (0: none): its timer's interval. */
    int messageMilliseconds() const noexcept;
    /** Ends the message (its timer does this; a test calls it to end a message without waiting): the next queued
        message is shown for its own time, else the help line shows the hovered control's help, or the page hint. */
    void endMessage();
    /** The timer that ends the message shown (tests run its callback instead of waiting: its interval is the time). */
    juce::Timer& getMessageTimer() noexcept;

    /** A dialog inside the editor window (the Save window), built like the output popover but modal: the frame
        behind it is dimmed and takes no clicks. One at a time (opening one closes the other and the popover). The
        dialog gets the keyboard focus: its first control when the last input was a key, the dialog itself when it was a
        press (its first control may use the space bar, ClickFocus.h). While it is open, Esc and Tab that arrive outside
        it (the plugin window got the system's focus back) go to its keyPressed(). closeDialog() gives it back to `returnFocusTo` if that is still there. A
        closed dialog is kept (hidden, not a child) until the next one opens or the frame goes, so it may close
        itself from inside one of its own callbacks. */
    void openDialog (std::unique_ptr<juce::Component> dialog, juce::Component* returnFocusTo);
    void closeDialog();
    juce::Component* getDialog() const noexcept { return dialog.get(); }
    bool isDialogOpen() const noexcept { return dialog != nullptr; }
    /** The control closeDialog() last gave the focus back to (tests). */
    juce::Component* lastFocusReturn() const noexcept { return focusReturnedTo.getComponent(); }

    HelpLine& getHelpLine() noexcept { return helpLine; }
    HelpBubble& getHelpBubble() noexcept { return bubble; }
    OutputMeter& getMeter() noexcept { return meter; }
    Slider& getMasterSlider() noexcept { return master; }
    OutputPopover& getPopover() noexcept { return popover; }
    PartSwitch& getPartSwitch() noexcept { return partSwitch; }
    PageRail& getRail() noexcept { return rail; }
    ProductBlock& getProductBlock() noexcept { return productBlock; }
    juce::Rectangle<int> pageArea() const;

    /** Help for a component (hover or focus): the help line now, the bubble after 600 ms. */
    void hoverHelp (juce::Component* c);
    /** A "SAVED" or "NOT SAVED" message is showing: it stays its whole time. */
    bool messageStays() const;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void parentHierarchyChanged() override;

    static constexpr int kBubbleDelayMs = 600;

private:
    class LimitChip;
    class Scrim;
    class MessageTimer;
    class KeyWatch;

    /** Sees every key press that reaches `root` or what is inside it now, before the component does. What is made later (a
        typed value's field, the Save window's places after "What" changed) is not watched itself: no key there opens or
        saves anything, and one it does not use still arrives at its parent. */
    void watchKeys (juce::Component& root);
    void unwatchKeys (juce::Component& root);
    /** A key press, before the component it goes to gets it. True: used here. */
    bool keySeen (const juce::KeyPress& key);

    void timerCallback() override;
    void globalFocusChanged (juce::Component* focused) override;
    void mirrorChanged (int index, bool valueChanged) override;
    juce::Component* helpSourceAt (juce::Component* c) const;
    void showHint();
    bool isPartPage() const;
    void showQueuedMessage();

    UiContext& ctx;
    PaintFonts fonts;
    juce::Font editingFont; // "Editing: LOWER": made once, paint() allocates nothing (9.5)
    const juce::String editingLower { "Editing: LOWER" }, editingUpper { "Editing: UPPER" }, showingWhole { "Showing: whole instrument" },
        lowerText { "LOWER" }, upperText { "UPPER" };
    std::vector<Page> pages;
    juce::Component& presetArea;
    PartSwitch partSwitch;
    PageRail rail;
    ProductBlock productBlock;
    OutputMeter meter;
    Slider master;
    std::unique_ptr<LimitChip> limitChip;
    juce::TextButton chevron { "v" }, sizeButton { "Size" };
    HelpLine helpLine;
    HelpBubble bubble;
    std::unique_ptr<Scrim> scrim, dialogScrim;
    OutputPopover popover;
    std::unique_ptr<juce::Component> dialog, closedDialog;
    juce::Component::SafePointer<juce::Component> returnFocus, focusReturnedTo;
    std::unique_ptr<KeyWatch> keyWatch;
    juce::Component::SafePointer<juce::Component> watchedParent; // the editor around the frame: it has the focus after a press
    bool lastInputWasPress = false; // mouse, touch or pen, as opposed to a key; none yet counts as a key
    std::unique_ptr<MessageTimer> messageTimer;
    struct QueuedMessage
    {
        juce::String text;
        int ms = 0;
        model::MessageKind kind = model::MessageKind::Note;
    };
    std::vector<QueuedMessage> queuedMessages;
    model::MessageKind shownKind = model::MessageKind::Note; // the kind of the message showing (if one is)
    std::function<void (const juce::String&)> announce;
    struct PageEntry
    {
        int page, part; // part -1: a global page (one component for both parts)
        juce::Component* component;
    };
    std::vector<PageEntry> pageComponents;
    int page = 0, part = 0;
    juce::String banner;
    juce::Component::SafePointer<juce::Component> hovered;
    juce::String hoveredLabel;
    int limiterIndex = -1;
    int firstPageFocusOrder = 9;
};
} // namespace vs::ui
