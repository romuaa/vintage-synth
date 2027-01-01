#include "common/ui/SaveWindow.h"

#include "common/presets/PresetBar.h"
#include "common/ui/ClickFocus.h"
#include "common/ui/frame/EditorFrame.h"
#include "common/ui/pages/BrowserPage.h"

#include <initializer_list>

namespace vs::ui
{
namespace
{
using namespace metrics;
namespace m = model;

juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

// Layout in the window's own coordinates (logical px at 100 %; the editor scales the whole frame).
constexpr int kTitleH = 36, kX = 20, kInnerW = SaveWindow::kWidth - 2 * kX;
constexpr int kNameY = 50, kNameH = 30, kNameFieldX = 80;
constexpr int kBodyY = 96, kLineH = 20, kRadioH = 28, kRowStep = 30, kListY = 122;
constexpr int kButtonW = 104, kButtonH = 34, kButtonGap = 12, kBottomPad = 18;
constexpr int kChoices = 1; // radio group id
constexpr size_t kWholeName = 1000; // longer than the manager keeps a name
} // namespace

// =================================================================================================
// Parts
// =================================================================================================

/** A radio button with its label painted from prepared text; the arrow keys move through its group. */
class SaveWindow::RadioButton final : public juce::ToggleButton
{
public:
    RadioButton (const Theme& theme, const juce::String& caption, int group) : fonts (theme)
    {
        setButtonText (caption);
        setRadioGroupId (group, juce::dontSendNotification);
        setClickingTogglesState (true);
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        focusSurfaceOf (*this); // the window: Esc still closes it
        juce::ToggleButton::mouseDown (e);
    }
    void resized() override { layout(); }
    void buttonStateChanged() override { layout(); }
    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.45f;
        const auto r = getLocalBounds().toFloat();
        const auto circle = juce::Rectangle<float> (2.0f, r.getCentreY() - 8.0f, 16.0f, 16.0f);
        g.setColour ((highlighted ? colour (Tok::TextPrimary) : colour (Tok::TextSecondary)).withMultipliedAlpha (alpha));
        g.drawEllipse (circle.reduced (0.75f), 1.5f);
        if (getToggleState())
        {
            g.setColour (colour (Tok::TextPrimary).withMultipliedAlpha (alpha));
            g.fillEllipse (circle.reduced (4.5f));
        }
        g.setColour ((isEnabled() ? colour (Tok::TextPrimary) : colour (Tok::TextDisabled)));
        (getToggleState() ? boldLabel : label).draw (g);
        if (hasKeyboardFocus (false))
            drawFocusRing (g, r.reduced (1.0f), kRadiusControl);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::leftKey))
            return moveInGroup (-1);
        if (k.isKeyCode (juce::KeyPress::downKey) || k.isKeyCode (juce::KeyPress::rightKey))
            return moveInGroup (1);
        if (isEnabled() && (k.isKeyCode (juce::KeyPress::spaceKey) || k.isKeyCode (juce::KeyPress::returnKey)))
        {
            setToggleState (true, juce::sendNotificationSync);
            return true;
        }
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

private:
    void layout()
    {
        const auto area = getLocalBounds().toFloat().withTrimmedLeft (26.0f);
        label.set (getButtonText(), fonts.text, area, juce::Justification::centredLeft);
        boldLabel.set (getButtonText(), fonts.textBold, area, juce::Justification::centredLeft);
    }
    /** Selects the next (or previous) enabled radio of the same group, as the arrow keys do in a radio group. */
    bool moveInGroup (int direction)
    {
        auto* parent = getParentComponent();
        if (parent == nullptr)
            return false;
        std::vector<RadioButton*> group;
        for (auto* c : parent->getChildren())
            if (auto* r = dynamic_cast<RadioButton*> (c); r != nullptr && r->getRadioGroupId() == getRadioGroupId() && r->isVisible())
                group.push_back (r);
        const auto self = std::find (group.begin(), group.end(), this);
        if (self == group.end())
            return false;
        const auto n = static_cast<int> (group.size());
        for (int step = 1; step < n; ++step)
        {
            auto* next = group[static_cast<size_t> (((self - group.begin()) + direction * step + n * n) % n)];
            if (next->isEnabled())
            {
                next->setToggleState (true, juce::sendNotificationSync);
                next->grabKeyboardFocus();
                return true;
            }
        }
        return true; // nothing else to choose: the key is still the group's
    }

    PaintFonts fonts;
    PreparedText label, boldLabel;
};

