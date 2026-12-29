#pragma once

// The Save window (docs/architecture.md 6b.6; docs/ui/save-design.md, D1 "window"; R11, R12, R14): a small dialog
// inside the editor window, opened by Save when it does not store in place, by "Save as..." in the Browser and by
// Save... in the top bar. It asks what to save (the program or one tone), its name, and where it goes; it never
// offers the factory bank. Nothing is written until its last button ("Save", or "Save..." when a file dialog
// follows); Esc, Cancel and the close button write nothing. What it offers, its default and its texts come from the
// JUCE-free model common/ui/models/SaveModel.h.
//
// Keyboard (9.2.5): the window keeps the focus inside it (Tab and Shift+Tab cycle through its controls in reading
// order); the arrow keys move through a radio group; Esc closes it from any control, and the focus goes back to the
// control that opened it. Screen readers: role dialog "Save"; two radio groups named by their questions, each radio
// named by its label and explanation; the name field, the part switch and the slot chooser are named.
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
#include <optional>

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
    /** `actions`: the flows of the control that opened the window (its confirmations and errors go where that
        control's go). `editedPart`: the part the editor shows (the tone switch starts there). */
    SaveWindow (UiContext& ctx, presets::PresetActions& actions, int editedPart);
    ~SaveWindow() override;

    static constexpr int kWidth = 640;
    /** How long a confirmation stays in the help line (R13). */
    static constexpr int kMessageMs = 8000;

    /** Called when the window should close (Esc, Cancel, the close button, after Save). */
    std::function<void()> onClose;

    // ---- State and actions (tests drive these as a click or a key does) ----
    model::SaveWhat what() const noexcept { return whatChosen; }
    /** The place chosen; empty while none is (a window opened again whose place is not offered now: R25 made exact). */
    std::optional<model::SavePlace> place() const noexcept
    {
        return placeMissing ? std::optional<model::SavePlace>() : std::optional<model::SavePlace> (placeChosen);
    }
    /** True while the window says above the places that the place chosen before is not offered now (until a place is
        chosen). */
    bool noticeShown() const noexcept;
    /** The notice's text: model::kBankNotAvailable, or model::kBankNotShown when another bank of the user's is shown
        than the one chosen before. */
    juce::String noticeText() const;
    void chooseWhat (model::SaveWhat w);
    /** False (and nothing changes) for a place that is not offered or not enabled now. */
    bool choosePlace (model::SavePlace p);
    int slot() const noexcept;
    void chooseSlot (int slot);
    int part() const noexcept { return partChosen; }
    void choosePart (int part);
    juce::String nameText() const;
    void setNameText (const juce::String& n);
    /** The program the window was opened for (PresetManager::programEpoch()). When it changes (a host or MIDI program
        change, a session restore, another editor action) the window closes and writes nothing (R25). */
    std::uint32_t openedForEpoch() const noexcept { return epochAtOpen; }
    /** The slot chooser's accessible description: "Replaces ..." while "Into your bank" is chosen (R14), else the help. */
    juce::String slotDescription() const { return slotChooser.getDescription(); }
    /** How a change of what the chosen slot replaces is announced to a screen reader (R14, "Screen reader"; not when the
        window opens: its focus is read then). Default: juce::AccessibilityHandler::postAnnouncement. Tests observe it. */
    void setAnnouncer (std::function<void (const juce::String&)> announcer) { announce = std::move (announcer); }
    /** The last button: saves to the chosen place (after closing the window). Nothing while no place is chosen. */
    void commit();
    /** Esc, Cancel, the close button: writes nothing. */
    void cancel();
    /** Hidden (the frame closed the window without commit or cancel): it no longer acts on the manager's changes,
        so a window that is gone never says that nothing was saved. */
    void visibilityChanged() override;

    const model::SaveState& state() const noexcept { return saveState; }
    /** The rows of "Where should it go?" shown now. */
    const std::vector<model::PlaceRow>& rows() const noexcept { return placeRows; }
    juce::String replacesText() const;
    juce::String saveButtonText() const { return saveButton.getButtonText(); }
    bool factoryLineShown() const noexcept { return model::showsFactoryLine (saveState); }

    juce::Button& getSaveButton() noexcept { return saveButton; }
    juce::Button& getCancelButton() noexcept { return cancelButton; }
    juce::Button& getCloseButton() noexcept { return closeButton; }
    juce::TextEditor& getNameField() noexcept { return nameField; }
    juce::ComboBox& getSlotChooser() noexcept { return slotChooser; }
    juce::Component& getPartSwitch() noexcept;
    juce::Button& getWhatButton (model::SaveWhat w) noexcept;
    /** The radio of a place (nullptr if that row is not shown). */
    juce::Button* getPlaceButton (model::SavePlace p) noexcept;
    juce::Component& getWhatGroup() noexcept;
    juce::Component& getWhereGroup() noexcept;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusLost (FocusChangeType) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    class RadioButton;
    class FactoryNote;
    class PartSwitch;
    class Group;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    /** The program was replaced: closes without writing and says so (R25). */
    void giveUp();
    void applyChoices (const presets::PresetActions::SaveChoices& choices);
    void rebuildPlaces();
    void refresh();
    void layoutText();
    int heightFor (size_t rows) const;
    /** Where the rows of "Where should it go?" start (below the notice when it is shown). */
    int whereY() const noexcept;

    UiContext& ctx;
    juce::WeakReference<presets::PresetActions> actions;
    presets::PresetManager& presets;
    model::SaveState saveState;
    std::uint32_t generationAtOpen = 0, epochAtOpen = 0;
    juce::File bankFileAtOpen; // the user bank shown when the window opened (or the first window, if opened again)
    bool finished = false;  // closed by commit, cancel or giveUp: the manager's changes no longer concern it
    bool placeMissing = false; // opened again (R29) with a place that is not offered now: none is chosen until the user does
    juce::String slotHelp;
    std::function<void (const juce::String&)> announce;
    bool built = false; // the constructor has finished: changes from now on are the user's (announced)
    model::SaveWhat whatChosen = model::SaveWhat::Program;
    model::SavePlace placeChosen = model::SavePlace::ProgramFile;
    int partChosen = 0;
    juce::String lastSuggested;
    std::vector<model::PlaceRow> placeRows;

    PaintFonts fonts;
    juce::Font titleFont;
    std::unique_ptr<Group> whatGroup, whereGroup;
    std::unique_ptr<RadioButton> programRadio, toneRadio;
    std::unique_ptr<PartSwitch> partSwitch;
    std::vector<std::unique_ptr<RadioButton>> placeRadios;
    juce::TextEditor nameField;
    juce::ComboBox slotChooser;
    juce::TextButton cancelButton { model::kCancel }, saveButton { "Save" }, closeButton { "x" };

    // Prepared text: paint() allocates nothing (9.5).
    PreparedText titleText, whatText, nameCaption, whereText, programExplanation, toneExplanation, replaces;
    std::vector<PreparedText> placeExplanations;
    juce::Rectangle<float> factoryBox;
    std::unique_ptr<FactoryNote> factoryNote, notice;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaveWindow)
};

/** Wires an editor's save flow (one call per editor): the bar's and the Browser's Save open the Save window in
    `frame`, their confirmations go to the frame's help line (kMessageMs), and the Browser learns when a program
    file was loaded or saved. `editedPart`: the part the editor shows. */
void connectSaveFlow (EditorFrame& frame, UiContext& ctx, presets::PresetBar& bar, BrowserPage& browser, std::function<int()> editedPart);
} // namespace vs::ui
