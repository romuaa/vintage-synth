#pragma once

// What the Save window offers and every text of the save flow (docs/architecture.md 6b.6, the rules R11 to R14,
// R18 and R19 of docs/ui/save-design.md, whose texts these are). JUCE-free: plain UTF-8 strings and numbers, so
// it is tested on every target without a display.
//
//   placesFor           the "Where should it go?" rows for what is saved: never the factory bank; "Into your
//                       bank" only while a bank of the user's is shown; for one tone only "As a tone file..." is
//                       enabled (the others are shown greyed with the reason).
//   defaultPlace        your bank's slot when the program is linked to it; a new bank file in the factory bank;
//                       a program file when the program is in no slot. One tone: a tone file.
//   replacesText        "Replaces B3 "Glass Pad"" for the chosen slot (R14).
//   saveButtonText      "Save" when no file dialog follows, else "Save...".
//   suggested names     R18: the program's name; "<program> Lower"; "My bank", "My bank 2", ...; "<bank> copy".
//   currentProgramLine  the Browser's "Current program" line, six states.
//   confirmations       R13's sentences (and R19's), one per kind of save; each takes the longest name it shows whole
//                       (and, where it names a folder, whether it does), so that fitMessage can make it fit (R26).
//   messages            the help row's label for each kind of message (SAVED, NOT SAVED, NOTE).

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vs::ui::model
{
enum class SaveWhat
{
    Program,
    Tone
};

/** The places a save can go. There is no factory place: the factory bank is never written (R12). */
enum class SavePlace
{
    YourBank,    // a slot of the user's bank that is shown
    BankFile,    // a slot of another bank file of the user's (chosen in a file dialog, then the slot)
    NewBank,     // a new bank file: the program in A1, Init in the others (D2 "blank")
    ProgramFile, // a program file
    ToneFile     // a tone file (one part)
};

/** What the window needs to know about the manager's state when it opens. */
struct SaveState
{
    bool userBank = false;               // a bank file of the user's is shown (status User)
    bool linked = false;                 // the current program belongs to a slot of the bank shown
    int currentSlot = 0;                 // that slot (when linked)
    std::string bankName;                // the bank shown
    std::string programName;             // the current program's name
    std::vector<std::string> positions;  // "A1", "A2", ...
    std::vector<std::string> slotNames;  // the stored names of the bank shown, by slot
    std::string programExtension = ".vsprog", toneExtension = ".vstone";
    std::vector<std::string> partNames { "Lower", "Upper" };
};

struct PlaceRow
{
    SavePlace place;
    std::string label;       // "Into a new bank file..."
    std::string explanation; // "a new bank of 64; yours goes into A1" (empty for your bank: the slot chooser is there)
    bool enabled = true;
};

inline std::string quoted (const std::string& s) { return "\"" + s + "\""; }

/** R26: the longest name (a program's, a bank's or a file's) that a sentence shows whole, in characters. */
inline constexpr size_t kMaxShownName = 24;
/** R26 made exact: how far fitMessage shortens names before it drops the folder part, and the shortest it goes. */
inline constexpr size_t kFitNameFloor = 10, kMinShownName = 5;

/** The code point that starts at byte `i` of valid UTF-8 `s` (0 for a byte that does not start one). */
inline std::uint32_t codePointAt (const std::string& s, size_t i)
{
    const auto b = [&s] (size_t k) { return k < s.size() ? static_cast<std::uint32_t> (static_cast<unsigned char> (s[k])) : 0u; };
    const auto c = b (i);
    if (c < 0x80)
        return c;
    if ((c & 0xE0) == 0xC0)
        return ((c & 0x1F) << 6) | (b (i + 1) & 0x3F);
    if ((c & 0xF0) == 0xE0)
        return ((c & 0x0F) << 12) | ((b (i + 1) & 0x3F) << 6) | (b (i + 2) & 0x3F);
    if ((c & 0xF8) == 0xF0)
        return ((c & 0x07) << 18) | ((b (i + 1) & 0x3F) << 12) | ((b (i + 2) & 0x3F) << 6) | (b (i + 3) & 0x3F);
    return 0;
}

/** A combining mark of the Unicode blocks of combining diacritics (it belongs to the character before it). */
inline bool isCombiningMark (std::uint32_t c)
{
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1DC0 && c <= 0x1DFF) || (c >= 0x20D0 && c <= 0x20FF)
           || (c >= 0xFE20 && c <= 0xFE2F);
}

