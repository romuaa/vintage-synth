#pragma once

// The file dialogs, menus and save/load flows of the preset UI (docs/architecture.md 9.1.1, 9.3.7, 6b.6), shared
// by the top bar and the Browser of both plugins. All logic about banks and programs lives in PresetManager; this
// class asks for a file or a menu choice, calls the manager, and says what happened.
//
// Saving (6b.6; the rules of docs/ui/save-design.md):
//   - save(): in place only into the slot of the user's own bank the program is linked to (R11); in every other
//     case it opens the Save window (through the opener the editor installs), the same as "Save as...". Nothing is
//     written until the user has chosen the place.
//   - The Save window calls storeInSlot, saveIntoBankFile, saveIntoNewBank, saveProgramFile and saveToneFile.
//   - After every successful save one sentence goes to the message handler (R13, R19): what was saved, where, and
//     what is current now. A failure goes to the error handler only. A save whose manager call returns a message
//     (also "the file was written, but a session was restored meanwhile") is reported as an error, never confirmed.
//
// Dialogs and menus are asynchronous (never modal), start in the user preset folders without creating them, and
// are never shown by tests (tests install a FileSource and a MenuRunner). An owner (the bar, the Browser page)
// holds one PresetActions as a member; every asynchronous callback holds a weak reference to it and does nothing
// once it is gone (the editor closed while a menu or dialog was open) or when the result is "dismissed".
// Bank and program files are read only through the manager's bounded reader and strict parser.

#include "common/presets/PresetManager.h"
#include "common/ui/models/ProgramModels.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

namespace vs::presets
{
class PresetActions
{
public:
    explicit PresetActions (PresetManager& manager);
    ~PresetActions();

    /** What a file dialog is asked for (a test's FileSource answers it without showing anything). */
    struct FileRequest
    {
        bool save = false;
        juce::String title;
        juce::File folder;      // the user folder (may not exist: then the dialog's default place is used)
        juce::String pattern;   // load: "*.vsprog"
        juce::String extension; // save: ".vsprog"
        juce::String suggestedName; // save: the file name without extension
    };
    /** Delivers the chosen file, or never calls back (cancelled). Default: an asynchronous juce::FileChooser. */
    using FileSource = std::function<void (const FileRequest&, std::function<void (const juce::File&)>)>;
    void setFileSource (FileSource source) { fileSource = std::move (source); }
    /** Where an error message goes. Default: an asynchronous alert box. */
    void setErrorHandler (std::function<void (const juce::String&)> handler) { onError = std::move (handler); }
    /** Where a confirmation goes (R13: the editor shows it in the help line). Default: nowhere. */
    void setMessageHandler (std::function<void (const juce::String&)> handler) { onMessage = std::move (handler); }
    /** Opens the Save window; `opener` is the control that asked (focus goes back to it). Installed by the editor
        (ui::connectSaveFlow). Without one, Save and Save as fall back to the program file dialog. */
    void setSaveWindowOpener (std::function<void (juce::Component& opener)> opener) { openSaveWindow = std::move (opener); }
    /** Called after a program file was loaded or saved (the Browser's line says "from a program file"). */
    std::function<void()> onProgramFile;
    /** Shows `error` unless it is empty. */
    void report (const juce::String& error);

    /** How a popup menu is shown: `done` gets the chosen id (0: dismissed). Default: showMenuAsync next to
        `target`. Tests install a runner that keeps the menu and the callback instead of showing anything. */
    using MenuRunner = std::function<void (juce::PopupMenu, juce::Component& target, std::function<void (int)> done)>;
    void setMenuRunner (MenuRunner runner) { menuRunner = std::move (runner); }
    /** Shows a menu (through the runner). The callback is dropped if this object is gone when it fires. */
    void runMenu (juce::PopupMenu menu, juce::Component& target, std::function<void (int)> done, int minimumWidth = 0);

    // ---- The question before a changed program is discarded (R24; docs/ui/save-design.md) ----
    /** How the question is asked: `answer(true)` = "Discard changes", `answer(false)` = "Cancel" (also Esc and a
        closed window). Default: an asynchronous alert window (no modal loop) whose default button is Cancel.
        Tests install an asker that keeps the question and the callback instead of showing anything. */
    using DiscardAsker = std::function<void (const juce::String& question, std::function<void (bool discard)> answer)>;
    void setDiscardAsker (DiscardAsker asker) { discardAsker = std::move (asker); }
    /** The text of the question for the current program: Discard your unsaved changes to "<name>"? */
    juce::String discardQuestion() const;
    /** Runs `proceed` now when the current program is not changed (PresetManager::isModified()); otherwise asks
        first and runs it only on "Discard changes". The one helper of every action that replaces a changed
        program (R24): Init and every way of loading a bank file. Never asks for the manager's own calls. */
    void confirmDiscard (std::function<void()> proceed);
    /** "New blank program": confirmDiscard, then PresetManager::initialise(). */
    void newBlankProgram();

    // ---- Loading (each asks for a file, then calls the manager and reports its message) ----
    void loadProgramFile();
    /** Asks first when the program is changed (R24), before the file dialog opens. */
    void loadBankFile();
    void loadToneFile (int part);

