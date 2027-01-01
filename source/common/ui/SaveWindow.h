#pragma once

// The Save window (docs/architecture.md 6b.7; docs/ui/user-bank-design.md, section 3; R40, R41, R45, R48): a small dialog
// inside the editor window, opened by Save when it does not store in place and by "Save as new...". It has one field, the
// name, and one of four states (PresetActions::SaveQuestion):
//   a new program    "Goes into User A4, the first free slot."
//   another version  the program's slot holds another version by now: "Keep both" (chosen) or "Replace the one in ..."
//   User is full     a list of its programs; nothing is chosen, and Replace is disabled until one is
//   cannot be read   no field: why, "Show the file" and Close
// More... offers the files the sound can be saved to instead. Nothing is written until the last button; Esc, Cancel and the
// close button write nothing. The texts come from the JUCE-free model common/ui/models/SaveModel.h; what is stored where,
// and the facts a question names, are PresetActions'.
//
// Keyboard (9.2.5): the window keeps the focus inside it (Tab and Shift+Tab cycle through its controls in reading order).
// Opened with a key, the name field has the focus with its text selected; opened with a press, the window itself has it.
// Return saves from the field and from the window; Esc closes it from any control, and the focus goes back to the
// control that opened it. Screen readers: role dialog "Save"; every text is a text element; the line that says where the
// program goes is part of the name field's description; the two choices are a radio group named by the question.
//
// connectSaveFlow wires an editor's top bar and Browser to its frame: Save opens this window in the frame, and every
// confirmation goes to the frame's help line for 8 seconds.

#include "common/presets/PresetActions.h"
#include "common/ui/PaintFonts.h"
#include "common/ui/PreparedText.h"
#include "common/ui/controls/BoundComponent.h"
#include "common/ui/models/SaveModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>

namespace vs::presets
{
class PresetBar;
}

namespace vs::ui
{
class EditorFrame;
class BrowserPage;

class SaveWindow final : public juce::Component,
                         private juce::ChangeListener
{
public:
    /** `actions`: the flows of the control that opened the window (its confirmations and errors go where that control's
        go); the window asks what they give it (takeSaveChoices). */
    SaveWindow (UiContext& ctx, presets::PresetActions& actions);
    ~SaveWindow() override;

    static constexpr int kWidth = 560;
    /** How long a confirmation stays in the help line (R13). */
    static constexpr int kMessageMs = 8000;

    /** Called when the window should close (Esc, Cancel, the close button, after Save). */
    std::function<void()> onClose;

    // ---- State and actions (tests drive these as a click or a key does) ----
    const presets::PresetActions::SaveQuestion& question() const noexcept { return asked; }
    model::SaveAsk ask() const noexcept { return asked.ask; }
    /** Another version: false "Keep both" (the start), true "Replace the one in ...". */
    bool replaces() const noexcept { return replaceChosen; }
    void chooseReplace (bool shouldReplace);
    /** User is full: the slot of the program chosen in the list, -1 while none is. */
    int chosenProgram() const noexcept;
    void chooseProgram (int slot);
    juce::String nameText() const;
    void setNameText (const juce::String& n);
    /** The program the window was opened for (PresetManager::programEpoch()). When it changes (a host or MIDI program
        change, a session restore, another editor action) the window closes and writes nothing (R25). */
    std::uint32_t openedForEpoch() const noexcept { return epochAtOpen; }
    /** Whether the last button can save now. */
    bool canSave() const;
    /** The last button: saves as chosen (after closing the window). Nothing while it cannot save. */
    void commit();
    /** Esc, Cancel, the close button: writes nothing. */
    void cancel();
    /** The More... button's menu, and a choice of it: the file dialog, after closing the window. */
    void showMore();
    void saveToFile (int choice);
    /** Hidden (the frame closed the window without commit or cancel): it no longer acts on the manager's changes,
        so a window that is gone never says that nothing was saved. */
    void visibilityChanged() override;

    /** The current program when the window opened. */
    struct ProgramNow
    {
        bool userBank = false; // a slot of User or of a bank file is meant by `currentSlot` ...
        bool linked = false;   // ... when this is set
        bool factory = false;  // a factory program
        int currentSlot = 0;
        std::string bankName, programName;
    };
    const ProgramNow& state() const noexcept { return programNow; }
    /** The line under the name: where the program goes, or the question ("" while not shown). */
    juce::String targetText() const;
    bool factoryLineShown() const noexcept;
    /** The two texts of a bank that cannot be read ("" while not shown). */
    juce::String unreadableMessage() const;
    juce::String reasonMessage() const;

    juce::Button& getSaveButton() noexcept { return saveButton; }
    juce::Button& getCancelButton() noexcept { return cancelButton; }
    juce::Button& getCloseButton() noexcept { return closeButton; }
    juce::Button& getMoreButton() noexcept { return moreButton; }
    juce::Button& getShowFileButton() noexcept { return showFileButton; }
    juce::TextEditor& getNameField() noexcept { return nameField; }
    juce::ComboBox& getProgramList() noexcept { return programList; }
    juce::Component& getChoiceGroup() noexcept;
    juce::Button& getKeepButton() noexcept;
    juce::Button& getReplaceButton() noexcept;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusLost (FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    class RadioButton;
    class TextBlock;
    class Group;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    /** No longer acts on the manager's changes. */
    void finish();
    /** The program was replaced: closes without writing and says so (R25). */
    void giveUp();
    /** Shows the state of `q`: its controls, texts and size. */
    void setQuestion (presets::PresetActions::SaveQuestion q);
    /** The lines, the choice and the last button, from the state now. */
    void refresh();
    bool canKeepBoth() const;
    int bodyBottom() const;
    presets::PresetActions::SaveChoices choices() const;
    juce::String fittedLine (const std::function<std::string (size_t)>& build, int width, const juce::Font& font) const;

    juce::WeakReference<presets::PresetActions> actions;
    presets::PresetManager& presets;
    presets::PresetActions::SaveQuestion asked;
    ProgramNow programNow;
    std::uint32_t epochAtOpen = 0, seenUserBank = 0;
    bool finished = false; // closed by commit, cancel or giveUp: the manager's changes no longer concern it
    bool replaceChosen = false;
    juce::String lastSuggested, nameHelp;

    PaintFonts fonts;
    juce::Font titleFont;
    std::unique_ptr<TextBlock> targetLine, factoryLine, unreadableText, reasonText;
    std::unique_ptr<Group> choiceGroup;
    std::unique_ptr<RadioButton> keepRadio, replaceRadio;
    juce::TextEditor nameField;
    juce::ComboBox programList;
    juce::TextButton moreButton { model::kMore }, showFileButton { model::kShowFile }, cancelButton { model::kCancel }, saveButton { "Save" },
        closeButton { "x" };

    PreparedText titleText, nameCaption; // paint() allocates nothing (9.5)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaveWindow)
};

/** Wires an editor's save flow (one call per editor): the bar's and the Browser's Save open the Save window in
    `frame`, their confirmations go to the frame's help line (kMessageMs), both Save buttons say "Saved" after a
    program was stored, and the Browser selects its slot and learns when a program file was loaded or saved. */
void connectSaveFlow (EditorFrame& frame, UiContext& ctx, presets::PresetBar& bar, BrowserPage& browser);
} // namespace vs::ui