/** `name` cut in the middle when it is longer than `maxChars` characters: its start, "...", its end. The sentence
    around it is never cut. A character is a code point together with the combining marks that follow it (the blocks
    of isCombiningMark), so a cut never splits a multi-byte character nor separates a letter from its accent. Other
    sequences (emoji joined by U+200D, variation selectors) count as one character per code point and may be cut
    between two of them; the result is still valid UTF-8. A `maxChars` below kMinShownName leaves the name whole. */
inline std::string shortName (const std::string& name, size_t maxChars = kMaxShownName)
{
    std::vector<size_t> starts; // the byte offset of every character
    for (size_t i = 0; i < name.size(); ++i)
        if ((static_cast<unsigned char> (name[i]) & 0xC0) != 0x80 && (starts.empty() || ! isCombiningMark (codePointAt (name, i))))
            starts.push_back (i);
    if (starts.size() <= maxChars || maxChars < kMinShownName)
        return name;
    const size_t keep = maxChars - 3, front = (keep + 1) / 2, back = keep - front;
    return name.substr (0, starts[front]) + "..." + name.substr (starts[starts.size() - back]);
}

/** A file name with its stem shortened (the extension is kept whole). */
inline std::string shortFile (const std::string& fileName, size_t maxChars = kMaxShownName)
{
    const auto dot = fileName.rfind ('.');
    if (dot == std::string::npos || dot == 0)
        return shortName (fileName, maxChars);
    return shortName (fileName.substr (0, dot), maxChars) + fileName.substr (dot);
}

/** "Banks folder" or "<name> folder" with a long folder name cut in the middle. */
inline std::string shortFolder (const std::string& folder, size_t maxChars = kMaxShownName) { return shortName (folder, maxChars + 7); }

/** R26 made exact: the first form of a message that `fits` the help row. `build (limit, withFolder)` makes the message
    with every name shortened to `limit` characters and with or without its folder part. Names are shortened further
    in the middle (from kMaxShownName down to kFitNameFloor), then the folder part is dropped and the names are
    shortened on down to kMinShownName. The end of the sentence is never cut; when nothing fits (a help row far
    narrower than the editor's), the shortest form is returned. Without `fits` the message is as built at
    kMaxShownName with its folder. */
inline std::string fitMessage (const std::function<std::string (size_t limit, bool withFolder)>& build, const std::function<bool (const std::string&)>& fits)
{
    if (! fits)
        return build (kMaxShownName, true);
    for (size_t limit = kMaxShownName; limit >= kFitNameFloor; --limit)
        if (auto t = build (limit, true); fits (t))
            return t;
    for (size_t limit = kFitNameFloor; limit >= kMinShownName; --limit)
        if (auto t = build (limit, false); fits (t))
            return t;
    return build (kMinShownName, false);
}

// ---- The help row's messages ----
/** What a message in the help row is: the label before it says so ("Message labels", docs/ui/save-design.md). */
enum class MessageKind
{
    Saved,    // a confirmation (R13): "SAVED"
    NotSaved, // "The program changed; nothing was saved." and the two "changed; nothing was saved" texts: "NOT SAVED"
    Note      // the warning of R19 and every other message: "NOTE"
};
inline const char* messageLabel (MessageKind k)
{
    switch (k)
    {
        case MessageKind::Saved: return "SAVED";
        case MessageKind::NotSaved: return "NOT SAVED";
        case MessageKind::Note: break;
    }
    return "NOTE";
}

inline std::string partName (const SaveState& s, int part)
{
    return part >= 0 && static_cast<size_t> (part) < s.partNames.size() ? s.partNames[static_cast<size_t> (part)] : std::string ("Lower");
}

inline std::string positionOf (const SaveState& s, int slot)
{
    return slot >= 0 && static_cast<size_t> (slot) < s.positions.size() ? s.positions[static_cast<size_t> (slot)] : std::string();
}

