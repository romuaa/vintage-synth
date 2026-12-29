#include "common/ui/SaveWindow.h"

#include "common/presets/PresetBar.h"
#include "common/ui/ClickFocus.h"
#include "common/ui/frame/EditorFrame.h"
#include "common/ui/pages/BrowserPage.h"

#include <limits>

namespace vs::ui
{
namespace
{
using namespace metrics;
namespace m = model;

juce::String utf8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

// Layout in the window's own coordinates (logical px at 100 %; the editor scales the whole frame).
constexpr int kTitleH = 36, kX = 20, kInnerW = SaveWindow::kWidth - 2 * kX;
constexpr int kWhatQuestionY = 46, kWhatY = 66, kRadioH = 28, kRowStep = 32;
constexpr int kNameY = 140, kNameH = 30, kNameFieldX = 80, kNameFieldW = 340;
constexpr int kWhereQuestionY = 184, kWhereY = 204;
constexpr int kExplanationX = 306; // inside a group: where the explanations start
constexpr int kPartSwitchX = 450, kPartSwitchW = 150;
constexpr int kYourBankRadioW = 228, kSlotX = 236, kSlotW = 64;
constexpr int kFactoryGap = 8, kFactoryH = 30, kButtonW = 112, kButtonH = 34, kBottomPad = 16;
constexpr int kGroupWhat = 1, kGroupWhere = 2; // radio group ids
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
    void setExplanation (const juce::String& explanation)
    {
        // A screen reader reads the label and what it means (the explanation is painted beside it).
        setTitle (explanation.isEmpty() ? getButtonText() : getButtonText() + ", " + explanation);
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

/** Lower | Upper: which part's sound "One tone" saves. */
class SaveWindow::PartSwitch final : public juce::Component
{
public:
    PartSwitch (const Theme& theme, juce::StringArray partNames) : fonts (theme), names (std::move (partNames))
    {
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
        setTitle ("Part to save");
        for (int i = 0; i < names.size(); ++i)
        {
            segments.push_back (std::make_unique<Segment> (*this, i, names[i]));
            addAndMakeVisible (*segments.back());
        }
    }
    int selected() const noexcept { return index; }
    void set (int i, bool notify)
    {
        i = juce::jlimit (0, juce::jmax (0, names.size() - 1), i);
        if (i == index)
            return;
        index = i;
        repaint();
        if (auto* h = getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        for (auto& seg : segments)
            if (auto* h = seg->getAccessibilityHandler())
                h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        if (notify && onChange)
            onChange (index);
    }
    std::function<void (int)> onChange;
    void resized() override
    {
        texts.clear();
        boldTexts.clear();
        for (int i = 0; i < names.size(); ++i)
        {
            if (static_cast<size_t> (i) < segments.size())
                segments[static_cast<size_t> (i)]->setBounds (segment (i).toNearestInt());
            texts.emplace_back();
            boldTexts.emplace_back();
            texts.back().set (names[i], fonts.text, segment (i), juce::Justification::centred);
            boldTexts.back().set (names[i], fonts.textBold, segment (i), juce::Justification::centred);
        }
    }
    void paint (juce::Graphics& g) override
    {
        const float alpha = isEnabled() ? 1.0f : 0.45f;
        for (int i = 0; i < names.size() && static_cast<size_t> (i) < texts.size(); ++i)
        {
            const auto r = segment (i).reduced (1.0f);
            const bool on = i == index;
            g.setColour ((on ? accentFor (i) : colour (Tok::BgWindow)).withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, kRadiusControl);
            g.setColour (colour (Tok::BgTrack));
            g.drawRoundedRectangle (r, kRadiusControl, 1.0f);
            g.setColour ((on ? colour (Tok::TextOnAccent) : colour (Tok::TextPrimary)).withMultipliedAlpha (alpha));
            (on ? boldTexts : texts)[static_cast<size_t> (i)].draw (g);
        }
        if (hasKeyboardFocus (false))
            drawFocusRing (g, getLocalBounds().toFloat().reduced (1.0f), kRadiusControl);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        focusSurfaceOf (*this); // also while it is disabled: a click on it ends the typing in the name field
        if (! isEnabled())
            return;
        set (e.x * names.size() / juce::jmax (1, getWidth()), true);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.isKeyCode (juce::KeyPress::leftKey)) { set (index - 1, true); return true; }
        if (k.isKeyCode (juce::KeyPress::rightKey)) { set (index + 1, true); return true; }
        if (k.isKeyCode (juce::KeyPress::spaceKey)) { set ((index + 1) % juce::jmax (1, names.size()), true); return true; }
        return false;
    }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        struct Value final : juce::AccessibilityTextValueInterface
        {
            explicit Value (PartSwitch& s) : sw (s) {}
            bool isReadOnly() const override { return ! sw.isEnabled(); }
            juce::String getCurrentValueAsString() const override { return sw.names[sw.index]; }
            void setValueAsString (const juce::String& t) override
            {
                for (int i = 0; i < sw.names.size(); ++i)
                    if (sw.names[i].equalsIgnoreCase (t.trim()))
                        sw.set (i, true);
            }
            PartSwitch& sw;
        };
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group, juce::AccessibilityActions {},
                                                             juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
    }

private:
    /** One segment as a radio button for a screen reader (architecture 9.2.2: a group of radio buttons). It paints
        nothing and takes no clicks: the switch draws and handles them. */
    class Segment final : public juce::Component
    {
    public:
        Segment (PartSwitch& owner, int segmentIndex, const juce::String& name) : sw (owner), idx (segmentIndex)
        {
            setTitle (name);
            setInterceptsMouseClicks (false, false);
        }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            juce::AccessibilityActions segActions;
            segActions.addAction (juce::AccessibilityActionType::press, [this] {
                if (sw.isEnabled())
                    sw.set (idx, true);
            });
            return std::make_unique<CheckableHandler> (*this, juce::AccessibilityRole::radioButton, std::move (segActions), [this] { return sw.selected() == idx; });
        }

    private:
        PartSwitch& sw;
        int idx;
    };