/** A text of the window as a readable element (a screen reader finds it), up to `lines` lines. */
class SaveWindow::TextBlock final : public juce::Component
{
public:
    TextBlock (const Theme& theme, Tok textColour, int maxLines) : fonts (theme), tok (textColour), lines (maxLines)
    {
        setInterceptsMouseClicks (false, false);
    }
    void setText (const juce::String& t)
    {
        setTitle (t);
        resized();
        repaint();
    }
    void resized() override
    {
        prepared.set (getTitle(), fonts.text, getLocalBounds().toFloat(), lines > 1 ? juce::Justification::topLeft : juce::Justification::centredLeft, lines);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (colour (tok));
        prepared.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }

private:
    PaintFonts fonts;
    Tok tok;
    int lines;
    PreparedText prepared;
};

/** The two choices as a radio group, named by its question for screen readers; clicks go to its children. */
class SaveWindow::Group final : public juce::Component
{
public:
    Group() { setInterceptsMouseClicks (false, true); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
    }
};

// =================================================================================================
// SaveWindow
// =================================================================================================

SaveWindow::SaveWindow (UiContext& c, presets::PresetActions& a)
    : actions (&a), presets (a.getManager()), fonts (c.theme), titleFont (c.theme.font (kTextHeader, true))
{
    setTitle ("Save");
    setComponentID ("save.window");
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
    setMouseClickGrabsKeyboardFocus (false); // else JUCE gives a click on the background to the name field, which would take the space bar

    // The guard is read FIRST, before anything it guards (B-7): the program counter the window belongs to was read by the
    // action that opened it, before it read the facts of its question, so a session a host restores on its own thread
    // meanwhile leaves the window with the old counter and its Save is refused with R25's message, never applied to
    // another program.
    auto given = a.takeSaveChoices();
    epochAtOpen = given.has_value() && given->epoch.has_value() ? *given->epoch : presets.programEpoch();
    programNow.userBank = presets.bankStatus() == presets::BankStatus::User;
    programNow.linked = ! presets.isDetached();
    programNow.currentSlot = presets.linkedIndex(); // the current sound's slot, never a queued host request (R31)
    programNow.bankName = presets.bankName().toStdString();
    programNow.programName = presets.currentName().toStdString();
    programNow.factory = presets.isFactoryBank() && programNow.linked;
    seenUserBank = presets.userBankGeneration();
    asked = given.has_value() ? given->question : a.questionForNewProgram();

    targetLine = std::make_unique<TextBlock> (c.theme, Tok::TextPrimary, 1);
    factoryLine = std::make_unique<TextBlock> (c.theme, Tok::TextSecondary, 1);
    unreadableText = std::make_unique<TextBlock> (c.theme, Tok::TextPrimary, 2);
    reasonText = std::make_unique<TextBlock> (c.theme, Tok::TextSecondary, 2);
    factoryLine->setText (m::kFactoryStays);
    choiceGroup = std::make_unique<Group>();
    keepRadio = std::make_unique<RadioButton> (c.theme, juce::String(), kChoices);
    replaceRadio = std::make_unique<RadioButton> (c.theme, juce::String(), kChoices);
    choiceGroup->addAndMakeVisible (*keepRadio);
    choiceGroup->addAndMakeVisible (*replaceRadio);

    addAndMakeVisible (nameField);
    for (juce::Component* part : std::initializer_list<juce::Component*> { targetLine.get(), factoryLine.get(), unreadableText.get(), reasonText.get(),
                                                                          choiceGroup.get(), &programList, &showFileButton })
        addChildComponent (*part);
    for (auto* b : { &moreButton, &cancelButton, &saveButton, &closeButton })
        addAndMakeVisible (*b);

    nameField.setTitle ("Name");
    nameField.setColour (juce::TextEditor::backgroundColourId, colour (Tok::BgWindow));
    nameField.setColour (juce::TextEditor::textColourId, colour (Tok::TextPrimary));
    nameField.setColour (juce::TextEditor::outlineColourId, colour (Tok::BgTrack));
    nameField.setColour (juce::TextEditor::focusedOutlineColourId, colour (Tok::Focus));
    nameField.setFont (c.theme.font (kText));
    nameField.setIndents (8, 7);
    nameField.setSelectAllWhenFocused (true); // typing replaces the suggestion
    nameField.onReturnKey = [this] { commit(); };
    nameField.onEscapeKey = [this] { cancel(); };
    programList.setTitle ("Program to replace");
    programList.setTextWhenNothingSelected ("Choose a program");
    programList.onChange = [this] { refresh(); };
    keepRadio->onClick = [this] {
        if (keepRadio->getToggleState())
            chooseReplace (false);
    };
    replaceRadio->onClick = [this] {
        if (replaceRadio->getToggleState())
            chooseReplace (true);
    };
    closeButton.setTitle ("Close: save nothing");
    cancelButton.onClick = [this] { cancel(); };
    closeButton.onClick = [this] { cancel(); };
    saveButton.onClick = [this] { commit(); };
    saveButton.addMouseListener (this, false);
    moreButton.onClick = [this] { showMore(); };
    showFileButton.onClick = [this] {
        if (actions != nullptr)
            actions->showFile (asked.file);
    };

    setHelp (nameField, "ui.save_name", "Name", c.help);
    nameHelp = nameField.getDescription();
    setHelp (moreButton, "ui.more", "More", c.help);

    // Keyboard and reading order (the design's): name, the choices or the list, More..., Cancel, Save, close. The texts stand
    // with what they belong to.
    int order = 1;
    for (juce::Component* part : std::initializer_list<juce::Component*> { unreadableText.get(), reasonText.get(), &nameField, targetLine.get(),
                                                                          factoryLine.get(), choiceGroup.get(), &programList, &moreButton,
                                                                          &showFileButton, &cancelButton, &saveButton, &closeButton })
        part->setExplicitFocusOrder (order++);
    keepRadio->setExplicitFocusOrder (1);
    replaceRadio->setExplicitFocusOrder (2);

    // A program stored over another version keeps its name; a new one gets a name that is free in User (R18).
    const auto own = presets.currentName();
    lastSuggested = asked.ask == m::SaveAsk::OtherVersion && own.isNotEmpty() && own != presets::kInitName ? own : presets.suggestedUserName (own);
    nameField.setText (lastSuggested, false);
    if (given.has_value())
    {
        replaceChosen = given->replace;
        if (given->name.isNotEmpty())
            nameField.setText (given->name, false);
    }
    setQuestion (asked);
    if (given.has_value() && given->chosen >= 0)
        chooseProgram (given->chosen);
    presets.changes().addChangeListener (this);
}

