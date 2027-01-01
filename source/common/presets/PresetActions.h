#pragma once

// The file dialogs, menus and save/load flows of the preset UI (docs/architecture.md 9.1.1, 9.3.7, 6b.6), shared
// by the top bar and the Browser of both plugins. All logic about banks and programs lives in PresetManager; this
// class asks for a file or a menu choice, calls the manager, and says what happened.
//
// Saving (6b.6 and 6b.7; the rules R38 to R50 of docs/ui/user-bank-design.md, and what stays of save-design.md):
//   - save(): a program linked to a slot of User or of a bank file goes back into that slot at once when the slot is empty
//     or still holds the version the program came from (R40, R41; the manager reads the file to decide). In every other
//     case it opens the Save window (through the opener the editor installs) and writes nothing: for a new program, which
//     goes into the first empty User slot; for a slot that holds another version; or for a bank that cannot be read.
//   - What the window asks is a SaveQuestion, made here when the window opens. The program a question names is copied
//     into it once and handed back to the manager when the user answers, never fetched again (R41): a slot that holds
//     something else by then is not written, and the window opens again with what it holds now.
//   - The More... menu (R50) has every file action, the same in the top bar and the Browser; the Save window offers its
//     first group.
//   - After every successful save one sentence goes to the message handler (R13, R19): what was saved, where, and
//     what is current now, as a message of kind Saved; R19's warning follows as a Note. A failure goes to the error
//     handler only. A save whose manager call returns a message (also "the file was written, but a session was
//     restored meanwhile") is reported as an error, never confirmed; the one exception is the manager's refusal of a
//     save whose program is no longer current (kProgramChangedNothingSaved): that is R25's message, kind NotSaved; and its
//     refusal of a slot that holds another program, or of a full User bank: that is the window's question.
//   - R25 made exact: every save the Save window starts names the program it was opened for (SaveGuard::epoch), and
//     the manager compares it in the same step that captures the sound. A window that R29 opens again keeps that
//     epoch; when the program is no longer current no window opens and R25's message is shown.
//   - R26 made exact: a message is measured before it is shown (the fit test the editor installs); a sentence too
//     wide for the help row is built again with shorter names, then without its folder part (ui::model::fitMessage).
//
// Dialogs and menus are asynchronous (never modal), start in the user preset folders without creating them, and
// are never shown by tests (tests install a FileSource and a MenuRunner). An owner (the bar, the Browser page)
// holds one PresetActions as a member; every asynchronous callback holds a weak reference to it and does nothing
// once it is gone (the editor closed while a menu or dialog was open) or when the result is "dismissed".
// Bank and program files are read only through the manager's bounded reader and strict parser.