    juce::Rectangle<float> segment (int i) const
    {
        const float w = static_cast<float> (getWidth()) / static_cast<float> (juce::jmax (1, names.size()));
        return { static_cast<float> (i) * w, 0.0f, w, static_cast<float> (getHeight()) };
    }

    PaintFonts fonts;
    juce::StringArray names;
    std::vector<std::unique_ptr<Segment>> segments;
    std::vector<PreparedText> texts, boldTexts; // laid out in resized(): paint() allocates nothing
    int index = 0;
};

/** The factory line of the Save window: a readable text element (a screen reader finds it), painted in its box. */
class SaveWindow::FactoryNote final : public juce::Component
{
public:
    FactoryNote (const Theme& theme, const juce::String& message) : fonts (theme), content (message)
    {
        setTitle (message);
        setInterceptsMouseClicks (false, false);
    }
    void resized() override
    {
        line.setLine (content, fonts.text, getLocalBounds().toFloat().reduced (10.0f, 0.0f), juce::Justification::centredLeft);
    }
    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (colour (Tok::BgWindow));
        g.fillRoundedRectangle (box, kRadiusControl);
        g.setColour (colour (Tok::BgTrack));
        g.drawRoundedRectangle (box, kRadiusControl, 1.0f);
        g.setColour (colour (Tok::TextPrimary));
        line.draw (g);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
    }
    void setMessage (const juce::String& message)
    {
        content = message;
        setTitle (message);
        resized();
        repaint();
    }
    const juce::String& getMessage() const noexcept { return content; }

private:
    PaintFonts fonts;
    juce::String content;
    PreparedText line;
};

/** A radio group: named by its question for screen readers; clicks go to its children. */
class SaveWindow::Group final : public juce::Component
{
public:
    explicit Group (const juce::String& question)
    {
        setTitle (question);
        setInterceptsMouseClicks (false, true);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
    }
};

// =================================================================================================
// SaveWindow
// =================================================================================================