SaveWindow::~SaveWindow()
{
    presets.changes().removeChangeListener (this);
}

void SaveWindow::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (finished)
        return;
    if (presets.programEpoch() != epochAtOpen)
    {
        giveUp();
        return;
    }
    if (const auto now = presets.userBankGeneration(); now != seenUserBank)
    {
        seenUserBank = now;
        // Another instance stored into User, or its file came or went. What a question named stays as it was asked (R41);
        // where a new program goes, and whether it can, is told as it is now.
        const bool aboutUser = asked.ask == m::SaveAsk::NewProgram || (asked.ask == m::SaveAsk::Unreadable && asked.slot < 0);
        if (aboutUser && actions != nullptr)
            setQuestion (actions->newProgramQuestion());
        else
            refresh();
    }
}

void SaveWindow::finish()
{
    finished = true;
    presets.changes().removeChangeListener (this);
}

void SaveWindow::giveUp()
{
    finish();
    const auto weak = actions;
    if (onClose)
        onClose();
    if (weak != nullptr)
        weak->tell (m::kProgramChanged, m::MessageKind::NotSaved); // R25: nothing was saved
}

juce::Component& SaveWindow::getChoiceGroup() noexcept { return *choiceGroup; }
juce::Button& SaveWindow::getKeepButton() noexcept { return *keepRadio; }
juce::Button& SaveWindow::getReplaceButton() noexcept { return *replaceRadio; }

