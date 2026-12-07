#include "common/presets/PresetActions.h"

#include "common/presets/PresetFiles.h"
#include "common/presets/PresetFormat.h"
#include "common/ui/models/SaveModel.h"

namespace vs::presets
{
namespace
{
namespace m = ui::model;

juce::String capitalised (const juce::String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }
std::string str (const juce::String& s) { return s.toStdString(); }
juce::String text (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
} // namespace

PresetActions::PresetActions (PresetManager& manager) : presets (manager) {}

PresetActions::~PresetActions()
{
    if (discardWindow != nullptr)
        discardWindow->exitModalState (0); // the editor closes with a question open: Cancel, nothing changes
}

juce::String PresetActions::discardQuestion() const
{
    return "Discard your unsaved changes to \"" + presets.currentName() + "\"?";
}

void PresetActions::confirmDiscard (std::function<void()> proceed)
{
    if (! presets.isModified())
    {
        proceed();
        return;
    }
    if (asking)
        return; // a question is open already
    asking = true;
    auto answer = [weak = juce::WeakReference<PresetActions> (this), next = std::move (proceed)] (bool discard) {
        if (auto* self = weak.get())
        {
            self->asking = false;
            self->discardWindow = nullptr;
            if (discard)
                next();
        }
    };
    const auto question = discardQuestion();
    if (discardAsker)
    {
        discardAsker (question, std::move (answer));
        return;
    }
    // Default: a window that does not block (no modal loop); Cancel answers Return and Esc.
    auto* window = new juce::AlertWindow ("Unsaved changes", question, juce::MessageBoxIconType::QuestionIcon);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::returnKey), juce::KeyPress (juce::KeyPress::escapeKey));
    window->addButton ("Discard changes", 1);
    discardWindow = window;
    window->enterModalState (true, juce::ModalCallbackFunction::create ([done = std::move (answer)] (int result) { done (result == 1); }), true);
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
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Presets", error);
}