// ---- The window's fixed texts ----
inline constexpr const char* kSaveTitle = "SAVE";
inline constexpr const char* kWhatQuestion = "What do you want to save?";
inline constexpr const char* kWhereQuestion = "Where should it go?";
inline constexpr const char* kNameLabel = "Name";
inline constexpr const char* kProgramChoice = "The program";
inline constexpr const char* kProgramExplanation = "both parts' sounds and all settings (what the top bar shows)";
inline constexpr const char* kToneChoice = "One tone";
inline constexpr const char* kToneExplanation = "the sound of one part only";
inline constexpr const char* kFactoryLine = "Factory programs cannot be changed. Your version is saved as your own.";
inline constexpr const char* kCancel = "Cancel";
inline constexpr const char* kBankChanged = "The bank changed; nothing was saved.";
inline constexpr const char* kBankFileChanged = "The bank file changed; nothing was saved.";
/** R25: the program was replaced while the Save window (or a file dialog of a save) was open. */
inline constexpr const char* kProgramChanged = "The program changed; nothing was saved.";
/** The bank file dialog of R24 returned after the program was replaced: nothing is loaded. */
inline constexpr const char* kNoBankLoaded = "The program changed; no bank was loaded.";
/** Above the places of a Save window opened again (R29) whose place is not offered now (R25 made exact). */
inline constexpr const char* kBankNotAvailable = "Your bank is not available now; choose where to save.";
inline constexpr const char* kBankNotShown = "The bank you chose is not shown now; choose where to save.";
inline constexpr const char* kQuestionTitle = "Unsaved changes";
inline constexpr const char* kDiscard = "Discard changes";
inline std::string discardQuestion (const std::string& programName) { return "Discard your unsaved changes to " + quoted (shortName (programName)) + "?"; }
/** The header of the slot menu of "Into a bank file of yours...". */
inline std::string slotMenuHeader (const std::string& programName)
{
    return "Save " + quoted (shortName (programName)) + " into which slot? It replaces the program named.";
}

/** The label of the row "Into your bank", the bank's name cut in the middle to `limit` characters. */
inline std::string yourBankLabel (const std::string& bankName, size_t limit = kMaxShownName) { return "Into your bank " + quoted (shortName (bankName, limit)); }

/** The rows of "Where should it go?" in order. */
inline std::vector<PlaceRow> placesFor (const SaveState& s, SaveWhat what)
{
    const bool tone = what == SaveWhat::Tone;
    const std::string banksOnlyPrograms = "banks hold whole programs only";
    const auto size = std::to_string (s.positions.size());
    const auto first = s.positions.empty() ? std::string ("A1") : s.positions.front();
    std::vector<PlaceRow> rows;
    if (s.userBank)
        rows.push_back ({ SavePlace::YourBank, yourBankLabel (s.bankName), tone ? banksOnlyPrograms : std::string(), ! tone });
    rows.push_back ({ SavePlace::BankFile, "Into a bank file of yours...", tone ? banksOnlyPrograms : "you choose the file, then the slot", ! tone });
    rows.push_back ({ SavePlace::NewBank, "Into a new bank file...", tone ? banksOnlyPrograms : "a new bank of " + size + "; yours goes into " + first, ! tone });
    rows.push_back ({ SavePlace::ProgramFile, "As a program file...",
                      tone ? std::string ("a program file holds both parts") : "one program in one file (" + s.programExtension + ")", ! tone });
    if (tone)
        rows.push_back ({ SavePlace::ToneFile, "As a tone file...", "one part's sound (" + s.toneExtension + "); load it later into either part", true });
    return rows;
}

inline bool offers (const SaveState& s, SaveWhat what, SavePlace place)
{
    for (const auto& r : placesFor (s, what))
        if (r.place == place)
            return r.enabled;
    return false;
}

inline SavePlace defaultPlace (const SaveState& s, SaveWhat what)
{
    if (what == SaveWhat::Tone)
        return SavePlace::ToneFile;
    if (s.userBank && s.linked)
        return SavePlace::YourBank;
    if (! s.linked)
        return SavePlace::ProgramFile;
    return SavePlace::NewBank; // the factory bank
}

/** The slot "Into your bank" starts at: the program's own slot when it is linked to the bank shown, else A1. */
inline int defaultSlot (const SaveState& s)
{
    return s.userBank && s.linked && s.currentSlot >= 0 && static_cast<size_t> (s.currentSlot) < s.positions.size() ? s.currentSlot : 0;
}

/** The factory line is shown while the bank shown is not one of the user's. */
inline bool showsFactoryLine (const SaveState& s) { return ! s.userBank; }