SaveWindow::SaveWindow (UiContext& c, presets::PresetActions& a, int editedPart)
    : ctx (c), actions (&a), presets (a.getManager()), fonts (c.theme), titleFont (c.theme.font (kTextHeader, true))
{
    setTitle ("Save");
    setComponentID ("save.window");
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);

    // The manager's state when the window opens: the choices, the slot names and the guards (R14, R25) are about it.
    // The guards are read FIRST, before anything they guard (B-7): a value that says "nothing changed since I looked"
    // must be from before the look. The program counter: a host's restore on its own thread is what can come during
    // the reads below (a bank switch or a program choice runs on the message thread, so not inside this constructor);
    // it leaves the window with the old counter, so its Save is refused with R25's message instead of storing the new
    // program under names read before it (the manager advances the counter last, PresetManager::programEpoch). Reading
    // the counter first also keeps the rule the same for every reader of it. The bank's
    // generation likewise: slot names read after it are at least as new, and a change between gives a stale
    // generation, so storeInSlot refuses (R14) rather than trusting slot names older than the generation it checks.
    auto& pm = presets;
    const auto& schema = pm.getSchema();
    epochAtOpen = pm.programEpoch();
    generationAtOpen = pm.bankGeneration();
    saveState.userBank = pm.bankStatus() == presets::BankStatus::User;
    saveState.linked = ! pm.isDetached();
    saveState.currentSlot = pm.linkedIndex(); // the current sound's slot, never a queued host request (R31)
    saveState.bankName = pm.bankName().toStdString();
    saveState.programName = pm.currentName().toStdString();
    saveState.positions = presets::positionNames (pm);
    for (int s = 0; s < pm.bankSize(); ++s)
        saveState.slotNames.push_back (pm.slotMeta (s).name.toStdString());
    saveState.programExtension = schema.instrument().programExtension.toStdString();
    saveState.toneExtension = schema.instrument().toneExtension.toStdString();
    saveState.partNames.clear();
    juce::StringArray partNames;
    for (int t = 0; t < schema.numTones(); ++t)
    {
        const auto key = schema.toneKey (t);
        partNames.add (key.substring (0, 1).toUpperCase() + key.substring (1));
        saveState.partNames.push_back (partNames[t].toStdString());
    }
    // Not a guard: the user bank "Into your bank" means, compared only when the window opens again (applyChoices).
    // Anything that replaces that bank advances the counter or the generation read above, so the save is refused anyway.
    bankFileAtOpen = pm.bankFile();
    partChosen = juce::jlimit (0, juce::jmax (0, schema.numTones() - 1), editedPart);

    whatGroup = std::make_unique<Group> (m::kWhatQuestion);
    whereGroup = std::make_unique<Group> (m::kWhereQuestion);
    programRadio = std::make_unique<RadioButton> (c.theme, m::kProgramChoice, kGroupWhat);
    toneRadio = std::make_unique<RadioButton> (c.theme, m::kToneChoice, kGroupWhat);
    programRadio->setExplanation (m::kProgramExplanation);
    toneRadio->setExplanation (m::kToneExplanation);
    partSwitch = std::make_unique<PartSwitch> (c.theme, partNames);
    partSwitch->set (partChosen, false);

    addAndMakeVisible (*whatGroup);
    addAndMakeVisible (*whereGroup);
    whatGroup->addAndMakeVisible (*programRadio);
    whatGroup->addAndMakeVisible (*toneRadio);
    whatGroup->addAndMakeVisible (*partSwitch);
    factoryNote = std::make_unique<FactoryNote> (c.theme, m::kFactoryLine);
    addChildComponent (*factoryNote);
    notice = std::make_unique<FactoryNote> (c.theme, m::kBankNotAvailable); // a readable text element too
    addChildComponent (*notice);
    addAndMakeVisible (nameField);
    whereGroup->addChildComponent (slotChooser);
    for (auto* b : { &cancelButton, &saveButton, &closeButton })
        addAndMakeVisible (*b);

    nameField.setTitle ("Name");
    nameField.setColour (juce::TextEditor::backgroundColourId, colour (Tok::BgWindow));
    nameField.setColour (juce::TextEditor::textColourId, colour (Tok::TextPrimary));
    nameField.setColour (juce::TextEditor::outlineColourId, colour (Tok::BgTrack));
    nameField.setColour (juce::TextEditor::focusedOutlineColourId, colour (Tok::Focus));
    nameField.setFont (c.theme.font (kText));
    nameField.setIndents (8, 7);
    nameField.onReturnKey = [this] { commit(); };
    nameField.onEscapeKey = [this] { cancel(); };
    slotChooser.setTitle ("Slot");
    for (int s = 0; s < static_cast<int> (saveState.positions.size()); ++s)
        slotChooser.addItem (utf8 (saveState.positions[static_cast<size_t> (s)]), s + 1);
    slotChooser.setSelectedId (m::defaultSlot (saveState) + 1, juce::dontSendNotification);
    slotChooser.onChange = [this] { refresh(); };
    cancelButton.setTitle ("Cancel: save nothing");
    closeButton.setTitle ("Close: save nothing");
    cancelButton.onClick = [this] { cancel(); };
    closeButton.onClick = [this] { cancel(); };
    saveButton.onClick = [this] { commit(); };

    programRadio->onClick = [this] {
        if (programRadio->getToggleState())
            chooseWhat (m::SaveWhat::Program);
    };
    toneRadio->onClick = [this] {
        if (toneRadio->getToggleState())
            chooseWhat (m::SaveWhat::Tone);
    };
    partSwitch->onChange = [this] (int p) { choosePart (p); };

    setHelp (*programRadio, "ui.save_what", "What", c.help);
    setHelp (*toneRadio, "ui.save_what", "What", c.help);
    setHelp (*partSwitch, "ui.save_what", "What", c.help);
    setHelp (nameField, "ui.save_name", "Name", c.help);
    setHelp (slotChooser, "ui.save_slot", "Slot", c.help);
    slotHelp = slotChooser.getDescription();

    // Keyboard and reading order: what, its part, the name, where (the slot after its own row), Cancel, Save, close.
    whatGroup->setExplicitFocusOrder (1);
    programRadio->setExplicitFocusOrder (1);
    toneRadio->setExplicitFocusOrder (2);
    partSwitch->setExplicitFocusOrder (3);
    nameField.setExplicitFocusOrder (2);
    whereGroup->setExplicitFocusOrder (3);
    cancelButton.setExplicitFocusOrder (4);
    saveButton.setExplicitFocusOrder (5);
    closeButton.setExplicitFocusOrder (6);

    whatChosen = m::SaveWhat::Program;
    placeChosen = m::defaultPlace (saveState, whatChosen);
    lastSuggested = utf8 (m::suggestedName (saveState, whatChosen, partChosen));
    nameField.setText (lastSuggested, false);
    rebuildPlaces();
    if (auto choices = a.takeSaveChoices()) // opened again after a failed save (R29)
        applyChoices (*choices);
    announce = [] (const juce::String& t) { juce::AccessibilityHandler::postAnnouncement (t, juce::AccessibilityHandler::AnnouncementPriority::medium); };
    built = true;
    presets.changes().addChangeListener (this);
}