void PresetActions::confirm (const juce::String& message)
{
    if (message.isNotEmpty() && onMessage)
        onMessage (message);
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
        start = (r.folder.isDirectory() ? r.folder : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory))
                    .getChildFile (juce::File::createLegalFileName (r.suggestedName) + r.extension);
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
                                   std::function<juce::String (const juce::File&)> action, std::function<juce::String (const juce::File&)> confirmation)
{
    FileRequest r;
    r.save = true;
    r.title = title;
    r.folder = folder;
    r.extension = extension;
    r.suggestedName = suggested;
    request (r, [weak = juce::WeakReference<PresetActions> (this), extension, run = std::move (action),
                 say = std::move (confirmation)] (const juce::File& chosen) {
        if (weak == nullptr)
            return;
        auto f = chosen;
        if (! f.hasFileExtension (extension))
            f = f.withFileExtension (extension);
        const auto error = run (f);
        if (error.isNotEmpty())
            weak->report (error); // also "written, but a session was restored meanwhile": never a confirmation
        else if (say)
            weak->confirm (say (f));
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
    confirmDiscard ([this] {
        auto& pm = presets;
        chooseAndLoad (text (m::titleLoadBank (pm.bankSize())), pm.getLocations().banks(), "*" + pm.getSchema().instrument().bankExtension,
                       [&pm] (const juce::File& f) { return pm.loadBankFile (f); });
    });
}

void PresetActions::loadToneFile (int part)
{
    auto& pm = presets;
    chooseAndLoad (text (m::titleLoadTone (str (partName (part)))), pm.getLocations().tones(), "*" + pm.getSchema().instrument().toneExtension,
                   [&pm, part] (const juce::File& f) { return pm.loadToneFile (f, part); });
}

// ---- Saving ----

bool PresetActions::savesInPlace() const
{
    return presets.bankStatus() == BankStatus::User && ! presets.isDetached();
}

void PresetActions::save (juce::Component& opener)
{
    if (! savesInPlace())
    {
        saveAs (opener);
        return;
    }
    const int slot = presets.currentIndex();
    const auto name = presets.currentName();
    const auto error = presets.storeInBank (slot);
    if (error.isNotEmpty())
        report (error);
    else
        confirm (text (m::savedInPlace (str (name), str (presets.positionName (slot)), str (presets.bankName()))));
}

void PresetActions::saveAs (juce::Component& opener)
{
    lastOpener = &opener;
    if (openSaveWindow)
        openSaveWindow (opener);
    else
        saveProgramFile(); // no window (an editor without one): the program file dialog; nothing is written before it
}

void PresetActions::storeInSlot (int slot, const juce::String& name, std::optional<std::uint32_t> generation)
{
    if (bankChangedSince (generation, m::kBankChanged))
        return;
    const bool wasLinked = ! presets.isDetached() && presets.bankStatus() == BankStatus::User;
    const int wasSlot = presets.currentIndex();
    const auto replaced = presets.programName (slot);
    const auto stored = name.isNotEmpty() ? name : presets.currentName();
    const auto error = presets.storeInBank (slot, name);
    if (error.isNotEmpty())
    {
        report (error);
        return;
    }
    const auto position = str (presets.positionName (slot));
    const auto bank = str (presets.bankName());
    // The name as the manager stored it (it cleans names), which is the current program's name now.
    const auto savedName = str (presets.currentName().isNotEmpty() ? presets.currentName() : stored);
    confirm (text (wasLinked && wasSlot == slot ? m::savedInPlace (savedName, position, bank) : m::savedIntoYourBank (savedName, position, bank, str (replaced))));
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

void PresetActions::saveIntoNewBank (const juce::String& name)
{
    auto& pm = presets;
    const auto& inst = pm.getSchema().instrument();
    const auto programName = name.isNotEmpty() ? name : pm.currentName();
    const auto previous = pm.bankStatus() == BankStatus::User ? pm.bankName() : juce::String();
    const auto banks = pm.getLocations().banks();
    chooseAndSave (
        text (m::titleNewBank (pm.bankSize())), banks, inst.bankExtension, text (m::newBankName (existingBankNames())),
        [&pm, programName] (const juce::File& f) { return pm.createBankFile (f, f.getFileNameWithoutExtension(), 0, programName); },
        [&pm, previous, banks] (const juce::File& f) {
            const auto t = m::savedIntoNewBank (str (pm.currentName()), str (pm.positionName (0)), str (pm.bankName()),
                                                str (folderText (f, banks, "Banks")), str (previous));
            return text (m::withBanksWarning (t, f.getParentDirectory() != banks));
        });
}

juce::StringArray PresetActions::bankFileNames (const juce::File& file, juce::String& error) const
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
    juce::StringArray names;
    for (int s = 0; s < presets.bankSize(); ++s)
        names.add (static_cast<size_t> (s) < parsed.value.programs.size() ? parsed.value.programs[static_cast<size_t> (s)].meta.name : juce::String ("Init"));
    return names;
}

void PresetActions::saveIntoBankFile (const juce::String& name)
{
    auto& pm = presets;
    const auto programName = name.isNotEmpty() ? name : pm.currentName();
    FileRequest r;
    r.title = text (m::titleIntoBankFile (str (programName)));
    r.folder = pm.getLocations().banks();
    r.pattern = "*" + pm.getSchema().instrument().bankExtension;
    request (r, [weak = juce::WeakReference<PresetActions> (this), programName] (const juce::File& f) {
        if (weak != nullptr)
            weak->showBankFileSlots (f, programName);
    });
}

void PresetActions::showBankFileSlots (const juce::File& file, const juce::String& name)
{
    juce::String error;
    const auto names = bankFileNames (file, error);
    if (error.isNotEmpty())
    {
        report (error); // not a bank of this instrument: nothing changes (R17)
        return;
    }
    juce::PopupMenu menu;
    menu.addSectionHeader ("Save " + text (m::quoted (str (name))) + " into which slot? It replaces the program named.");
    for (int s = 0; s < names.size(); ++s)
        menu.addItem (s + 1, presets.positionName (s) + "  " + names[s]);
    auto& anchor = lastOpener != nullptr ? *lastOpener.getComponent() : menuAnchor;
    runMenu (std::move (menu), anchor, [weak = juce::WeakReference<PresetActions> (this), file, names, name] (int choice) {
        handleBankFileSlotResult (weak, file, choice, names, name);
    });
}

void PresetActions::handleBankFileSlotResult (juce::WeakReference<PresetActions> actions, const juce::File& file, int choice,
                                              const juce::StringArray& shownNames, const juce::String& name)
{
    if (choice <= 0 || actions == nullptr)
        return;
    auto& self = *actions;
    const int slot = choice - 1;
    if (slot >= self.presets.bankSize() || slot >= shownNames.size())
        return;
    // The menu named the program it replaces (R14): if the file holds another one there by now, nothing is written.
    juce::String error;
    const auto now = self.bankFileNames (file, error);
    if (error.isNotEmpty())
    {
        self.report (error);
        return;
    }
    if (slot >= now.size() || now[slot] != shownNames[slot])
    {
        self.report ("The bank file changed; nothing was saved.");
        return;
    }
    error = self.presets.storeInBankFile (file, slot, name);
    if (error.isNotEmpty())
    {
        self.report (error);
        return;
    }
    auto& pm = self.presets;
    const auto t = m::savedIntoBankFile (str (pm.currentName()), str (pm.positionName (slot)), str (pm.bankName()), str (file.getFileName()));
    self.confirm (text (m::withBanksWarning (t, file.getParentDirectory() != pm.getLocations().banks())));
}

void PresetActions::saveProgramFile (const juce::String& suggested)
{
    auto& pm = presets;
    const auto programs = pm.getLocations().programs();
    const auto name = suggested.isNotEmpty() ? suggested : pm.currentName();
    chooseAndSave (
        text (m::titleSaveProgram (str (name))), programs, pm.getSchema().instrument().programExtension, name,
        [this, &pm] (const juce::File& f) {
            auto e = pm.saveProgramFile (f, f.getFileNameWithoutExtension());
            if (e.isEmpty() && onProgramFile)
                onProgramFile();
            return e;
        },
        [&pm, programs] (const juce::File& f) {
            return text (m::savedProgramFile (str (pm.currentName()), str (f.getFileName()), str (folderText (f, programs, "Programs"))));
        });
}

void PresetActions::saveToneFile (int part, const juce::String& suggested)
{
    auto& pm = presets;
    const auto tones = pm.getLocations().tones();
    const auto partText = partName (part);
    const auto name = suggested.isNotEmpty() ? suggested : text (m::toneFileName (str (pm.currentName()), str (partText)));
    chooseAndSave (
        text (m::titleSaveTone (str (partText))), tones, pm.getSchema().instrument().toneExtension, name,
        [&pm, part] (const juce::File& f) { return pm.saveToneFile (f, part, f.getFileNameWithoutExtension()); },
        [partText, tones] (const juce::File& f) {
            return text (m::savedToneFile (str (partText), str (f.getFileName()), str (folderText (f, tones, "Tones"))));
        });
}

void PresetActions::saveBankCopy()
{
    auto& pm = presets;
    const auto banks = pm.getLocations().banks();
    const auto bank = pm.bankName();
    chooseAndSave (
        text (m::titleBankCopy (str (bank), pm.bankSize())), banks, pm.getSchema().instrument().bankExtension, text (m::bankCopyName (str (bank))),
        [&pm] (const juce::File& f) { return pm.saveBankCopy (f, f.getFileNameWithoutExtension()); },
        [&pm, bank, banks] (const juce::File& f) {
            const auto changed = pm.isModified() ? str (pm.currentName()) : std::string();
            const auto t = m::savedBankCopy (str (bank), str (f.getFileName()), str (folderText (f, banks, "Banks")), changed);
            return text (m::withBanksWarning (t, f.getParentDirectory() != banks));
        });
}

// ---- The Load menu ----

void PresetActions::showLoadMenu (juce::Component& target)
{
    // The grey text on the right says what each kind of file is (JUCE draws it where a shortcut would go).
    const auto item = [] (int id, const juce::String& label, const juce::String& explanation) {
        juce::PopupMenu::Item i (label);
        i.itemID = id;
        i.shortcutKeyDescription = explanation;
        return i;
    };
    juce::PopupMenu menu;
    menu.addItem (item (1, "Program file...", "both parts and all settings"));
    menu.addItem (item (2, "Bank file...", juce::String (presets.bankSize()) + " programs, shown in the Browser"));
    menu.addSeparator();
    const auto& schema = presets.getSchema();
    for (int t = 0; t < schema.numTones(); ++t)
        menu.addItem (item (10 + t, "Tone file into " + capitalised (schema.toneKey (t)) + "...", "one part's sound"));

    runMenu (std::move (menu), target, [weak = juce::WeakReference<PresetActions> (this)] (int choice) { handleLoadMenuResult (weak, choice); });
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

void PresetActions::handleLoadMenuResult (juce::WeakReference<PresetActions> actions, int choice)
{
    // JUCE calls a menu's callback with 0 when it is dismissed, also when the owner (with its editor) was
    // deleted while the menu was open: nothing of it may be touched then.
    if (choice == 0 || actions == nullptr)
        return;
    actions->handleLoadChoice (choice);
}

void PresetActions::handleLoadChoice (int choice)
{
    if (choice == 1)
        loadProgramFile();
    else if (choice == 2)
        loadBankFile();
    else if (choice >= 10 && choice - 10 < presets.getSchema().numTones())
        loadToneFile (choice - 10);
}

std::vector<ui::model::SlotInfo> slotInfos (const PresetManager& presets)
{
    std::vector<ui::model::SlotInfo> list;
    for (int s = 0; s < presets.bankSize(); ++s)
    {
        const auto meta = presets.slotMeta (s);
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
        case BankStatus::Missing: return ("bank not found: " + presets.bankName()).toStdString();
        case BankStatus::Pending: return (presets.bankName() + " (loading)").toStdString();
        case BankStatus::Factory:
        case BankStatus::User: break;
    }
    return {};
}
} // namespace vs::presets
