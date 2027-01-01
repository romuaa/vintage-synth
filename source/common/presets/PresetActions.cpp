#include "common/presets/PresetActions.h"

#include "common/presets/PresetFiles.h"
#include "common/presets/PresetFormat.h"
#include "common/ui/models/SaveModel.h"

#include <algorithm>

namespace vs::presets
{
namespace
{
namespace m = ui::model;

constexpr const char* kReplaceTitle = "File exists";
constexpr const char* kReplace = "Replace";
constexpr const char* kQuestionOpen = "Another question is open: nothing was saved.";
constexpr const char* kNoName = "The file needs a name.";
/** As R19's warning, for a bank file in the Banks folder whose name a song is never looked up by (isSafeBankFileName). */
constexpr const char* kUnfindableName =
    "Songs will not find a bank with this file name: choose a name without \"..\" and not starting with \"-\", \".\", \"~\" or a space.";

juce::String capitalised (const juce::String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }
std::string str (const juce::String& s) { return s.toStdString(); }
juce::String text (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
} // namespace

PresetActions::PresetActions (PresetManager& manager) : presets (manager) {}

PresetActions::~PresetActions()
{
    presets.changes().removeChangeListener (this);
    onMessage = nullptr; // the editor is going: the answer below says nothing
    openSaveWindow = nullptr; // and opens no window
    dismissQuestion(); // the editor closes with a question open: Cancel, nothing changes
    // An error window belongs to the editor: it closes with it and never blocks an editor opened later ("Errors").
    for (auto& w : errorWindows)
        if (w != nullptr)
            w->exitModalState (0); // it deletes itself when the modal manager runs next
}

juce::String PresetActions::discardQuestion() const
{
    return text (m::discardQuestion (str (presets.currentName())));
}

void PresetActions::dismissQuestion()
{
    if (! question->open || question->owner != this)
        return;
    const auto end = question->end;
    if (question->window != nullptr)
        question->window->exitModalState (0); // its callback comes later and finds the question already ended
    if (end)
        end (false);
}

void PresetActions::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // R25: the question belongs to the program it was asked about; if that was replaced, it is Cancel.
    if (question->open && question->owner == this && question->epoch.has_value() && presets.programEpoch() != *question->epoch)
        dismissQuestion();
}

void PresetActions::confirmDiscard (std::function<void()> proceed)
{
    // The counter first (B-7): read before the flag it guards, so a program replaced between the two reads leaves the
    // question with the old counter and it is answered as Cancel (R25), never asked about one program for another.
    const auto epochAsked = presets.programEpoch();
    if (! presets.isModified())
    {
        proceed();
        return;
    }
    ask (m::kQuestionTitle, discardQuestion(), m::kDiscard, epochAsked, [next = std::move (proceed)] (bool discard) {
        if (discard)
            next();
    });
}

bool PresetActions::ask (const juce::String& title, const juce::String& message, const juce::String& yes, std::optional<std::uint32_t> epoch,
                         std::function<void (bool)> done)
{
    if (question->open)
        return false; // one question at a time in an editor
    auto& q = *question;
    static std::uint64_t nextId = 0;
    q.open = true;
    q.id = ++nextId;
    q.epoch = epoch;
    q.owner = this;
    q.window = nullptr;
    presets.changes().addChangeListener (this);
    // Answers the question once: Cancel, the other button, or the program replaced meanwhile. Holds the question weakly.
    q.end = [weakQuestion = std::weak_ptr<Question> (question), id = q.id, weak = juce::WeakReference<PresetActions> (this),
             next = std::move (done)] (bool accepted) {
        const auto shared = weakQuestion.lock();
        if (shared == nullptr || ! shared->open || shared->id != id)
            return; // answered already (a window's late callback)
        const auto asked = shared->epoch;
        shared->open = false;
        shared->end = nullptr;
        shared->owner = nullptr;
        shared->window = nullptr;
        if (weak == nullptr)
            return; // the editor is gone: nothing is done
        weak->presets.changes().removeChangeListener (weak.get());
        next (accepted && (! asked.has_value() || weak->presets.programEpoch() == *asked)); // R25: again at the moment of the answer
    };
    if (discardAsker)
    {
        discardAsker (message, [end = q.end] (bool accepted) { end (accepted); });
        return true;
    }
    // Default: a window that does not block (no modal loop), centred over the editor. Cancel answers Return and
    // Esc; the other button must be chosen.
    auto* parent = questionParent != nullptr ? questionParent.getComponent() : lastOpener.getComponent();
    auto* window = new juce::AlertWindow (title, message, juce::MessageBoxIconType::QuestionIcon, parent);
    window->addButton (m::kCancel, 0, juce::KeyPress (juce::KeyPress::returnKey), juce::KeyPress (juce::KeyPress::escapeKey));
    window->addButton (yes, 1);
    q.window = window;
    window->enterModalState (true, juce::ModalCallbackFunction::create ([end = q.end] (int result) { end (result == 1); }), true);
    return true;
}

void PresetActions::newBlankProgram()
{
    confirmDiscard ([this] { presets.initialise(); });
}

void PresetActions::report (const juce::String& error)
{
    if (error.isEmpty())
        return;
    if (onError)
        onError (error);
    else
    {
        // Default: a window that does not block, centred over the editor like the question.
        auto* parent = questionParent != nullptr ? questionParent.getComponent() : lastOpener.getComponent();
        auto* window = new juce::AlertWindow ("Presets", error, juce::MessageBoxIconType::WarningIcon, parent);
        window->addButton ("OK", 0, juce::KeyPress (juce::KeyPress::returnKey), juce::KeyPress (juce::KeyPress::escapeKey));
        errorWindows.erase (std::remove_if (errorWindows.begin(), errorWindows.end(), [] (const auto& w) { return w == nullptr; }), errorWindows.end());
        errorWindows.emplace_back (window);
        window->enterModalState (true, nullptr, true);
    }
}

void PresetActions::tell (const juce::String& text, m::MessageKind kind)
{
    if (text.isNotEmpty() && onMessage)
        onMessage (text, kind);
}

juce::String PresetActions::fitted (const std::function<std::string (size_t, bool)>& build, m::MessageKind kind) const
{
    std::function<bool (const std::string&)> fits;
    if (messageFit)
        fits = [this, kind] (const std::string& t) { return messageFit (text (t), kind); };
    return text (m::fitMessage (build, fits));
}

void PresetActions::confirm (const juce::String& message, const juce::String& then)
{
    if (message.isEmpty())
        return;
    tell (message, m::MessageKind::Saved);
    if (then.isNotEmpty())
    {
        if (onWarning)
            onWarning (then);
        else
            tell (then, m::MessageKind::Note);
    }
}

bool PresetActions::programReplaced (const SaveGuard& guard)
{
    if (! guard.epoch.has_value() || *guard.epoch == presets.programEpoch())
        return false;
    tell (m::kProgramChanged, m::MessageKind::NotSaved); // R25: nothing is written
    return true;
}

bool PresetActions::bankReplaced (const SaveGuard& guard)
{
    if (! guard.bank.has_value() || *guard.bank == presets.bankFile())
        return false; // the same bank, also when its programs were refreshed or stored into since (R44)
    tell (m::kBankChanged, m::MessageKind::NotSaved); // nothing is written
    return true;
}

PresetActions::SaveGuard PresetActions::forCurrentProgram (SaveGuard guard) const
{
    if (! guard.epoch.has_value())
        guard.epoch = presets.programEpoch();
    return guard;
}

void PresetActions::failed (const SaveGuard& guard, const juce::String& error)
{
    if (error == kProgramChangedNothingSaved)
    {
        // The manager found another program current when it captured the sound (R25 made exact): nothing was written.
        tell (m::kProgramChanged, m::MessageKind::NotSaved);
        return;
    }
    report (error);
    if (! guard.onFailed)
        return;
    if (guard.epoch.has_value() && *guard.epoch != presets.programEpoch())
    {
        // R25 made exact: the window belonged to a program that is gone, so it does not open again. R25's message
        // follows unless the error says the file was written (a session restored while it was written): "nothing
        // was saved" would not be true then, and the error already says what happened.
        if (! PresetManager::isRestoredMeanwhile (error))
            tell (m::kProgramChanged, m::MessageKind::NotSaved);
        return;
    }
    guard.onFailed(); // R29: the window opens again with the user's choices
}

void PresetActions::openWindow (juce::Component& opener, SaveChoices choices)
{
    nextChoices = std::move (choices);
    openSaveWindow (opener);
    nextChoices.reset();
}

void PresetActions::reopenSaveWindow (SaveChoices choices)
{
    if (! openSaveWindow)
        return;
    if (choices.epoch.has_value() && *choices.epoch != presets.programEpoch())
    {
        tell (m::kProgramChanged, m::MessageKind::NotSaved); // R25 made exact: no window for a program that is gone
        return;
    }
    openWindow (lastOpener != nullptr ? *lastOpener.getComponent() : menuAnchor, std::move (choices));
}

std::optional<PresetActions::SaveChoices> PresetActions::takeSaveChoices()
{
    auto c = std::move (nextChoices);
    nextChoices.reset();
    return c;
}

juce::String PresetActions::partName (int part) const
{
    const auto& schema = presets.getSchema();
    return part >= 0 && part < schema.numTones() ? capitalised (schema.toneKey (part)) : juce::String ("Lower");
}

juce::String PresetActions::folderText (const juce::File& file, const juce::File& usualFolder, const juce::String& usualName)
{
    const auto parent = file.getParentDirectory();
    return (parent == usualFolder ? usualName : parent.getFileName()) + " folder";
}

juce::String PresetActions::pathText (const juce::File& file, const juce::File& usualFolder)
{
    const auto parent = file.getParentDirectory();
    if (parent == usualFolder)
    {
        const auto root = usualFolder.getParentDirectory();
        return root.getParentDirectory().getFileName() + "/" + root.getFileName() + "/" + usualFolder.getFileName();
    }
    return parent.getFileName().isNotEmpty() ? parent.getFileName() : parent.getFullPathName();
}

juce::File PresetActions::dialogSuggestion (const FileRequest& r)
{
    return fileInFolder (r.folder.isDirectory() ? r.folder : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                         juce::File::createLegalFileName (r.suggestedName) + r.extension); // the name keeps a "~"
}

void PresetActions::request (const FileRequest& r, std::function<void (const juce::File&)> onChosen)
{
    if (fileSource)
    {
        fileSource (r, std::move (onChosen));
        return;
    }
    const auto flags = r.save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting
                              : juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    juce::File start;
    if (r.save)
        start = dialogSuggestion (r);
    else if (r.folder.isDirectory())
        start = r.folder;
    chooser = std::make_unique<juce::FileChooser> (r.title, start, r.save ? "*" + r.extension : r.pattern);
    chooser->launchAsync (flags, [weak = juce::WeakReference<PresetActions> (this), chosen = std::move (onChosen)] (const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (weak == nullptr || f == juce::File())
            return; // the owner (and the editor) closed while the dialog was open, or cancelled
        chosen (f);
    });
}

void PresetActions::chooseAndLoad (const juce::String& title, const juce::File& folder, const juce::String& pattern,
                                   std::function<juce::String (const juce::File&)> action)
{
    FileRequest r;
    r.title = title;
    r.folder = folder;
    r.pattern = pattern;
    request (r, [weak = juce::WeakReference<PresetActions> (this), run = std::move (action)] (const juce::File& f) {
        if (weak != nullptr)
            weak->report (run (f));
    });
}

void PresetActions::chooseAndSave (const juce::String& title, const juce::File& folder, const juce::String& extension, const juce::String& suggested,
                                   std::function<juce::String (const juce::File&)> action,
                                   std::function<std::pair<juce::String, juce::String> (const juce::File&)> confirmation, const SaveGuard& guard)
{
    // R27: the folder the dialog suggests is made when a save starts (the user's own action), never on opening the
    // editor or on loading. A folder that cannot be made is not an error here: the dialog then starts elsewhere.
    if (folder != juce::File() && ! folder.isDirectory())
        folder.createDirectory();
    FileRequest r;
    r.save = true;
    r.title = title;
    r.folder = folder;
    r.extension = extension;
    r.suggestedName = suggested;
    request (r, [weak = juce::WeakReference<PresetActions> (this), extension, run = std::move (action), say = std::move (confirmation),
                 guard] (const juce::File& chosen) {
        if (weak == nullptr)
            return;
        if (weak->programReplaced (guard) || weak->bankReplaced (guard))
            return; // R25: the program (or the bank to be copied) was replaced while the file dialog was open
        // A name of dots and spaces alone ("...", ".vsbank") would be written as a hidden, nameless file.
        auto f = chosen;
        const bool added = ! f.hasFileExtension (extension);
        const auto stem = added ? f.getFileName() : f.getFileName().dropLastCharacters (extension.length());
        if (stem.trim().containsOnly (". "))
        {
            weak->failed (guard, kNoName);
            return;
        }
        // The extension is added behind the whole name, never in place of what follows its last dot ("Live v1.5").
        if (added)
            f = fileInFolder (f.getParentDirectory(), f.getFileName().trimCharactersAtEnd (".") + extension);
        const auto write = [weak, run, say, guard, f] {
            if (weak == nullptr || weak->programReplaced (guard) || weak->bankReplaced (guard))
                return;
            const auto error = run (f);
            if (error.isNotEmpty())
                weak->failed (guard, error); // also "written, but a session was restored meanwhile": never a confirmation
            else if (say)
            {
                const auto [sentence, warning] = say (f);
                weak->confirm (sentence, warning);
            }
        };
        // The system's dialog asked about the name it returned, not about the one written: ask before replacing.
        // Not for the file of the bank shown: the manager refuses that one.
        if (! added || ! f.existsAsFile() || PresetManager::isShownBankFile (f, weak->presets.bankFile()))
        {
            write();
            return;
        }
        const bool asked = weak->ask (kReplaceTitle, "\"" + f.getFileName() + "\" exists already. Replace it?", kReplace, guard.epoch,
                                      [weak, write, guard] (bool replace) {
                                          if (weak == nullptr || weak->programReplaced (guard)) // also when that dismissed the question
                                              return;
                                          if (replace)
                                              write();
                                          else if (guard.onFailed)
                                              guard.onFailed(); // nothing was written: the Save window comes back with the user's choices (R29)
                                      });
        if (! asked)
            weak->failed (guard, kQuestionOpen); // the save cannot ask, so it did not happen (R29)
    });
}

// ---- Loading. The actions run later, from a callback that has checked this object still exists; they reach the
// manager through a plain reference: the processor (which owns it) outlives every editor. ----

void PresetActions::loadProgramFile()
{
    auto& pm = presets;
    chooseAndLoad (text (m::titleLoadProgram()), pm.getLocations().programs(), "*" + pm.getSchema().instrument().programExtension,
                   [this, &pm] (const juce::File& f) {
                       auto e = pm.loadProgramFile (f);
                       if (e.isEmpty() && onProgramFile)
                           onProgramFile();
                       return e;
                   });
}

void PresetActions::loadBankFile()
{
    // R25: when the changed program was asked about, the file dialog that follows the answer belongs to that program:
    // if it was replaced while the dialog was open, nothing is loaded (the user discarded changes that are gone).
    const auto epoch = presets.programEpoch(); // first, before the flag it guards (B-7)
    const bool asked = presets.isModified();
    confirmDiscard ([this, asked, epoch] {
        auto& pm = presets;
        chooseAndLoad (text (m::titleLoadBank (pm.bankSize())), pm.getLocations().banks(), "*" + pm.getSchema().instrument().bankExtension,
                       [this, &pm, asked, epoch] (const juce::File& f) {
                           if (asked && pm.programEpoch() != epoch)
                           {
                               tell (m::kNoBankLoaded, m::MessageKind::Note); // nothing is loaded
                               return juce::String();
                           }
                           return pm.loadBankFile (f);
                       });
    });
}

void PresetActions::loadToneFile (int part)
{
    auto& pm = presets;
    chooseAndLoad (text (m::titleLoadTone (str (partName (part)))), pm.getLocations().tones(), "*" + pm.getSchema().instrument().toneExtension,
                   [&pm, part] (const juce::File& f) { return pm.loadToneFile (f, part); });
}

// ---- Saving ----

m::SlotPlace PresetActions::placeOf (int slot) const
{
    return { str (presets.positionName (slot)), presets.isUserBankShown(), str (presets.bankName()) };
}

void PresetActions::stored (const juce::String& confirmation, const juce::String& then)
{
    if (onStored)
        onStored();
    confirm (confirmation, then);
}

PresetActions::SaveQuestion PresetActions::questionForNewProgram()
{
    presets.refreshUserBank(); // R44: what the file holds now
    return newProgramQuestion();
}

PresetActions::SaveQuestion PresetActions::newProgramQuestion() const
{
    SaveQuestion q;
    if (presets.userBankState() == UserBankState::Unreadable)
    {
        q.ask = m::SaveAsk::Unreadable;
        q.error = presets.userBankError();
        q.file = presets.userBankFile();
        return q;
    }
    if (presets.firstEmptySlot() >= 0)
        return q;
    auto programs = std::make_shared<std::vector<Program>>();
    for (int s = 0; s < presets.bankSize(); ++s)
        if (auto p = presets.userSlotProgram (s))
            programs->push_back (std::move (*p));
    q.ask = m::SaveAsk::Full;
    q.programs = std::move (programs);
    return q;
}

PresetActions::SaveQuestion PresetActions::questionAbout (const PresetManager::SaveInPlace& found)
{
    presets.refreshUserBank(); // R44, R45: "Keep both" is offered only when User can be read now
    SaveQuestion q;
    q.slot = found.slot;
    q.place = placeOf (found.slot);
    if (found.answer == PresetManager::SaveInPlace::Answer::CannotRead)
    {
        q.ask = m::SaveAsk::Unreadable;
        q.error = found.error;
        q.file = presets.bankFile();
        return q;
    }
    q.ask = m::SaveAsk::OtherVersion;
    q.held = found.heldProgram;
    q.ownVersion = found.answer == PresetManager::SaveInPlace::Answer::Writes;
    return q;
}

void PresetActions::save (juce::Component& opener)
{
    // The program the click is about, read before anything else (third review): a session a host restores during the
    // click then advances the epoch past it, and every later step refuses with R25's message instead of judging a bank
    // the click never saw.
    const auto epoch = presets.programEpoch();
    if (afterClickReadHook)
        afterClickReadHook();
    lastOpener = &opener;
    // The slot of the sound being saved (R31): a program the host asked for and the poll has not applied yet is not
    // it. Once applied it advances the epoch read above, and the store refuses (R25).
    auto found = presets.checkSaveInPlace();
    if (presets.programEpoch() != epoch)
    {
        tell (m::kProgramChanged, m::MessageKind::NotSaved); // the click's program is gone: no window for another
        return;
    }
    SaveChoices ask;
    ask.epoch = epoch;
    using Answer = PresetManager::SaveInPlace::Answer;
    if (found.answer == Answer::NoSlot)
    {
        saveAs (opener);
        return;
    }
    if (found.answer == Answer::Writes)
    {
        const auto name = presets.currentName();
        const auto place = placeOf (found.slot);
        const auto error = presets.storeInBank (found.slot, {}, epoch, StoreOver::OwnVersion);
        if (error.isEmpty())
        {
            stored (fitted ([&] (size_t limit, bool) { return m::savedInPlace (str (name), place, limit); }, m::MessageKind::Saved));
            return;
        }
        if (error != kSlotHoldsAnother)
        {
            failed ({}, error);
            return;
        }
        found = presets.checkSaveInPlace(); // stored into by another instance just now
    }
    if (! openSaveWindow || found.answer == Answer::NoSlot)
    {
        saveAs (opener);
        return;
    }
    ask.question = questionAbout (found);
    reopenSaveWindow (std::move (ask)); // the program of the click, or R25's message
}

void PresetActions::saveAs (juce::Component& opener)
{
    SaveChoices ask;
    ask.epoch = presets.programEpoch(); // first (B-7): what the window reads is that program's, or its Save is refused
    lastOpener = &opener;
    if (! openSaveWindow)
    {
        saveProgramFile(); // no window (an editor without one): the program file dialog; nothing is written before it
        return;
    }
    ask.question = questionForNewProgram();
    openWindow (opener, std::move (ask));
}

void PresetActions::saveFromWindow (const SaveChoices& c)
{
    SaveGuard guard;
    guard.epoch = c.epoch;
    guard.onFailed = [weak = juce::WeakReference<PresetActions> (this), c] { // R29: with the user's choices
        if (weak != nullptr)
            weak->reopenSaveWindow (c);
    };
    if (programReplaced (guard))
        return;
    const auto& q = c.question;
    const bool replacesOther = q.ask == m::SaveAsk::OtherVersion && c.replace;
    const bool replacesChosen = q.ask == m::SaveAsk::Full;
    const Program* over = nullptr; // the program the user agreed to replace: the question's own copy (R41)
    if (replacesOther && q.held.has_value())
        over = &*q.held;
    else if (replacesChosen && q.programs != nullptr && juce::isPositiveAndBelow (c.chosen, static_cast<int> (q.programs->size())))
        over = &(*q.programs)[static_cast<size_t> (c.chosen)];
    if (q.ask == m::SaveAsk::Unreadable || ((replacesOther || replacesChosen) && over == nullptr))
        return; // nothing can be saved there, or no program is chosen yet
    const bool fromFactory = presets.isFactoryBank() && ! presets.isDetached();

    int slot = -1;
    bool replaced = false; // false: the slot was empty by then
    juce::String error;
    if (replacesOther)
        error = presets.storeInBank (slot = q.slot, c.name, c.epoch, StoreOver::Shown, *over, &replaced);
    else if (replacesChosen)
        error = presets.replaceInUser (slot = c.chosen, *over, c.name, c.epoch, &replaced);
    else
        error = presets.storeInUser (slot, c.name, c.epoch); // the first empty slot of the file as it is now (R43)

    if (error == kSlotHoldsAnother || error == kUserBankFull)
    {
        // Nothing was written: asked again, about what is there now.
        auto again = c;
        again.replace = false;
        again.chosen = -1;
        if (replacesOther)
            if (const auto now = presets.checkSaveInPlace(); now.answer != PresetManager::SaveInPlace::Answer::NoSlot)
            {
                again.question = questionAbout (now);
                reopenSaveWindow (std::move (again));
                return;
            }
        again.question = questionForNewProgram();
        reopenSaveWindow (std::move (again));
        return;
    }
    if (error.isNotEmpty())
    {
        if ((! replacesOther || q.place.user) && presets.userBankState() == UserBankState::Unreadable)
            guard.onFailed = [weak = juce::WeakReference<PresetActions> (this), c] { // R45: the question of before cannot be answered any more
                if (weak == nullptr)
                    return;
                auto again = c;
                again.replace = false;
                again.chosen = -1;
                again.question = weak->questionForNewProgram();
                weak->reopenSaveWindow (std::move (again));
            };
        failed (guard, error);
        return;
    }
    // The name as the manager stored it (it cleans names), which is the current program's name now.
    const auto name = str (presets.currentName());
    const auto place = placeOf (slot);
    stored (fitted (
        [&] (size_t limit, bool) {
            if (replaced)
                return m::savedReplacing (name, place, str (over->meta.name), limit);
            return place.user ? m::savedIntoUser (name, place.position, fromFactory, limit) : m::savedInPlace (name, place, limit);
        },
        m::MessageKind::Saved));
}

std::vector<std::string> PresetActions::existingBankNames() const
{
    std::vector<std::string> names;
    const auto folder = presets.getLocations().banks();
    if (folder.isDirectory())
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*" + presets.getSchema().instrument().bankExtension))
            names.push_back (str (f.getFileNameWithoutExtension()));
    return names;
}

void PresetActions::saveIntoNewBank (const juce::String& name, const SaveGuard& asked)
{
    const auto guard = forCurrentProgram (asked); // first: the name and the bank read below are that program's
    auto& pm = presets;
    const auto& inst = pm.getSchema().instrument();
    const auto programName = name.isNotEmpty() ? name : pm.currentName();
    const auto previous = pm.bankStatus() == BankStatus::User ? pm.bankName() : juce::String();
    const auto banks = pm.getLocations().banks();
    // The suggested name is made after the folder exists (R27), so that "Banks" lists what is there.
    if (! banks.isDirectory())
        banks.createDirectory();
    chooseAndSave (
        text (m::titleNewBank (pm.bankSize())), banks, inst.bankExtension, text (m::newBankName (existingBankNames())),
        [&pm, programName, epoch = guard.epoch] (const juce::File& f) { return pm.createBankFile (f, f.getFileNameWithoutExtension(), 0, programName, epoch); },
        [this, &pm, previous, banks] (const juce::File& f) {
            const auto saved = str (pm.currentName()), position = str (pm.positionName (0)), bank = str (pm.bankName());
            const auto folder = str (folderText (f, banks, "Banks")), before = str (previous);
            const auto t = fitted ([&] (size_t limit, bool withFolder) { return m::savedIntoNewBank (saved, position, bank, folder, before, limit, withFolder); },
                                   m::MessageKind::Saved);
            if (onStored)
                onStored();
            return std::make_pair (t, bankFileWarning (f));
        },
        guard);
}

juce::String PresetActions::bankFileWarning (const juce::File& file) const
{
    if (file.getParentDirectory() != presets.getLocations().banks())
        return text (m::banksWarning (true)); // R19
    if (! isSafeBankFileName (file.getFileName(), presets.getSchema().instrument().bankExtension))
        return kUnfindableName;
    return {};
}

std::vector<Program> PresetActions::bankFilePrograms (const juce::File& file, juce::String& error) const
{
    const auto& schema = presets.getSchema();
    std::string data;
    error = readPresetFile (file, schema.instrument().fileCap(), true, data);
    if (error.isNotEmpty())
        return {};
    auto parsed = parseBank (schema, data);
    if (! parsed.ok)
    {
        error = file.getFileName() + ": " + parsed.error;
        return {};
    }
    parsed.value.programs.resize (static_cast<size_t> (presets.bankSize()), makeInitProgram (schema));
    return std::move (parsed.value.programs);
}

void PresetActions::saveIntoBankFile (const juce::String& name, const SaveGuard& asked)
{
    const auto guard = forCurrentProgram (asked); // first: the name below is that program's
    auto& pm = presets;
    const auto programName = name.isNotEmpty() ? name : pm.currentName();
    FileRequest r;
    r.title = text (m::titleIntoBankFile (str (programName)));
    r.folder = pm.getLocations().banks();
    r.pattern = "*" + pm.getSchema().instrument().bankExtension;
    request (r, [weak = juce::WeakReference<PresetActions> (this), programName, guard] (const juce::File& f) {
        if (weak == nullptr || weak->programReplaced (guard)) // R25: also when the file dialog returns
            return;
        weak->showBankFileSlots (f, programName, guard);
    });
}

void PresetActions::showBankFileSlots (const juce::File& file, const juce::String& name, const SaveGuard& guard)
{
    juce::String error;
    const auto shown = std::make_shared<const std::vector<Program>> (bankFilePrograms (file, error));
    if (error.isNotEmpty())
    {
        failed (guard, error); // not a bank of this instrument: nothing changes (R17)
        return;
    }
    juce::PopupMenu menu;
    menu.addSectionHeader (text (m::slotMenuHeader (str (name))));
    for (int s = 0; s < static_cast<int> (shown->size()); ++s)
    {
        const auto& program = (*shown)[static_cast<size_t> (s)];
        menu.addItem (s + 1, presets.positionName (s) + "  " + (isEmptyProgram (presets.getSchema(), program) ? juce::String (m::kEmptySlot) : program.meta.name));
    }
    auto& anchor = lastOpener != nullptr ? *lastOpener.getComponent() : menuAnchor;
    runMenu (std::move (menu), anchor, [weak = juce::WeakReference<PresetActions> (this), file, shown, name, guard] (int choice) {
        handleBankFileSlotResult (weak, file, choice, shown, name, guard);
    });
}

void PresetActions::handleBankFileSlotResult (juce::WeakReference<PresetActions> actions, const juce::File& file, int choice,
                                              const std::shared_ptr<const std::vector<Program>>& shown, const juce::String& name, const SaveGuard& guard)
{
    if (choice <= 0 || actions == nullptr)
        return;
    auto& self = *actions;
    if (self.programReplaced (guard))
        return;
    const int slot = choice - 1;
    if (shown == nullptr || slot >= static_cast<int> (shown->size()))
        return;
    // The menu named the program it replaces (R14, R41): if the file holds another one or another version there by now,
    // nothing is written. The store compares, on the file it is about to write.
    const auto error = self.presets.storeInBankFile (file, slot, name, guard.epoch, StoreOver::Shown, (*shown)[static_cast<size_t> (slot)]);
    if (error == kSlotHoldsAnother)
    {
        self.tell (m::kBankFileChanged, m::MessageKind::NotSaved); // the menu's slot is stale: nothing is written, the window does not open again
        return;
    }
    if (error.isNotEmpty())
    {
        self.failed (guard, error);
        return;
    }
    const auto saved = str (self.presets.currentName()), fileName = str (file.getFileName());
    const auto place = self.placeOf (slot);
    self.stored (self.fitted ([&] (size_t limit, bool withFolder) { return m::savedIntoBankFile (saved, place, fileName, limit, withFolder); },
                              m::MessageKind::Saved),
                 self.bankFileWarning (file));
}

void PresetActions::saveProgramFile (const juce::String& suggested, const SaveGuard& asked)
{
    const auto guard = forCurrentProgram (asked); // first: the name below is that program's
    auto& pm = presets;
    const auto programs = pm.getLocations().programs();
    const auto name = suggested.isNotEmpty() ? suggested : pm.currentName();
    chooseAndSave (
        text (m::titleSaveProgram (str (name))), programs, pm.getSchema().instrument().programExtension, name,
        [this, &pm, epoch = guard.epoch] (const juce::File& f) {
            // R30: the name stored is the file's name; a name changed in the file dialog wins over the Name field.
            auto e = pm.saveProgramFile (f, f.getFileNameWithoutExtension(), epoch);
            if (e.isEmpty() && onProgramFile)
                onProgramFile();
            return e;
        },
        [this, &pm, programs] (const juce::File& f) {
            const auto saved = str (pm.currentName()), fileName = str (f.getFileName()), path = str (pathText (f, programs));
            return std::make_pair (fitted ([&] (size_t limit, bool withFolder) { return m::savedProgramFile (saved, fileName, path, limit, withFolder); },
                                           m::MessageKind::Saved),
                                   juce::String());
        },
        guard);
}

void PresetActions::saveToneFile (int part, const juce::String& suggested, const SaveGuard& asked)
{
    const auto guard = forCurrentProgram (asked); // first: the name below is that program's
    auto& pm = presets;
    const auto tones = pm.getLocations().tones();
    const auto partText = partName (part);
    const auto name = suggested.isNotEmpty() ? suggested : text (m::toneFileName (str (pm.currentName()), str (partText)));
    chooseAndSave (
        text (m::titleSaveTone (str (partText))), tones, pm.getSchema().instrument().toneExtension, name,
        [&pm, part, epoch = guard.epoch] (const juce::File& f) { return pm.saveToneFile (f, part, f.getFileNameWithoutExtension(), epoch); },
        [this, partText, tones] (const juce::File& f) {
            const auto partName = str (partText), fileName = str (f.getFileName()), folder = str (folderText (f, tones, "Tones"));
            return std::make_pair (fitted ([&] (size_t limit, bool withFolder) { return m::savedToneFile (partName, fileName, folder, limit, withFolder); },
                                           m::MessageKind::Saved),
                                   juce::String());
        },
        guard);
}

void PresetActions::saveBankCopy (std::optional<juce::File> named)
{
    auto& pm = presets;
    const auto banks = pm.getLocations().banks();
    SaveGuard guard; // the stored programs of the bank shown, so the bank is guarded and not the program
    guard.bank = named.has_value() ? named : pm.bankFile(); // first: the name below is that bank's
    if (bankReplaced (guard))
        return; // another bank is shown than the one the menu named
    const auto bank = pm.gridBankName(); // R28: "Factory" while the session's bank is pending or missing
    chooseAndSave (
        text (m::titleBankCopy (str (bank), pm.bankSize())), banks, pm.getSchema().instrument().bankExtension, text (m::bankCopyName (str (bank))),
        [&pm] (const juce::File& f) { return pm.saveBankCopy (f, f.getFileNameWithoutExtension()); },
        [this, &pm, bank, banks] (const juce::File& f) {
            const auto changed = pm.isModified() ? str (pm.currentName()) : std::string();
            const auto copied = str (bank), fileName = str (f.getFileName()), path = str (pathText (f, banks));
            int programs = 0;
            for (int s = 0; s < pm.bankSize(); ++s)
                programs += pm.isSlotEmpty (s) ? 0 : 1;
            const auto t = fitted (
                [&] (size_t limit, bool withFolder) { return m::savedBankFile (copied, programs, fileName, path, changed, limit, withFolder); },
                m::MessageKind::Saved);
            return std::make_pair (t, bankFileWarning (f));
        },
        guard);
}

// ---- The More... menu ----

juce::PopupMenu PresetActions::saveFileMenu() const
{
    juce::PopupMenu menu;
    menu.addSectionHeader (m::kSaveGroup);
    menu.addItem (kSaveProgram, m::kSaveProgramItem);
    for (int t = 0; t < presets.getSchema().numTones(); ++t)
        menu.addItem (kSaveTone + t, text (m::saveToneItem (str (partName (t)))));
    return menu;
}

juce::PopupMenu PresetActions::moreMenu() const
{
    // The grey text on the right says what each kind of file is (JUCE draws it where a shortcut would go).
    const auto item = [] (int id, const juce::String& label, const juce::String& explanation) {
        juce::PopupMenu::Item i (label);
        i.itemID = id;
        i.shortcutKeyDescription = explanation;
        return i;
    };
    auto menu = saveFileMenu();
    menu.addSectionHeader (m::kLoadGroup);
    menu.addItem (item (kLoadProgram, m::kLoadProgramItem, "both parts and all settings"));
    for (int t = 0; t < presets.getSchema().numTones(); ++t)
        menu.addItem (item (kLoadTone + t, text (m::loadToneItem (str (partName (t)))), "one part's sound"));
    menu.addSectionHeader (text (m::bankGroup (presets.bankSize())));
    menu.addItem (kOpenBank, m::kOpenBankItem);
    menu.addItem (kSaveBank, text (m::saveBankItem (str (presets.gridBankName())))); // R28: the bank whose programs are shown
    menu.addItem (kIntoBankFile, m::kIntoBankFileItem);
    menu.addItem (kIntoNewBank, m::kIntoNewBankItem);
    return menu;
}

void PresetActions::showMoreMenu (juce::Component& target)
{
    presets.refreshUserBank(); // R44
    lastOpener = &target; // where the slot menu of a bank file opens
    const auto named = presets.bankFile(); // first: the menu names that bank
    runMenu (moreMenu(), target, [weak = juce::WeakReference<PresetActions> (this), named] (int choice) {
        handleMoreMenuResult (weak, choice, named);
    });
}

void PresetActions::runMenu (juce::PopupMenu menu, juce::Component& target, std::function<void (int)> done, int minimumWidth)
{
    if (menuRunner)
    {
        menuRunner (std::move (menu), target, std::move (done));
        return;
    }
    auto options = juce::PopupMenu::Options().withMinimumWidth (minimumWidth);
    if (target.isShowing())
        options = options.withTargetComponent (target);
    menu.showMenuAsync (options, std::move (done));
}

bool PresetActions::bankChangedSince (std::optional<std::uint32_t> generation, const juce::String& message)
{
    if (! generation.has_value() || *generation == presets.bankGeneration())
        return false;
    report (message);
    return true;
}

void PresetActions::handleMoreMenuResult (juce::WeakReference<PresetActions> actions, int choice, std::optional<juce::File> bank)
{
    // JUCE calls a menu's callback with 0 when it is dismissed, also when the owner (with its editor) was
    // deleted while the menu was open: nothing of it may be touched then.
    if (choice == 0 || actions == nullptr)
        return;
    actions->handleMoreChoice (choice, std::move (bank));
}

bool PresetActions::saveToFile (int choice, const juce::String& name, const SaveGuard& guard)
{
    if (choice == kSaveProgram)
        saveProgramFile (name, guard);
    else if (choice >= kSaveTone && choice - kSaveTone < presets.getSchema().numTones())
    {
        const int part = choice - kSaveTone;
        saveToneFile (part, name.isEmpty() ? name : text (m::toneFileName (str (name), str (partName (part)))), guard);
    }
    else
        return false;
    return true;
}

void PresetActions::handleMoreChoice (int choice, std::optional<juce::File> bank)
{
    if (saveToFile (choice, {}, {}))
        return;
    if (choice == kLoadProgram)
        loadProgramFile();
    else if (choice == kOpenBank)
        loadBankFile();
    else if (choice == kSaveBank)
        saveBankCopy (std::move (bank));
    else if (choice == kIntoBankFile)
        saveIntoBankFile ({});
    else if (choice == kIntoNewBank)
        saveIntoNewBank ({});
    else if (choice >= kLoadTone && choice - kLoadTone < presets.getSchema().numTones())
        loadToneFile (choice - kLoadTone);
}

void PresetActions::showFile (const juce::File& file) const
{
    if (revealer)
        revealer (file);
    else
        file.revealToUser(); // the folder, when the file itself cannot be shown
}

std::vector<ui::model::SlotInfo> slotInfos (const PresetManager& presets)
{
    std::vector<ui::model::SlotInfo> list;
    for (int s = 0; s < presets.bankSize(); ++s)
    {
        const auto meta = presets.slotMeta (s);
        if (presets.isSlotEmpty (s))
            list.push_back ({ ui::model::kEmptySlot, {}, true }); // R39
        else
            list.push_back ({ meta.name.toStdString(), meta.category.toStdString() });
    }
    return list;
}

std::vector<std::string> positionNames (const PresetManager& presets)
{
    std::vector<std::string> list;
    for (int s = 0; s < presets.bankSize(); ++s)
        list.push_back (presets.positionName (s).toStdString());
    return list;
}

std::string bankUnavailableText (const PresetManager& presets)
{
    switch (presets.bankStatus())
    {
        case BankStatus::Missing:
            if (presets.bankName() == kUserBankName && presets.userBankState() == UserBankState::Unreadable)
                return ui::model::kUserUnreadableShort; // R45: it is there, but cannot be read
            return ("bank not found: " + presets.bankName()).toStdString();
        case BankStatus::Pending: return (presets.bankName() + " (loading)").toStdString();
        case BankStatus::User:
            if (presets.isUserBankShown() && presets.userBankState() == UserBankState::Unreadable)
                return ui::model::kUserUnreadableShort; // R45
            break;
        case BankStatus::Factory: break;
    }
    return {};
}
} // namespace vs::presets