SaveWindow::~SaveWindow()
{
    presets.changes().removeChangeListener (this);
}

void SaveWindow::applyChoices (const presets::PresetActions::SaveChoices& c)
{
    // R25 made exact: a window opened again belongs to the program of the window it replaces.
    if (c.epoch.has_value())
        epochAtOpen = *c.epoch;
    bankFileAtOpen = c.bankFile;
    choosePart (c.part);
    chooseWhat (c.what);
    // A place that is no longer offered (or "Into your bank" of another bank than the one chosen) is never replaced
    // silently: no place is chosen and the window says so above the places.
    const bool sameBank = c.place != m::SavePlace::YourBank || presets.bankFile() == c.bankFile;
    if (sameBank && m::offers (saveState, whatChosen, c.place))
        choosePlace (c.place);
    else
    {
        placeMissing = true;
        // Another bank of the user's shown than the one chosen before: say so (third review); otherwise no bank of
        // the user's is shown now.
        const bool otherUserBank = c.place == m::SavePlace::YourBank && presets.bankStatus() == presets::BankStatus::User
                                   && presets.bankFile() != juce::File() && presets.bankFile() != c.bankFile;
        notice->setMessage (otherUserBank ? m::kBankNotShown : m::kBankNotAvailable);
        notice->setVisible (true);
        setSize (kWidth, heightFor (placeRows.size()));
        resized();
    }
    chooseSlot (c.slot);
    nameField.setText (c.name, false);
    refresh();
}

