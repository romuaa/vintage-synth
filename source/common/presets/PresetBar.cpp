#include "common/presets/PresetBar.h"

#include "common/ui/ClickFocus.h"
#include "common/ui/Theme.h"
#include "common/ui/models/SaveModel.h"

namespace vs::presets
{
/** The program name as a button: opens the program menu on a click, Enter or Space. */
class PresetBar::NameButton final : public juce::Button
{
public:
    // No name or title: a screen reader then speaks the button text (the program name), and the
    // editor's layout snapshots keep their text-free form.
    NameButton() : juce::Button ({})
    {
        setDescription ("Opens a list of the programs of this bank, grouped by category");
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false); // space is the host's after a click (ClickFocus.h)
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        ui::focusSurfaceOf (*this);
        juce::Button::mouseDown (e);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (isEnabled() && (k.isKeyCode (juce::KeyPress::returnKey) || k.isKeyCode (juce::KeyPress::spaceKey)))
        {
            if (onClick)
                onClick(); // at once (triggerClick would post it)
            return true;
        }
        return false;
    }

    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto r = getLocalBounds().toFloat();
        const auto base = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
        g.setColour (down ? base.brighter (0.25f) : (highlighted ? base.brighter (0.15f) : base.brighter (0.07f)));
        g.fillRoundedRectangle (r, ui::metrics::kRadiusControl);
        if (hasKeyboardFocus (false))
        {
            g.setColour (ui::colour (ui::Tok::Focus));
            g.drawRoundedRectangle (r.reduced (1.0f), ui::metrics::kRadiusControl, 2.0f);
        }
        auto textArea = r.reduced (8.0f, 0.0f);
        g.setColour (getLookAndFeel().findColour (juce::Label::textColourId));
        g.setFont (nameFont);
        g.drawText (getButtonText(), textArea.withTrimmedRight (16.0f), juce::Justification::centredLeft, true);
        g.setFont (chevronFont);
        g.drawText (chevron, textArea.removeFromRight (14.0f), juce::Justification::centred, false);
    }

private:
    // Made once: paint() allocates nothing (docs/architecture.md 9.5).
    const juce::Font nameFont { juce::FontOptions (ui::metrics::kTextPresetName, juce::Font::bold) };
    const juce::Font chevronFont { juce::FontOptions (ui::metrics::kTextChevron) };
    const juce::String chevron { "v" };
};

PresetBar::PresetBar (PresetManager& manager) : presets (manager), actions (manager)
{
    nameButton = std::make_unique<NameButton>();
    for (auto* b : { &previous, &next, &more, &save, &init })
        addAndMakeVisible (*b);
    for (auto* l : { &bankLabel, &positionLabel })
    {
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (*l);
    }
    addAndMakeVisible (*nameButton); // last: the child order is part of the layout snapshots
    positionLabel.setJustificationType (juce::Justification::centred);

    // Button callbacks run synchronously on a click, while the bar exists: `this` is safe there.
    // Everything asynchronous (menus, file choosers) holds a SafePointer and checks it first.
    previous.onClick = [this] { presets.selectPrevious(); };
    next.onClick = [this] { presets.selectNext(); };
    init.onClick = [this] { actions.newBlankProgram(); };
    more.onClick = [this] { actions.showMoreMenu (more); };
    save.onClick = [this] { actions.save (save); }; // into its slot, else the Save window (R40)
    nameButton->onClick = [this] { showProgramMenu(); };
    previous.setTooltip ("Previous program");
    next.setTooltip ("Next program");
    save.setTitle ("Save"); // stays while the button reads "Saved"
    init.setTooltip ("Initialise: every parameter at its default");

    presets.changes().addChangeListener (this);
    refresh();
    startTimerHz (kPollHz);
}

PresetBar::~PresetBar()
{
    stopTimer();
    presets.changes().removeChangeListener (this);
}

juce::String PresetBar::bankText() const
{
    switch (presets.bankStatus())
    {
        case BankStatus::Missing: return bankUnavailableText (presets);
        case BankStatus::Pending: return presets.bankName() + " (loading)";
        case BankStatus::Factory:
        case BankStatus::User: break;
    }
    return presets.bankName();
}

juce::String PresetBar::positionText() const
{
    // Shown next to the current program's name: its own slot, not a host request still queued (R31).
    return presets.isDetached() ? juce::String ("--") : presets.positionName (presets.linkedIndex());
}

juce::String PresetBar::describe() const
{
    return bankText() + "  " + positionText() + "  " + presets.currentName() + (presets.isModified() ? " *" : "");
}