    // ---- Saving ----
    /** R11: stores in the slot of the user's bank the program is linked to and confirms; otherwise opens the Save
        window. `opener`: the control that asked (the window returns focus to it). */
    void save (juce::Component& opener);
    /** "Save as...": always the Save window. */
    void saveAs (juce::Component& opener);
    /** True if save() stores in the current slot without asking. */
    bool savesInPlace() const;
    /** Stores the current sound, named `name`, into `slot` of the user's bank shown, and confirms. `generation`: the
        bank's generation when the place was chosen; if the bank changed since, nothing is written (R14). */
    void storeInSlot (int slot, const juce::String& name, std::optional<std::uint32_t> generation = {});
    /** A file dialog for a bank file of the user's, then a menu of its slots (each names the program it holds);
        the chosen slot gets the current sound named `name` and that bank is shown (R17, D3). */
    void saveIntoBankFile (const juce::String& name);
    /** A file dialog for a new bank file (suggested "My bank", "My bank 2", ...): the current sound, named `name`,
        in A1, Init in the others; the new bank is shown (R16, D2). */
    void saveIntoNewBank (const juce::String& name);
    /** A file dialog for a program file, `suggested` as its name (default: the program's name). */
    void saveProgramFile (const juce::String& suggested = {});
    /** A file dialog for a tone file of `part`, `suggested` as its name (default: "<program> <Part>"). */
    void saveToneFile (int part, const juce::String& suggested = {});
    /** "Save a copy...": a file dialog (suggested "<bank> copy"); writes the stored programs of the bank shown and
        changes nothing else (R15). */
    void saveBankCopy();

    // ---- The Load menu (ids are stable: 1 program file, 2 bank file, 10 + tone a tone file) ----
    void showLoadMenu (juce::Component& target);
    /** 0 (dismissed) does nothing. Public for tests. */
    void handleLoadChoice (int choice);
    /** What a menu does with its result: nothing for 0 (dismissed) or when the actions object is gone. */
    static void handleLoadMenuResult (juce::WeakReference<PresetActions> actions, int choice);

    /** The slot menu of saveIntoBankFile: choice = slot + 1 (0: dismissed). `shownNames`: the names the menu showed;
        if the file holds another program in that slot by now, nothing is written. Nothing happens when the actions
        object is gone. */
    static void handleBankFileSlotResult (juce::WeakReference<PresetActions> actions, const juce::File& file, int choice,
                                          const juce::StringArray& shownNames, const juce::String& name);
    /** True (and the message reported) if `generation` is set and differs from the bank's now. */
    bool bankChangedSince (std::optional<std::uint32_t> generation, const juce::String& message);

    /** The stored names of the bank file `file` (strict reader), or a message in `error` and nothing. */
    juce::StringArray bankFileNames (const juce::File& file, juce::String& error) const;
    /** Names of the files in the Banks folder (without extension). */
    std::vector<std::string> existingBankNames() const;

    /** "Programs folder" for a file in the Programs folder, else "<its folder's name> folder" (confirmations). */
    static juce::String folderText (const juce::File& file, const juce::File& usualFolder, const juce::String& usualName);

    PresetManager& getManager() noexcept { return presets; }

private:
    void chooseAndLoad (const juce::String& title, const juce::File& folder, const juce::String& pattern,
                        std::function<juce::String (const juce::File&)> action);
    /** `action` returns the error ("" on success); `confirm` (on success) returns the confirmation. */
    void chooseAndSave (const juce::String& title, const juce::File& folder, const juce::String& extension, const juce::String& suggested,
                        std::function<juce::String (const juce::File&)> action, std::function<juce::String (const juce::File&)> confirm);
    void request (const FileRequest& r, std::function<void (const juce::File&)> done);
    void confirm (const juce::String& message);
    void showBankFileSlots (const juce::File& file, const juce::String& name);
    juce::String partName (int part) const;

    PresetManager& presets;
    FileSource fileSource;
    MenuRunner menuRunner;
    std::function<void (const juce::String&)> onError, onMessage;
    std::function<void (juce::Component&)> openSaveWindow;
    DiscardAsker discardAsker;
    juce::Component::SafePointer<juce::AlertWindow> discardWindow; // the default question, while it is open
    bool asking = false;                                           // one question at a time
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::Component> lastOpener; // where the slot menu of a bank file opens
    juce::Component menuAnchor;                               // ... when that control is gone (never on screen)

    JUCE_DECLARE_WEAK_REFERENCEABLE (PresetActions)
    JUCE_DECLARE_NON_COPYABLE (PresetActions)
};

// ---- What the program models need from the manager (message thread or any: copies) ----
/** name and category of every slot of the bank that is shown. */
std::vector<ui::model::SlotInfo> slotInfos (const PresetManager& presets);
/** "A1" ... of every slot. */
std::vector<std::string> positionNames (const PresetManager& presets);
/** For a Pending or Missing session bank: the status text shown as the one disabled menu entry; else empty. */
std::string bankUnavailableText (const PresetManager& presets);
} // namespace vs::presets