void SaveWindow::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (! finished && presets.programEpoch() != epochAtOpen)
        giveUp();
}

void SaveWindow::giveUp()
{
    finished = true;
    presets.changes().removeChangeListener (this);
    const auto weak = actions;
    if (onClose)
        onClose();
    if (weak != nullptr)
        weak->tell (m::kProgramChanged, m::MessageKind::NotSaved); // R25: nothing was saved
}

juce::Component& SaveWindow::getPartSwitch() noexcept { return *partSwitch; }
juce::Component& SaveWindow::getWhatGroup() noexcept { return *whatGroup; }
juce::Component& SaveWindow::getWhereGroup() noexcept { return *whereGroup; }
juce::Button& SaveWindow::getWhatButton (model::SaveWhat w) noexcept { return w == m::SaveWhat::Tone ? *toneRadio : *programRadio; }

juce::Button* SaveWindow::getPlaceButton (model::SavePlace p) noexcept
{
    for (size_t i = 0; i < placeRows.size() && i < placeRadios.size(); ++i)
        if (placeRows[i].place == p)
            return placeRadios[i].get();
    return nullptr;
}

int SaveWindow::slot() const noexcept { return juce::jmax (0, slotChooser.getSelectedId() - 1); }

juce::String SaveWindow::nameText() const
{
    const auto n = nameField.getText().trim();
    return n.isNotEmpty() ? n : lastSuggested;
}

void SaveWindow::setNameText (const juce::String& n) { nameField.setText (n, false); }

juce::String SaveWindow::replacesText() const
{
    return ! placeMissing && placeChosen == m::SavePlace::YourBank ? utf8 (m::replacesText (saveState, slot())) : juce::String();
}

bool SaveWindow::noticeShown() const noexcept { return notice != nullptr && notice->isVisible(); }

juce::String SaveWindow::noticeText() const { return notice != nullptr ? notice->getMessage() : juce::String(); }

int SaveWindow::whereY() const noexcept { return kWhereY + (placeMissing || noticeShown() ? kFactoryH + kFactoryGap : 0); }

int SaveWindow::heightFor (size_t n) const
{
    return whereY() + static_cast<int> (n) * kRowStep + (factoryLineShown() ? kFactoryGap + kFactoryH : 0) + kBottomPad + kButtonH + kBottomPad;
}