inline std::string replacesText (const SaveState& s, int slot)
{
    if (slot < 0 || static_cast<size_t> (slot) >= s.slotNames.size())
        return {};
    return "Replaces " + positionOf (s, slot) + " " + quoted (shortName (s.slotNames[static_cast<size_t> (slot)]));
}

inline bool needsFileDialog (SavePlace p) { return p != SavePlace::YourBank; }

inline std::string saveButtonText (SavePlace p) { return needsFileDialog (p) ? "Save..." : "Save"; }

// ---- Suggested names (R18) ----

/** A tone file: the program's name and the part ("Copper Fanfare Lower"). */
inline std::string toneFileName (const std::string& programName, const std::string& part)
{
    return programName.empty() ? part : programName + " " + part;
}

/** The name field's start: the program's name, or for one tone the tone file's name. */
inline std::string suggestedName (const SaveState& s, SaveWhat what, int part)
{
    return what == SaveWhat::Tone ? toneFileName (s.programName, partName (s, part)) : s.programName;
}

inline std::string asciiLower (std::string t)
{
    for (auto& c : t)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char> (c - 'A' + 'a');
    return t;
}

/** A new bank: "My bank", then "My bank 2", ...: the first name that no file in `existing` (names without their
    extension, compared without regard to ASCII case) has. Never a program's name. */
inline std::string newBankName (const std::vector<std::string>& existing)
{
    const auto taken = [&existing] (const std::string& name) {
        for (const auto& e : existing)
            if (asciiLower (e) == asciiLower (name))
                return true;
        return false;
    };
    std::string name = "My bank";
    for (int n = 2; taken (name); ++n)
        name = "My bank " + std::to_string (n);
    return name;
}

/** A copy of a bank: "<bank> copy" ("Factory copy"). */
inline std::string bankCopyName (const std::string& bankName) { return (bankName.empty() ? std::string ("Bank") : bankName) + " copy"; }

// ---- The Browser's "Current program" line ----

struct CurrentProgram
{
    bool yourBank = false;        // the bank shown is the user's (or one a session is about to show)
    bool linked = false;
    bool modified = false;
    bool fromProgramFile = false; // the editor saw it come from a program file (not saved with the session)
    std::string position, name, bankName;
};

/** The line in three runs: "Current program: ", the program in bold ("A3 "Copper Fanfare""), the rest. */
struct LineParts
{
    std::string lead, bold, tail;
    std::string text() const { return lead + bold + tail; }
};

inline LineParts currentProgramParts (const CurrentProgram& c)
{
    LineParts p;
    p.lead = "Current program: ";
    const auto star = std::string (c.modified ? " *" : "");
    if (! c.linked)
    {
        p.bold = quoted (c.name);
        p.tail = c.modified ? star + ", in no slot of this bank. Save asks where to keep it."
                            : std::string (", in no slot of this bank") + (c.fromProgramFile ? " (from a program file)" : "") + ". Save asks where to keep it.";
        return p;
    }
    p.bold = c.position + " " + quoted (c.name);
    if (! c.yourBank)
        p.tail = c.modified ? star + ", changed. Factory programs cannot be changed: Save keeps your version as your own." : std::string (", factory bank.");
    else
        p.tail = c.modified ? star + ", changed. Save writes it into " + c.position + " of " + quoted (c.bankName) + "." : ", your bank " + quoted (c.bankName) + ".";
    return p;
}

inline std::string currentProgramLine (const CurrentProgram& c) { return currentProgramParts (c).text(); }

/** The note under the Browser's panel. `fileName`: the bank's file name when it is in the Banks folder, else empty. */
inline constexpr const char* kFactoryNote = "Factory programs cannot be changed. Save keeps your version as your own program.";
inline std::string yourBankNote (const std::string& bank, const std::string& fileName)
{
    return "Your bank " + quoted (shortName (bank)) + " (" + (fileName.empty() ? std::string ("outside the Banks folder") : shortFile (fileName))
           + "). Save writes into it.";
}

// ---- Confirmations (R13, R19). `folder`: "Banks folder", "Programs folder", ... ----

inline constexpr const char* kOutsideBanks =
    "Songs find banks only in the Banks folder, so this one will be reported as not found when a song is reopened.";

// `limit`: the longest name shown whole (shortName); `withFolder`: false drops the folder part " (Banks folder)" (R26
// made exact: fitMessage uses both when a sentence is wider than the help row).