juce::String SaveWindow::targetText() const { return targetLine->isVisible() ? targetLine->getTitle() : juce::String(); }
juce::String SaveWindow::unreadableMessage() const { return unreadableText->isVisible() ? unreadableText->getTitle() : juce::String(); }
juce::String SaveWindow::reasonMessage() const { return reasonText->isVisible() ? reasonText->getTitle() : juce::String(); }
bool SaveWindow::factoryLineShown() const noexcept { return factoryLine->isVisible(); }

int SaveWindow::chosenProgram() const noexcept { return programList.getSelectedId() - 1; }

juce::String SaveWindow::nameText() const
{
    const auto n = nameField.getText().trim();
    return n.isNotEmpty() ? n : lastSuggested;
}

void SaveWindow::setNameText (const juce::String& n) { nameField.setText (n, false); }

void SaveWindow::chooseReplace (bool shouldReplace)
{
    replaceChosen = shouldReplace;
    refresh();
}

void SaveWindow::chooseProgram (int slot)
{
    programList.setSelectedId (slot + 1, juce::dontSendNotification); // 0, or an id that is not there: none
    refresh();
}

bool SaveWindow::canKeepBoth() const { return presets.userBankState() != presets::UserBankState::Unreadable; }

bool SaveWindow::canSave() const
{
    switch (asked.ask)
    {
        case m::SaveAsk::NewProgram: return true;
        case m::SaveAsk::OtherVersion: return replaceChosen || canKeepBoth();
        case m::SaveAsk::Full: return chosenProgram() >= 0;
        case m::SaveAsk::Unreadable: break;
    }
    return false;
}

void SaveWindow::setQuestion (presets::PresetActions::SaveQuestion q)
{
    const bool sameKind = asked.ask == q.ask;
    if (! sameKind && hasKeyboardFocus (true))
        focusSurface (*this); // the control that has it may go
    asked = std::move (q);
    const bool unreadable = asked.ask == m::SaveAsk::Unreadable;
    nameField.setVisible (! unreadable);
    targetLine->setVisible (! unreadable);
    factoryLine->setVisible (asked.ask == m::SaveAsk::NewProgram && programNow.factory);
    choiceGroup->setVisible (asked.ask == m::SaveAsk::OtherVersion);
    programList.setVisible (asked.ask == m::SaveAsk::Full);
    unreadableText->setVisible (unreadable);
    reasonText->setVisible (unreadable);
    showFileButton.setVisible (unreadable);
    saveButton.setVisible (! unreadable);
    cancelButton.setButtonText (unreadable ? m::kClose : m::kCancel);
    cancelButton.setTitle (unreadable ? "Close" : "Cancel: save nothing");
    saveButton.setButtonText (asked.ask == m::SaveAsk::Full ? m::kReplaceButton : "Save");
    programList.clear (juce::dontSendNotification);
    if (asked.programs != nullptr)
        for (size_t s = 0; s < asked.programs->size(); ++s)
            programList.addItem (presets.positionName (static_cast<int> (s)) + "  " + (*asked.programs)[s].meta.name, static_cast<int> (s) + 1);
    if (unreadable)
    {
        unreadableText->setText (asked.place.user ? juce::String (m::kUserUnreadable) : utf8 (m::bankFileUnreadable (asked.place.bankName)));
        reasonText->setText (asked.error);
    }
    setSize (kWidth, bodyBottom() + kBottomPad + kButtonH + kBottomPad);
    resized(); // also when the size is the same
    refresh();
}