void SaveWindow::rebuildPlaces()
{
    placeRows = m::placesFor (saveState, whatChosen);
    for (auto& r : placeRadios)
        whereGroup->removeChildComponent (r.get());
    placeRadios.clear();
    int order = 1;
    for (const auto& row : placeRows)
    {
        auto label = utf8 (row.label);
        if (row.place == m::SavePlace::YourBank)
        {
            // The bank's name is cut in the middle until the label fits its row, as confirmations do (R26); the radio's
            // accessible name keeps the whole name.
            const float room = static_cast<float> (kYourBankRadioW - 26);
            for (size_t limit = m::kMaxShownName; limit >= m::kMinShownName; --limit)
            {
                label = utf8 (m::yourBankLabel (saveState.bankName, limit));
                if (PreparedText::widthOf (label, fonts.textBold) <= room)
                    break;
            }
        }
        auto radio = std::make_unique<RadioButton> (ctx.theme, label, kGroupWhere);
        radio->setExplanation (utf8 (row.explanation));
        if (row.place == m::SavePlace::YourBank)
        {
            const auto whole = utf8 (m::yourBankLabel (saveState.bankName, std::numeric_limits<size_t>::max())); // the whole name
            radio->setTitle (row.explanation.empty() ? whole : whole + ", " + utf8 (row.explanation));
        }
        radio->setEnabled (row.enabled);
        radio->setExplicitFocusOrder (order++);
        setHelp (*radio, "ui.save_where", "Where", ctx.help);
        const auto rowPlace = row.place;
        auto* raw = radio.get();
        radio->onClick = [this, rowPlace, raw] {
            if (raw->getToggleState())
                choosePlace (rowPlace);
        };
        whereGroup->addAndMakeVisible (*radio);
        if (rowPlace == m::SavePlace::YourBank)
            slotChooser.setExplicitFocusOrder (order++);
        placeRadios.push_back (std::move (radio));
    }
    if (! m::offers (saveState, whatChosen, placeChosen))
        placeChosen = m::defaultPlace (saveState, whatChosen);
    setSize (kWidth, heightFor (placeRows.size()));
    refresh();
    resized();
}

void SaveWindow::refresh()
{
    programRadio->setToggleState (whatChosen == m::SaveWhat::Program, juce::dontSendNotification);
    toneRadio->setToggleState (whatChosen == m::SaveWhat::Tone, juce::dontSendNotification);
    partSwitch->setEnabled (whatChosen == m::SaveWhat::Tone);
    for (size_t i = 0; i < placeRows.size() && i < placeRadios.size(); ++i)
        placeRadios[i]->setToggleState (! placeMissing && placeRows[i].place == placeChosen, juce::dontSendNotification);
    const bool yourBank = getPlaceButton (m::SavePlace::YourBank) != nullptr;
    const bool yourBankChosen = yourBank && ! placeMissing && placeChosen == m::SavePlace::YourBank;
    slotChooser.setVisible (yourBank);
    slotChooser.setEnabled (yourBankChosen);
    saveButton.setButtonText (utf8 (m::saveButtonText (placeChosen)));
    saveButton.setTitle (saveButton.getButtonText());
    saveButton.setEnabled (! placeMissing); // nothing to save into until a place is chosen
    // R14 for a screen reader: the program the chosen slot replaces is the chooser's description, announced when it changes.
    const auto description = yourBankChosen ? replacesText() : slotHelp;
    if (description != slotChooser.getDescription())
    {
        slotChooser.setDescription (description);
        if (auto* h = slotChooser.getAccessibilityHandler())
            h->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
        if (built && yourBankChosen && announce)
            announce (description); // the program the save would replace now
    }
    layoutText();
    repaint();
}

void SaveWindow::chooseWhat (model::SaveWhat w)
{
    const bool same = w == whatChosen;
    whatChosen = w;
    if (nameField.getText() == lastSuggested)
    {
        lastSuggested = utf8 (m::suggestedName (saveState, whatChosen, partChosen));
        nameField.setText (lastSuggested, false);
    }
    if (same)
    {
        refresh();
        return;
    }
    placeChosen = m::defaultPlace (saveState, whatChosen);
    rebuildPlaces();
}

bool SaveWindow::choosePlace (model::SavePlace p)
{
    if (! m::offers (saveState, whatChosen, p))
    {
        refresh();
        return false;
    }
    placeChosen = p;
    placeMissing = false;
    if (noticeShown())
    {
        // "Choose where to save" is answered: the notice goes and the window returns to its usual height.
        notice->setVisible (false);
        setSize (kWidth, heightFor (placeRows.size()));
        resized();
    }
    refresh();
    return true;
}

void SaveWindow::chooseSlot (int s)
{
    slotChooser.setSelectedId (juce::jlimit (0, static_cast<int> (saveState.positions.size()) - 1, s) + 1, juce::dontSendNotification);
    refresh();
}