#include "common/presets/PresetManager.h"
#include "common/ui/models/ProgramModels.h"
#include "common/ui/models/SaveModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace vs::presets
{
class PresetActions : private juce::ChangeListener
{
public:
    explicit PresetActions (PresetManager& manager);
    ~PresetActions() override;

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
    /** Where a message of the help row goes, with its kind (R13: the editor shows it in the help line after the
        kind's label). Default: nowhere. */
    using MessageHandler = std::function<void (const juce::String&, ui::model::MessageKind)>;
    void setMessageHandler (MessageHandler handler) { onMessage = std::move (handler); }
    /** The same for a handler that does not need the kind (tests). */
    void setMessageHandler (std::function<void (const juce::String&)> handler)
    {
        onMessage = handler ? MessageHandler ([h = std::move (handler)] (const juce::String& t, ui::model::MessageKind) { h (t); }) : MessageHandler();
    }
    /** R26 made exact: whether a message of a kind fits the help row whole (the editor measures it). Default: none (a
        message is built once, its names shortened to ui::model::kMaxShownName). */
    void setMessageFit (std::function<bool (const juce::String&, ui::model::MessageKind)> fit) { messageFit = std::move (fit); }
    /** Sends `text` to the message handler as a message of `kind` (nothing for an empty text). */
    void tell (const juce::String& text, ui::model::MessageKind kind);
    /** The first form of a message that fits the help row (ui::model::fitMessage with the installed fit test). */
    juce::String fitted (const std::function<std::string (size_t limit, bool withFolder)>& build, ui::model::MessageKind kind) const;
    /** Where the warning that belongs to a confirmation goes (R19, R26): a message of its own, shown after the
        confirmation. Default: the message handler. */
    void setWarningHandler (std::function<void (const juce::String&)> handler) { onWarning = std::move (handler); }
    /** Says `message` as a confirmation and, if given, `then` as the message that follows it. Does nothing for an
        empty message. */
    void confirm (const juce::String& message, const juce::String& then = {});
    /** Opens the Save window; `opener` is the control that asked (focus goes back to it). Installed by the editor
        (ui::connectSaveFlow). Without one, Save and Save as fall back to the program file dialog. */
    void setSaveWindowOpener (std::function<void (juce::Component& opener)> opener) { openSaveWindow = std::move (opener); }

    /** What the Save window asks, with what it is about: made when the window opens, kept with it unchanged. */
    struct SaveQuestion
    {
        ui::model::SaveAsk ask = ui::model::SaveAsk::NewProgram;
        int slot = -1;                                         // OtherVersion: the slot the program is linked to ...
        ui::model::SlotPlace place;                            // ... and its name; Unreadable: `user` says which kind of bank
        std::optional<Program> held;                           // OtherVersion: the program the question names, copied once (R41)
        bool ownVersion = false;                               // OtherVersion: `held` is the version this program came from (back since a refusal)
        std::shared_ptr<const std::vector<Program>> programs;  // Full: User's programs as the list names them, copied once
        juce::String error;                                    // Unreadable: why
        juce::File file;                                       // Unreadable: the bank's file ("Show the file")
    };
    /** A Save window's question and what the user has set in it (R29: a window opened again after a failed save starts
        with it). */
    struct SaveChoices
    {
        SaveQuestion question;
        juce::String name;                  // empty: the suggested name
        bool replace = false;               // OtherVersion: "Replace the one in ..." instead of "Keep both"
        int chosen = -1;                    // Full: the slot chosen in the list; -1: none yet
        std::optional<std::uint32_t> epoch; // the program the first window was opened for: the window opened again keeps it (R25 made exact)
    };
    /** What a save that the Save window started knows about the window (R25, R29). */
    struct SaveGuard
    {
        std::optional<std::uint32_t> epoch; // PresetManager::programEpoch() when the window opened: if the program was replaced since, nothing is written
        std::function<void()> onFailed;     // called after a write failed (the error was shown): the window opens again
        std::optional<juce::File> bank;     // a bank as a bank file: its file (none: the factory bank); if another bank is shown by then, nothing is written
    };
    /** Opens the Save window again with `choices` (the opener that was used last; the window takes them with
        takeSaveChoices()). When `choices.epoch` is set and another program is current, no window opens and R25's message
        is shown instead. */
    void reopenSaveWindow (SaveChoices choices);
    /** The question and choices a window that is being built starts with (once). None when the window was not opened by
        this object: then it asks questionForNewProgram(). */
    std::optional<SaveChoices> takeSaveChoices();
    /** The window the default question is centred over (the editor). Default: the control that opened the last Save window. */
    void setQuestionParent (juce::Component* parent) { questionParent = parent; }
    /** The bar's and the Browser's actions of one editor share one question: one at a time per editor (R24). */
    void shareQuestionWith (PresetActions& other) { question = other.question; }
    /** Called after a program was stored in a slot, when its bank is shown and it is linked to the slot: the Browser selects
        it (R42) and the Save buttons say "Saved". */
    std::function<void()> onStored;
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
    /** How a question is asked (this one, and before a save replaces a file the file dialog did not ask about):
        `answer(true)` = the other button ("Discard changes", "Replace"), `answer(false)` = "Cancel" (also Esc and a
        closed window). Default: an asynchronous alert window (no modal loop) whose default button is Cancel.
        Tests install an asker that keeps the question and the callback instead of showing anything. */
    using DiscardAsker = std::function<void (const juce::String& question, std::function<void (bool discard)> answer)>;
    void setDiscardAsker (DiscardAsker asker) { discardAsker = std::move (asker); }
    /** The text of the question for the current program: Discard your unsaved changes to "<name>"? */
    juce::String discardQuestion() const;
    /** True while a question is open in this editor (shared by the bar's and the Browser's actions). */
    bool isAsking() const noexcept { return question->open; }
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
    /** R40: back into the slot of User or of a bank file the program is linked to, at once, when R41 allows it; else the
        Save window. `opener`: the control that asked (the window returns focus to it). */
    void save (juce::Component& opener);
    /** Test hook (nothing in the plugin sets it): called by save() right after it read the program the click is
        about, before anything else is read. A test restores a session there (on another thread, joined). */
    void setAfterClickReadHookForTest (std::function<void()> hook) { afterClickReadHook = std::move (hook); }
    /** "Save as new...": always the Save window, for a new program in User. */
    void saveAs (juce::Component& opener);
    /** What the Save window asks for a new program: its name; or which program to replace when User is full; or that User
        cannot be read. Refreshes User first (R44). */
    SaveQuestion questionForNewProgram();
    /** The same from what is in memory (an open window follows a refresh with it). */
    SaveQuestion newProgramQuestion() const;
    /** The Save window's last button: stores the current sound as `choices` say and confirms. Nothing is written when the
        program was replaced since (R25); a slot that no longer holds the program the question named, and a User bank that
        has become full, open the window again with the facts of now (R41, R48); a failed write reports the error and opens
        it again as it was (R29). */
    void saveFromWindow (const SaveChoices& choices);
    /** A file dialog for a bank file of the user's, then a menu of its slots (each names the program it holds);
        the chosen slot gets the current sound named `name` and that bank is shown (R17, D3). */
    void saveIntoBankFile (const juce::String& name, const SaveGuard& guard = {});
    // The three below name the program current at the call when the guard names none (R25: every save that captures
    // the current sound after a file dialog belongs to the program it was asked for).
    /** A file dialog for a new bank file (suggested "My bank", "My bank 2", ...): the current sound, named `name`,
        in A1, Init in the others; the new bank is shown (R16, D2). */
    void saveIntoNewBank (const juce::String& name, const SaveGuard& guard = {});
    /** A file dialog for a program file, `suggested` as its name (default: the program's name). */
    void saveProgramFile (const juce::String& suggested = {}, const SaveGuard& guard = {});
    /** A file dialog for a tone file of `part`, `suggested` as its name (default: "<program> <Part>"). */
    void saveToneFile (int part, const juce::String& suggested = {}, const SaveGuard& guard = {});
    /** `Save "<bank>" as a bank file...`: a file dialog (suggested "<bank> copy"); writes the stored programs of the bank
        shown, as they are when the file is written, and changes nothing else (R15). `named`: the file (PresetManager::bankFile)
        of the bank whose name was offered; if another bank is shown since, nothing is written. */
    void saveBankCopy (std::optional<juce::File> named = {});

    // ---- The More... menu (R50) ----
    /** Its items' ids (stable; tests use them). A tone's item is its id + the tone. */
    enum MoreChoice
    {
        kLoadProgram = 1,
        kOpenBank = 2,
        kSaveProgram = 3,
        kSaveBank = 4,
        kIntoBankFile = 5,
        kIntoNewBank = 6,
        kLoadTone = 10,
        kSaveTone = 20
    };
    /** The whole menu, as the state is now. */
    juce::PopupMenu moreMenu() const;
    /** Its first group alone: what the Save window's More... offers. */
    juce::PopupMenu saveFileMenu() const;
    /** Opens the menu (through the menu runner) at `target`, after a refresh of the bank it names (R44). */
    void showMoreMenu (juce::Component& target);
    /** 0 (dismissed) does nothing. `bank`: the file of the bank the menu named (saveBankCopy). Public for tests. */
    void handleMoreChoice (int choice, std::optional<juce::File> bank = {});
    /** What the menu does with its result: nothing for 0 (dismissed) or when the actions object is gone. */
    static void handleMoreMenuResult (juce::WeakReference<PresetActions> actions, int choice, std::optional<juce::File> bank = {});
    /** A choice of saveFileMenu() made in a Save window: the file dialog, `name` as its suggestion (for a tone with the
        part's name behind it). False for any other id. */
    bool saveToFile (int choice, const juce::String& name, const SaveGuard& guard);

    /** "Show the file": where the bank's file is shown. Default: the system's file browser. Tests install their own. */
    void setFileRevealer (std::function<void (const juce::File&)> reveal) { revealer = std::move (reveal); }
    void showFile (const juce::File& file) const;

    /** The slot menu of saveIntoBankFile: choice = slot + 1 (0: dismissed). `shown`: the programs the menu named;
        if the file holds another program, or another version, in that slot by now, nothing is written (R41, R43). Nothing happens when the actions
        object is gone. */
    static void handleBankFileSlotResult (juce::WeakReference<PresetActions> actions, const juce::File& file, int choice,
                                          const std::shared_ptr<const std::vector<Program>>& shown, const juce::String& name, const SaveGuard& guard = {});
    /** True (and the message reported) if `generation` is set and differs from the bank's now. */
    bool bankChangedSince (std::optional<std::uint32_t> generation, const juce::String& message);

    /** The warning after a bank file was written: R19's outside the Banks folder, one of its own inside it for a
        name songs will not find, else "". */
    juce::String bankFileWarning (const juce::File& file) const;
    /** The stored programs of the bank file `file`, one per slot (strict reader), or a message in `error` and nothing. */
    std::vector<Program> bankFilePrograms (const juce::File& file, juce::String& error) const;
    /** Names of the files in the Banks folder (without extension). */
    std::vector<std::string> existingBankNames() const;

    /** The file a save dialog starts with: the suggested name in the request's folder (Documents when that folder
        cannot be had). */
    static juce::File dialogSuggestion (const FileRequest& request);
    /** "Programs folder" for a file in the Programs folder, else "<its folder's name> folder" (confirmations). */
    static juce::String folderText (const juce::File& file, const juce::File& usualFolder, const juce::String& usualName);
    /** Where a file is, for a confirmation: "Exitium/Vintage Synth/Programs" for one in that folder of the user's, else its
        folder's name. */
    static juce::String pathText (const juce::File& file, const juce::File& usualFolder);

    PresetManager& getManager() noexcept { return presets; }

private:
    void chooseAndLoad (const juce::String& title, const juce::File& folder, const juce::String& pattern,
                        std::function<juce::String (const juce::File&)> action);
    /** `action` returns the error ("" on success); `confirm` (on success) returns the confirmation. */
    void chooseAndSave (const juce::String& title, const juce::File& folder, const juce::String& extension, const juce::String& suggested,
                        std::function<juce::String (const juce::File&)> action,
                        std::function<std::pair<juce::String, juce::String> (const juce::File&)> confirmation, const SaveGuard& guard = {});
    void request (const FileRequest& r, std::function<void (const juce::File&)> done);
    void showBankFileSlots (const juce::File& file, const juce::String& name, const SaveGuard& guard);
    /** R25: true (and the message told) if the program was replaced since the window opened. */
    bool programReplaced (const SaveGuard& guard);
    /** The same for the bank shown (guard.bank). */
    bool bankReplaced (const SaveGuard& guard);
    /** The editor's one question: `done` gets true for the button `yes`, false for Cancel. With `epoch`, it is
        Cancel once another program is current (R25). False, and `done` is never called, if a question is open already. */
    bool ask (const juce::String& title, const juce::String& message, const juce::String& yes, std::optional<std::uint32_t> epoch,
              std::function<void (bool)> done);
    /** `guard`, naming the current program if it names none. Call before anything else of that program is read. */
    SaveGuard forCurrentProgram (SaveGuard guard) const;
    /** A save failed: the error is shown, and the window opens again (R29) if its program is still current (R25).
        The manager's refusal of a program that is no longer current is R25's message, not an error. */
    void failed (const SaveGuard& guard, const juce::String& error);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    /** Ends the open question as Cancel (the program was replaced meanwhile, or the editor is closing). */
    void dismissQuestion();
    juce::String partName (int part) const;
    void openWindow (juce::Component& opener, SaveChoices choices);
    /** The question about the slot the current program is linked to, from what the manager found there. Refreshes User (R44). */
    SaveQuestion questionAbout (const PresetManager::SaveInPlace& found);
    ui::model::SlotPlace placeOf (int slot) const;
    void stored (const juce::String& confirmation, const juce::String& then = {});

    PresetManager& presets;
    FileSource fileSource;
    MenuRunner menuRunner;
    std::function<void (const juce::String&)> onError;
    MessageHandler onMessage;
    std::function<bool (const juce::String&, ui::model::MessageKind)> messageFit;
    std::vector<juce::Component::SafePointer<juce::AlertWindow>> errorWindows; // the default error windows open: closed with this object
    std::function<void (juce::Component&)> openSaveWindow;
    std::function<void (const juce::File&)> revealer;
    std::function<void()> afterClickReadHook; // setAfterClickReadHookForTest
    DiscardAsker discardAsker;
    /** The question that is open, shared by the actions of one editor (one at a time). */
    struct Question
    {
        bool open = false;
        std::uint64_t id = 0;
        std::optional<std::uint32_t> epoch;                    // PresetManager::programEpoch() it belongs to (R25); none for a bank copy
        PresetActions* owner = nullptr;                        // the actions that asked: they listen to the manager
        juce::Component::SafePointer<juce::AlertWindow> window; // the default question's window
        std::function<void (bool)> end;                        // answers it (also for a question of a test's asker)
    };
    std::shared_ptr<Question> question = std::make_shared<Question>();
    juce::Component::SafePointer<juce::Component> questionParent;
    std::function<void (const juce::String&)> onWarning;
    std::optional<SaveChoices> nextChoices;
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
/** For a Pending or Missing session bank, and for User shown when it cannot be read (R45): the status text shown as the one disabled menu entry; else empty. */
std::string bankUnavailableText (const PresetManager& presets);
} // namespace vs::presets