int SaveWindow::bodyBottom() const
{
    switch (asked.ask)
    {
        case m::SaveAsk::NewProgram: return kBodyY + (factoryLine->isVisible() ? 2 : 1) * kLineH;
        case m::SaveAsk::OtherVersion: return kBodyY + kLineH + 4 + kRowStep + kRadioH;
        case m::SaveAsk::Full: return kListY + kNameH;
        case m::SaveAsk::Unreadable: break;
    }
    return kNameY + 4 * kLineH + 6;
}

juce::String SaveWindow::fittedLine (const std::function<std::string (size_t)>& build, int width, const juce::Font& font) const
{
    return utf8 (m::fitMessage ([&build] (size_t limit, bool) { return build (limit); },
                                [&] (const std::string& t) { return PreparedText::widthOf (utf8 (t), font) <= static_cast<float> (width); }));
}

void SaveWindow::refresh()
{
    const int free = presets.firstEmptySlot();
    const auto freePosition = free >= 0 ? presets.positionName (free).toStdString() : std::string();
    juce::String line;
    if (asked.ask == m::SaveAsk::NewProgram && free >= 0)
        line = utf8 (m::goesInto (freePosition));
    else if (asked.ask == m::SaveAsk::Full)
        line = utf8 (m::userFull (presets.bankSize()));
    else if (asked.ask == m::SaveAsk::OtherVersion)
    {
        const auto held = asked.held.has_value() ? asked.held->meta.name.toStdString() : std::string();
        const auto own = asked.ownVersion ? std::string() : programNow.programName; // its own version is not "another version"
        line = fittedLine ([&] (size_t limit) { return m::holdsAnother (asked.place, held, own, limit); }, kInnerW, fonts.text);
        const auto keepText = ! canKeepBoth() ? std::string (m::kKeepBothUnreadable) : free < 0 ? std::string (m::kKeepBothFull) : m::keepBoth (freePosition);
        keepRadio->setButtonText (utf8 (keepText));
        keepRadio->setEnabled (canKeepBoth());
        replaceRadio->setButtonText (fittedLine ([&] (size_t limit) { return m::replaceTheOne (asked.place, limit); }, kInnerW - 30, fonts.textBold));
        // A screen reader hears the names whole, also where the line shortens them.
        choiceGroup->setTitle (utf8 (m::holdsAnother (asked.place, held, own, kWholeName)));
        keepRadio->setTitle (utf8 (keepText));
        replaceRadio->setTitle (utf8 (m::replaceTheOne (asked.place, kWholeName)));
        keepRadio->setToggleState (! replaceChosen && canKeepBoth(), juce::dontSendNotification);
        replaceRadio->setToggleState (replaceChosen, juce::dontSendNotification);
        keepRadio->resized(); // the label is laid out there
        replaceRadio->resized();
    }
    if (line != targetLine->getTitle())
        targetLine->setText (line);
    // The line that says where the program goes is part of the name field's description.
    nameField.setDescription (line.isEmpty() ? nameHelp : line + " " + nameHelp);
    saveButton.setEnabled (canSave());
    repaint();
}

void SaveWindow::visibilityChanged()
{
    if (! isVisible() && ! finished)
        finish();
}

void SaveWindow::cancel()
{
    finish();
    if (onClose)
        onClose();
}

presets::PresetActions::SaveChoices SaveWindow::choices() const
{
    return { asked, nameText(), replaceChosen, asked.ask == m::SaveAsk::Full ? chosenProgram() : -1, epochAtOpen };
}

void SaveWindow::commit()
{
    if (finished || ! canSave())
        return;
    if (presets.programEpoch() != epochAtOpen) // R25: at the moment of writing, again
    {
        giveUp();
        return;
    }
    // Everything the save needs is taken from the window before it closes (the window is not touched afterwards).
    const auto weak = actions;
    const auto chosen = choices();
    finish();
    if (onClose)
        onClose(); // closes first: the focus goes back to the control that opened the window before anything is said
    if (weak != nullptr)
        weak->saveFromWindow (chosen);
}