void SaveWindow::choosePart (int p)
{
    partChosen = juce::jlimit (0, juce::jmax (0, static_cast<int> (saveState.partNames.size()) - 1), p);
    partSwitch->set (partChosen, false);
    if (nameField.getText() == lastSuggested)
    {
        lastSuggested = utf8 (m::suggestedName (saveState, whatChosen, partChosen));
        nameField.setText (lastSuggested, false);
    }
    refresh();
}

void SaveWindow::visibilityChanged()
{
    if (isVisible() || finished)
        return;
    finished = true;
    presets.changes().removeChangeListener (this);
}

void SaveWindow::cancel()
{
    finished = true;
    presets.changes().removeChangeListener (this);
    if (onClose)
        onClose();
}

void SaveWindow::commit()
{
    if (finished || placeMissing || ! m::offers (saveState, whatChosen, placeChosen))
        return;
    if (presets.programEpoch() != epochAtOpen) // R25: at the moment of writing, again
    {
        giveUp();
        return;
    }
    // Everything the save needs is taken from the window before it closes (the window is not touched afterwards).
    const auto weak = actions;
    const presets::PresetActions::SaveChoices choices { whatChosen, placeChosen, slot(), partChosen, nameText(), epochAtOpen, bankFileAtOpen };
    const auto generation = generationAtOpen;
    presets::PresetActions::SaveGuard guard;
    guard.epoch = epochAtOpen;
    guard.onFailed = [weak, choices] { // R29: a failed save opens the window again with the user's choices
        if (weak != nullptr)
            weak->reopenSaveWindow (choices);
    };
    finished = true;
    presets.changes().removeChangeListener (this);
    if (onClose)
        onClose(); // closes first: the focus goes back to the control that opened the window before anything is said
    if (weak == nullptr)
        return;
    switch (choices.place)
    {
        case m::SavePlace::YourBank: weak->storeInSlot (choices.slot, choices.name, generation, guard); break;
        case m::SavePlace::BankFile: weak->saveIntoBankFile (choices.name, guard); break;
        case m::SavePlace::NewBank: weak->saveIntoNewBank (choices.name, guard); break;
        case m::SavePlace::ProgramFile: weak->saveProgramFile (choices.name, guard); break;
        case m::SavePlace::ToneFile: weak->saveToneFile (choices.part, choices.name, guard); break;
    }
}

void SaveWindow::mouseDown (const juce::MouseEvent&)
{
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
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> SaveWindow::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::dialogWindow);
}

void SaveWindow::resized()
{
    closeButton.setBounds (kWidth - 36, 6, 26, 24);
    whatGroup->setBounds (kX, kWhatY, kInnerW, kRowStep + kRadioH);
    programRadio->setBounds (0, 0, 150, kRadioH);
    toneRadio->setBounds (0, kRowStep, 150, kRadioH);
    partSwitch->setBounds (kPartSwitchX, kRowStep + 1, kPartSwitchW, kRadioH - 2);
    nameField.setBounds (kNameFieldX, kNameY, kNameFieldW, kNameH);
    whereGroup->setBounds (kX, whereY(), kInnerW, static_cast<int> (placeRows.size()) * kRowStep);
    for (size_t i = 0; i < placeRadios.size() && i < placeRows.size(); ++i)
    {
        const int y = static_cast<int> (i) * kRowStep;
        const bool yourBank = placeRows[i].place == m::SavePlace::YourBank;
        placeRadios[i]->setBounds (0, y, yourBank ? kYourBankRadioW : kExplanationX - 16, kRadioH);
        if (yourBank)
            slotChooser.setBounds (kSlotX, y + 2, kSlotW, kRadioH - 4);
    }
    const int buttonsY = getHeight() - kBottomPad - kButtonH;
    saveButton.setBounds (kWidth - kX - kButtonW, buttonsY, kButtonW, kButtonH);
    cancelButton.setBounds (kWidth - kX - 2 * kButtonW - 12, buttonsY, kButtonW, kButtonH);
    layoutText();
}