void PresetBar::refresh()
{
    // Label::setText only repaints when the text changed, so calling this often is cheap.
    bankLabel.setText (bankText(), juce::dontSendNotification);
    positionLabel.setText (positionText(), juce::dontSendNotification);
    nameButton->setButtonText (presets.currentName() + (presets.isModified() ? " *" : ""));
}

void PresetBar::showSaved()
{
    savedPolls = kSavedPolls;
    save.setButtonText (ui::model::kSaved);
    if (onSavedShown)
        onSavedShown (true);
}

void PresetBar::poll()
{
    refresh(); // the modified mark is set from any thread
    if (savedPolls > 0 && --savedPolls == 0)
    {
        save.setButtonText ("Save");
        if (onSavedShown)
            onSavedShown (false);
    }
    if (++polls >= kRefreshPolls)
    {
        polls = 0;
        presets.refreshUserBank();
    }
}

void PresetBar::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void PresetBar::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId).darker (0.3f));
}

void PresetBar::setCompactLayout (bool compact)
{
    compactLayout = compact;
    init.setVisible (! compact); // Init is a button of the Browser page there
    resized();
}

void PresetBar::resized()
{
    auto r = getLocalBounds().reduced (4, 3);
    const int button = 28;
    previous.setBounds (r.removeFromLeft (button));
    r.removeFromLeft (2);
    next.setBounds (r.removeFromLeft (button));
    r.removeFromLeft (6);
    if (compactLayout)
    {
        // The name takes all the room that is left: < > position | bank | NAME | More Save
        save.setBounds (r.removeFromRight (52));
        r.removeFromRight (6);
        more.setBounds (r.removeFromRight (52));
        r.removeFromRight (6);
        positionLabel.setBounds (r.removeFromLeft (28));
        bankLabel.setBounds (r.removeFromLeft (56));
        r.removeFromLeft (2);
        nameButton->setBounds (r);
        return;
    }
    init.setBounds (r.removeFromRight (48));
    r.removeFromRight (4);
    save.setBounds (r.removeFromRight (64));
    r.removeFromRight (4);
    more.setBounds (r.removeFromRight (64));
    r.removeFromRight (6);
    bankLabel.setBounds (r.removeFromLeft (juce::jmin (150, r.getWidth() / 3)));
    positionLabel.setBounds (r.removeFromLeft (36));
    nameButton->setBounds (r);
}

juce::Button& PresetBar::getNameButton() noexcept
{
    return *nameButton;
}

ui::model::ProgramMenu PresetBar::programMenuModel() const
{
    return ui::model::programMenu (slotInfos (presets), positionNames (presets), presets.isDetached() ? -1 : presets.linkedIndex(),
                                   bankUnavailableText (presets));
}

void PresetBar::showProgramMenu()
{
    presets.refreshUserBank(); // R44: the menu names what the bank's file holds now
    const auto model = programMenuModel();
    const auto addEntries = [] (juce::PopupMenu& menu, const ui::model::MenuGroup& group) {
        for (const auto& e : group.entries)
            menu.addItem (e.slot + 1, juce::String::fromUTF8 (e.text.c_str()), e.enabled, e.ticked);
    };
    juce::PopupMenu menu;
    if (model.flat())
        addEntries (menu, model.groups.front());
    else
        for (const auto& group : model.groups)
        {
            juce::PopupMenu sub;
            addEntries (sub, group);
            menu.addSubMenu (juce::String::fromUTF8 (group.label.c_str()), sub);
        }
    if (onOpenBrowser)
    {
        menu.addSeparator();
        menu.addItem (kOpenBrowserChoice, "Open Browser");
    }
    // The program menu selects by slot index: if the bank changes while it is open, the choice is refused.
    actions.runMenu (std::move (menu), *nameButton,
                     [safe = juce::Component::SafePointer<PresetBar> (this), gen = presets.bankGeneration()] (int choice) {
                         handleProgramMenuResult (safe, choice, gen);
                     },
                     nameButton->getWidth());
}

void PresetBar::handleProgramMenuResult (juce::Component::SafePointer<PresetBar> bar, int choice, std::optional<std::uint32_t> generation)
{
    if (choice == 0 || bar == nullptr)
        return;
    if (choice != kOpenBrowserChoice && bar->actions.bankChangedSince (generation, "The bank changed; nothing was loaded."))
        return;
    if (choice == kOpenBrowserChoice)
    {
        if (bar->onOpenBrowser)
            bar->onOpenBrowser();
    }
    else if (choice >= 1 && choice <= bar->presets.bankSize())
        bar->presets.selectProgram (choice - 1);
}
} // namespace vs::presets