void SaveWindow::showMore()
{
    if (actions == nullptr)
        return;
    actions->runMenu (actions->saveFileMenu(), moreButton, [safe = juce::Component::SafePointer<SaveWindow> (this)] (int choice) {
        if (safe != nullptr && choice > 0)
            safe->saveToFile (choice);
    });
}

void SaveWindow::saveToFile (int choice)
{
    if (finished)
        return; // closed while the menu was open
    if (presets.programEpoch() != epochAtOpen)
    {
        giveUp();
        return;
    }
    const auto weak = actions;
    const auto chosen = choices();
    presets::PresetActions::SaveGuard guard;
    guard.epoch = epochAtOpen;
    guard.onFailed = [weak, chosen] { // R29: a failed save opens the window again with the user's choices
        if (weak != nullptr)
            weak->reopenSaveWindow (chosen);
    };
    finish();
    if (onClose)
        onClose();
    if (weak != nullptr)
        weak->saveToFile (choice, chosen.name, guard);
}

void SaveWindow::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == &saveButton) // heard as its listener
    {
        if (! saveButton.isEnabled())
            focusSurface (*this); // a click on it ends the typing in the name field, as a click on any other button does
        return;
    }
    // A click on the window's background: the focus stays on what is inside, else the window takes it, for Esc.
    if (! hasKeyboardFocus (true))
        focusSurface (*this);
}

void SaveWindow::focusLost (FocusChangeType)
{
    // focusSurface made the window want the focus. It stops wanting it when the focus moves on inside the plugin window, so
    // it is no Tab stop. When the plugin window itself loses the system's focus (nothing of ours has it then, or something in
    // another window of ours) it keeps wanting it: JUCE gives the focus back only to a component that does.
    if (const auto* now = getCurrentlyFocusedComponent(); now != nullptr && now->getTopLevelComponent() == getTopLevelComponent())
        setWantsKeyboardFocus (false);
}

bool SaveWindow::keyPressed (const juce::KeyPress& k)
{
    // Tab from the window itself (focusSurface), or from behind it (EditorFrame::keySeen), goes into it.
    if (k.getKeyCode() == juce::KeyPress::tabKey && (hasKeyboardFocus (false) || ! hasKeyboardFocus (true)))
        if (auto traverser = createKeyboardFocusTraverser())
            if (const auto inside = traverser->getAllComponents (this); ! inside.empty())
            {
                (k.getModifiers().isShiftDown() ? inside.back() : inside.front())->grabKeyboardFocus();
                return true;
            }
    if (k.isKeyCode (juce::KeyPress::escapeKey))
    {
        cancel();
        return true;
    }
    if (k.isKeyCode (juce::KeyPress::returnKey) && hasKeyboardFocus (false)) // on a control inside, Return is that control's
    {
        commit();
        return true;
    }
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> SaveWindow::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::dialogWindow);
}

void SaveWindow::resized()
{
    closeButton.setBounds (kWidth - 36, 6, 26, 24);
    nameField.setBounds (kNameFieldX, kNameY, kWidth - kX - kNameFieldX, kNameH);
    targetLine->setBounds (kX, kBodyY, kInnerW, kLineH);
    factoryLine->setBounds (kX, kBodyY + kLineH, kInnerW, kLineH);
    choiceGroup->setBounds (kX, kBodyY + kLineH + 4, kInnerW, kRowStep + kRadioH);
    keepRadio->setBounds (0, 0, kInnerW, kRadioH);
    replaceRadio->setBounds (0, kRowStep, kInnerW, kRadioH);
    programList.setBounds (kX, kListY, kInnerW, kNameH);
    unreadableText->setBounds (kX, kNameY, kInnerW, 2 * kLineH);
    reasonText->setBounds (kX, kNameY + 2 * kLineH + 6, kInnerW, 2 * kLineH);

    const int y = bodyBottom() + kBottomPad, right = kWidth - kX - kButtonW;
    moreButton.setBounds (kX, y, kButtonW, kButtonH);
    showFileButton.setBounds (kX + kButtonW + kButtonGap, y, kButtonW + 16, kButtonH);
    saveButton.setBounds (right, y, kButtonW, kButtonH);
    cancelButton.setBounds (saveButton.isVisible() ? right - kButtonW - kButtonGap : right, y, kButtonW, kButtonH);

    const auto f = [] (int x, int top, int w, int h) {
        return juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (top), static_cast<float> (w), static_cast<float> (h));
    };
    titleText.setLine (m::kSaveTitle, titleFont, f (16, 0, 300, kTitleH), juce::Justification::centredLeft);
    nameCaption.setLine (nameField.isVisible() ? m::kNameLabel : "", fonts.text, f (kX, kNameY, kNameFieldX - kX, kNameH), juce::Justification::centredLeft);
}