void SaveWindow::layoutText()
{
    const auto f = [] (int x, int y, int w, int h) { return juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y), static_cast<float> (w), static_cast<float> (h)); };
    titleText.setLine (m::kSaveTitle, titleFont, f (16, 0, 300, kTitleH), juce::Justification::centredLeft);
    whatText.setLine (m::kWhatQuestion, fonts.text, f (kX, kWhatQuestionY, kInnerW, 18), juce::Justification::centredLeft);
    nameCaption.setLine (m::kNameLabel, fonts.text, f (kX, kNameY, kNameFieldX - kX, kNameH), juce::Justification::centredLeft);
    whereText.setLine (m::kWhereQuestion, fonts.text, f (kX, kWhereQuestionY, kInnerW, 18), juce::Justification::centredLeft);
    programExplanation.setLine (m::kProgramExplanation, fonts.text, f (kX + 170, kWhatY, kInnerW - 170, kRadioH), juce::Justification::centredLeft);
    toneExplanation.setLine (m::kToneExplanation, fonts.text, f (kX + 170, kWhatY + kRowStep, kPartSwitchX - 180, kRadioH), juce::Justification::centredLeft);
    placeExplanations.resize (placeRows.size());
    for (size_t i = 0; i < placeRows.size(); ++i)
    {
        const int y = whereY() + static_cast<int> (i) * kRowStep;
        const bool yourBank = placeRows[i].place == m::SavePlace::YourBank;
        // Your bank's row: the "Replaces ..." text of the chosen slot stands where the explanation would.
        placeExplanations[i].setLine (yourBank && ! placeMissing && placeChosen == m::SavePlace::YourBank ? juce::String() : utf8 (placeRows[i].explanation), fonts.text,
                                      f (kX + kExplanationX, y, kInnerW - kExplanationX, kRadioH), juce::Justification::centredLeft);
        if (yourBank)
            replaces.setLine (replacesText(), fonts.text, f (kX + kExplanationX, y, kInnerW - kExplanationX, kRadioH), juce::Justification::centredLeft);
    }
    if (getPlaceButton (m::SavePlace::YourBank) == nullptr)
        replaces.clear();
    const int factoryY = whereY() + static_cast<int> (placeRows.size()) * kRowStep + kFactoryGap;
    factoryBox = f (kX, factoryY, kInnerW, kFactoryH);
    if (notice != nullptr && notice->isVisible())
        notice->setBounds (kX, kWhereY, kInnerW, kFactoryH); // above the places
    if (factoryNote != nullptr)
    {
        factoryNote->setVisible (factoryLineShown());
        factoryNote->setBounds (factoryBox.toNearestInt());
    }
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
    whatText.draw (g);
    nameCaption.draw (g);
    whereText.draw (g);
    g.setColour (colour (Tok::TextSecondary));
    programExplanation.draw (g);
    toneExplanation.draw (g);
    for (size_t i = 0; i < placeExplanations.size() && i < placeRows.size(); ++i)
    {
        g.setColour (placeRows[i].enabled ? colour (Tok::TextSecondary) : colour (Tok::TextDisabled));
        placeExplanations[i].draw (g);
    }
    g.setColour (colour (Tok::Warn));
    replaces.draw (g);
}

// =================================================================================================
// Wiring
// =================================================================================================

void connectSaveFlow (EditorFrame& frame, UiContext& ctx, presets::PresetBar& bar, BrowserPage& browser, std::function<int()> editedPart)
{
    const juce::Component::SafePointer<EditorFrame> safeFrame (&frame);
    const juce::Component::SafePointer<BrowserPage> safeBrowser (&browser);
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
        a->setSaveWindowOpener ([safeFrame, &ctx, a, editedPart] (juce::Component& opener) {
            if (safeFrame == nullptr)
                return;
            auto window = std::make_unique<SaveWindow> (ctx, *a, editedPart ? editedPart() : 0);
            window->onClose = [safeFrame] {
                if (safeFrame != nullptr)
                    safeFrame->closeDialog();
            };
            safeFrame->openDialog (std::move (window), &opener);
        });
        a->onProgramFile = [safeBrowser] {
            if (safeBrowser != nullptr)
                safeBrowser->noteProgramFile();
        };
    }
}
} // namespace vs::ui