inline std::string savedInPlace (const std::string& name, const std::string& position, const std::string& bank, size_t limit = kMaxShownName)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + position + " of your bank " + quoted (shortName (bank, limit)) + ".";
}

inline std::string savedIntoYourBank (const std::string& name, const std::string& position, const std::string& bank, const std::string& replaced,
                                      size_t limit = kMaxShownName)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + position + " of your bank " + quoted (shortName (bank, limit)) + ", replacing "
           + quoted (shortName (replaced, limit)) + ". Current program: " + position + ".";
}

inline std::string folderPart (const std::string& folder, size_t limit, bool withFolder)
{
    return withFolder ? " (" + shortFolder (folder, limit) + ")" : std::string();
}

/** `previous`: the bank shown before (empty: the factory bank). */
inline std::string savedIntoNewBank (const std::string& name, const std::string& position, const std::string& bank, const std::string& folder,
                                     const std::string& previous, size_t limit = kMaxShownName, bool withFolder = true)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + position + " of the new bank " + quoted (shortName (bank, limit))
           + folderPart (folder, limit, withFolder) + ". The grid now shows it; "
           + (previous.empty() ? std::string ("the factory bank") : "your bank " + quoted (shortName (previous, limit))) + " is unchanged.";
}

/** The file's name stands where the other confirmations name a folder: `withFolder` false drops it. */
inline std::string savedIntoBankFile (const std::string& name, const std::string& position, const std::string& bank, const std::string& fileName,
                                      size_t limit = kMaxShownName, bool withFolder = true)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + position + " of your bank " + quoted (shortName (bank, limit))
           + (withFolder ? " (" + shortFile (fileName, limit) + ")" : std::string()) + ". The grid now shows " + quoted (shortName (bank, limit)) + ".";
}

inline std::string savedProgramFile (const std::string& name, const std::string& fileName, const std::string& folder, size_t limit = kMaxShownName,
                                     bool withFolder = true)
{
    return "Saved the program " + quoted (shortName (name, limit)) + " as " + shortFile (fileName, limit) + folderPart (folder, limit, withFolder)
           + ". Current program: that file, in no slot.";
}

inline std::string savedToneFile (const std::string& part, const std::string& fileName, const std::string& folder, size_t limit = kMaxShownName,
                                  bool withFolder = true)
{
    return "Saved the " + part + " part's sound as " + shortFile (fileName, limit) + folderPart (folder, limit, withFolder) + ". Nothing else changed.";
}

/** `changedProgram`: the current program's name when it has unsaved changes (they are not in the copy), else empty. */
inline std::string savedBankCopy (const std::string& bank, const std::string& fileName, const std::string& folder, const std::string& changedProgram,
                                  size_t limit = kMaxShownName, bool withFolder = true)
{
    auto t = "Saved a copy of " + quoted (shortName (bank, limit)) + " as " + shortFile (fileName, limit) + folderPart (folder, limit, withFolder)
             + ". The grid still shows " + quoted (shortName (bank, limit)) + ".";
    if (! changedProgram.empty())
        t += " Your unsaved changes to " + quoted (shortName (changedProgram, limit)) + " are not in the copy.";
    return t;
}

/** R19's sentence, a message of its own shown after the confirmation (R26), when a bank file was written outside the
    Banks folder; else empty. */
inline std::string banksWarning (bool outsideBanks) { return outsideBanks ? std::string (kOutsideBanks) : std::string(); }

// ---- File dialog titles ----
inline std::string titleSaveProgram (const std::string& name) { return "Save the program " + quoted (name) + " as a program file"; }
inline std::string titleSaveTone (const std::string& part) { return "Save the " + part + " part's sound as a tone file"; }
inline std::string titleNewBank (int size) { return "Name the new bank file (" + std::to_string (size) + " programs)"; }
inline std::string titleIntoBankFile (const std::string& name) { return "Choose your bank file to save " + quoted (name) + " into"; }
inline std::string titleBankCopy (const std::string& bank, int size)
{
    return "Save a copy of the bank " + quoted (bank) + " (" + std::to_string (size) + " programs)";
}
inline std::string titleLoadProgram() { return "Load a program file (both parts and all settings)"; }
inline std::string titleLoadBank (int size) { return "Load a bank file (" + std::to_string (size) + " programs)"; }
inline std::string titleLoadTone (const std::string& part) { return "Load a tone file into the " + part + " part"; }
} // namespace vs::ui::model