void SaveWindow::paint (juce::Graphics& g)
{
    // Nothing is allocated here: every text is prepared.
    const auto r = getLocalBounds().toFloat();
    g.setColour (colour (Tok::BgPanel));
    g.fillRoundedRectangle (r, static_cast<float> (kRadius));
    g.setColour (colour (Tok::BgWindow).withAlpha (0.5f));
    g.fillRect (r.withHeight (static_cast<float> (kTitleH)).reduced (1.0f, 1.0f));
    g.setColour (colour (Tok::BgTrack));
    g.drawRoundedRectangle (r.reduced (0.5f), static_cast<float> (kRadius), 1.0f);
    g.fillRect (r.getX(), static_cast<float> (kTitleH), r.getWidth(), 1.0f);

    g.setColour (colour (Tok::TextPrimary));
    titleText.draw (g);
    nameCaption.draw (g);
}

// =================================================================================================
// Wiring
// =================================================================================================

void connectSaveFlow (EditorFrame& frame, UiContext& ctx, presets::PresetBar& bar, BrowserPage& browser)
{
    const juce::Component::SafePointer<EditorFrame> safeFrame (&frame);
    const juce::Component::SafePointer<BrowserPage> safeBrowser (&browser);
    const juce::Component::SafePointer<presets::PresetBar> safeBar (&bar);
    setHelp (bar.getSaveButton(), "ui.save", "Save", ctx.help);
    setHelp (bar.getMoreButton(), "ui.more", "More", ctx.help);
    bar.onSavedShown = [safeBrowser] (bool saved) {
        if (safeBrowser != nullptr)
            safeBrowser->showSaved (saved);
    };
    browser.getActions().shareQuestionWith (bar.getActions()); // one question at a time in this editor (R24)
    for (auto* a : { &bar.getActions(), &browser.getActions() })
    {
        a->setQuestionParent (&frame); // the question window is centred over the editor
        a->setMessageHandler (presets::PresetActions::MessageHandler ([safeFrame] (const juce::String& t, model::MessageKind kind) {
            if (safeFrame != nullptr)
                safeFrame->showMessage (t, SaveWindow::kMessageMs, kind);
        }));
        a->setWarningHandler ([safeFrame] (const juce::String& t) { // R26: the warning is a message of its own, after the confirmation
            if (safeFrame != nullptr)
                safeFrame->queueMessage (t, SaveWindow::kMessageMs, model::MessageKind::Note);
        });
        a->setMessageFit ([safeFrame] (const juce::String& t, model::MessageKind kind) { // R26 made exact: measured before it is shown
            return safeFrame == nullptr || safeFrame->messageFits (t, kind);
        });
        a->setSaveWindowOpener ([safeFrame, &ctx, a] (juce::Component& opener) {
            if (safeFrame == nullptr)
                return;
            auto window = std::make_unique<SaveWindow> (ctx, *a);
            window->onClose = [safeFrame] {
                if (safeFrame != nullptr)
                    safeFrame->closeDialog();
            };
            safeFrame->openDialog (std::move (window), &opener);
        });
        a->onStored = [safeBar, safeBrowser] {
            if (safeBar != nullptr)
                safeBar->showSaved();
            if (safeBrowser != nullptr)
                safeBrowser->showStored(); // R42: the slot is selected
        };
        a->onProgramFile = [safeBrowser] {
            if (safeBrowser != nullptr)
                safeBrowser->noteProgramFile();
        };
    }
}
} // namespace vs::ui
