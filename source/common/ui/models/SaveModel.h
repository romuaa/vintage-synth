#pragma once

// The states of the Save window and every text of the save flow (docs/architecture.md 6b.6 and 6b.7; the rules R38 to
// R50 and the table "Texts" of docs/ui/user-bank-design.md, whose texts these are; what stays of
// docs/ui/save-design.md: R13, R19, R26). JUCE-free: plain UTF-8 strings and numbers, so it is tested on every
// target without a display.
//
//   SaveAsk             what the Save window asks: a new program, another version in the slot, User full, User
//                       unreadable.
//   SlotPlace           a slot as the texts name it: "User B3", or "B3 of "My bank"" for a bank file.
//   suggested names     a tone file "<program> Lower"; a new bank "My bank", "My bank 2", ...; "<bank> copy".
//   currentProgramLine  the Browser's "Current program" line.
//   confirmations       R13's sentences (and R19's), one per kind of save; each takes the longest name it shows whole
//                       (and, where it names a folder, whether it does), so that fitMessage can make it fit (R26).
//   messages            the help row's label for each kind of message (SAVED, NOT SAVED, NOTE).

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vs::ui::model
{
/** What the Save window asks (docs/ui/user-bank-design.md, section 3). */
enum class SaveAsk
{
    NewProgram,   // the name; the program goes into the first empty User slot
    OtherVersion, // the program's slot holds another version by now: keep both, or replace it (R41)
    Full,         // User has no empty slot: which program to replace (R48)
    Unreadable    // the bank cannot be read: nothing can be saved into it (R45)
};

/** A slot as the texts name it. */
struct SlotPlace
{
    std::string position; // "B3"
    bool user = true;     // a slot of User, else of the bank file named:
    std::string bankName;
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

/** "User B3", or "B3 of "My bank"". */
inline std::string placeText (const SlotPlace& p, size_t limit = kMaxShownName)
{
    return p.user ? "User " + p.position : p.position + " of " + quoted (shortName (p.bankName, limit));
}

// ---- The window's fixed texts ----
inline constexpr const char* kSaveTitle = "SAVE";
inline constexpr const char* kNameLabel = "Name";
inline constexpr const char* kFactoryStays = "The factory program stays as it is.";
inline constexpr const char* kUserUnreadable = "Your User bank cannot be read, so nothing can be saved into it. The file is left as it is.";
inline constexpr const char* kUserUnreadableShort = "User (cannot be read)"; // where a bank's name stands
inline constexpr const char* kEmptySlot = "(empty)";
inline constexpr const char* kSaved = "Saved"; // on the Save button, for 2 seconds after a save
inline constexpr const char* kReplaceButton = "Replace";
inline constexpr const char* kClose = "Close";
inline constexpr const char* kShowFile = "Show the file";
inline constexpr const char* kMore = "More...";
inline constexpr const char* kCancel = "Cancel";
inline constexpr const char* kBankChanged = "The bank changed; nothing was saved.";
inline constexpr const char* kBankFileChanged = "The bank file changed; nothing was saved.";
/** R25: the program was replaced while the Save window (or a file dialog of a save) was open. */
inline constexpr const char* kProgramChanged = "The program changed; nothing was saved.";
/** The bank file dialog of R24 returned after the program was replaced: nothing is loaded. */
inline constexpr const char* kNoBankLoaded = "The program changed; no bank was loaded.";
inline constexpr const char* kQuestionTitle = "Unsaved changes";
inline constexpr const char* kDiscard = "Discard changes";
inline std::string discardQuestion (const std::string& programName) { return "Discard your unsaved changes to " + quoted (shortName (programName)) + "?"; }
/** The header of the slot menu of "Into a bank file of yours...". */
inline std::string slotMenuHeader (const std::string& programName)
{
    return "Save " + quoted (shortName (programName)) + " into which slot? It replaces the program named.";
}

/** The window's line for a new program. `position`: the first empty User slot. */
inline std::string goesInto (const std::string& position) { return "Goes into User " + position + ", the first free slot."; }

/** The question when the slot holds another version than the one the program came from. */
inline std::string holdsAnother (const SlotPlace& place, const std::string& heldName, const std::string& ownName, size_t limit = kMaxShownName)
{
    return placeText (place, limit) + " holds " + (heldName == ownName ? "another version now: " + quoted (shortName (heldName, limit)) + "."
                                                                       : quoted (shortName (heldName, limit)) + " now.");
}
/** `position`: the first empty User slot. */
inline std::string keepBoth (const std::string& position) { return "Keep both: save this one into User " + position + " (free)"; }
inline constexpr const char* kKeepBothFull = "Keep both: User is full, you choose a program to replace";
inline constexpr const char* kKeepBothUnreadable = "Keep both: not possible, your User bank cannot be read";
inline std::string replaceTheOne (const SlotPlace& place, size_t limit = kMaxShownName) { return "Replace the one in " + placeText (place, limit); }

inline std::string userFull (int size) { return "User is full (" + std::to_string (size) + " programs). Choose one to replace:"; }

inline std::string bankFileUnreadable (const std::string& bank, size_t limit = kMaxShownName)
{
    return "The bank file " + quoted (shortName (bank, limit)) + " cannot be read, so nothing can be saved into it. The file is left as it is.";
}

// ---- Suggested names of files (R18; a program's name in User: PresetManager::suggestedUserName) ----

/** A tone file: the program's name and the part ("Copper Fanfare Lower"). */
inline std::string toneFileName (const std::string& programName, const std::string& part)
{
    return programName.empty() ? part : programName + " " + part;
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
    bool factory = true;          // linked to a factory slot; else to a slot of User or of a bank file:
    bool user = false;            // ... of User (also one a session is about to show)
    bool linked = false;
    bool modified = false;
    bool fromProgramFile = false; // the editor saw it come from a program file (not saved with the session)
    std::string position, name, bankName;
};

/** The line in three runs: "Current program: ", the program in bold ("User B3 "Glass Pad""), the rest. */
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
        p.tail = star + ", in no slot" + (c.fromProgramFile && ! c.modified ? " (from a program file)" : "") + ". Save puts it into User.";
        return p;
    }
    if (c.factory || c.user)
    {
        p.bold = std::string (c.factory ? "Factory " : "User ") + c.position + " " + quoted (c.name);
        p.tail = ! c.modified ? std::string (".") : star + (c.factory ? ", changed. Save puts your version into User." : ", changed. Save stores it there.");
        return p;
    }
    p.bold = c.position + " " + quoted (c.name);
    p.tail = star + " of " + quoted (shortName (c.bankName)) + (c.modified ? ", changed. Save stores it there." : ".");
    return p;
}

inline std::string currentProgramLine (const CurrentProgram& c) { return currentProgramParts (c).text(); }

/** The note under the Browser's panel: what the bank shown is. */
inline constexpr const char* kFactoryNote = "The 64 programs that come with the plugin. They never change.";
inline constexpr const char* kUserNote = "Your own 64 slots. Save puts your programs here.";
/** `fileName`: the bank's file name when it is in the Banks folder, else empty. */
inline std::string bankFileNote (const std::string& bank, const std::string& fileName)
{
    return "Bank file " + quoted (shortName (bank)) + " (" + (fileName.empty() ? std::string ("outside the Banks folder") : shortFile (fileName))
           + "). Save stores its programs back into it.";
}

// ---- Confirmations (R13, R19). `folder`: "Banks folder", ...; `path`: "Exitium/Vintage Synth/Programs", or the name of a
// folder elsewhere ----

inline constexpr const char* kOutsideBanks =
    "Songs find banks only in the Banks folder, so this one will be reported as not found when a song is reopened.";

// `limit`: the longest name shown whole (shortName); `withFolder`: false drops the folder part " (Banks folder)" (R26
// made exact: fitMessage uses both when a sentence is wider than the help row).

/** A new program in User. `fromFactory`: it was a factory program. */
inline std::string savedIntoUser (const std::string& name, const std::string& position, bool fromFactory, size_t limit = kMaxShownName)
{
    return "Saved " + quoted (shortName (name, limit)) + " into User " + position + "." + (fromFactory ? " The factory program is unchanged." : "");
}

/** Into the slot the program is linked to. */
inline std::string savedInPlace (const std::string& name, const SlotPlace& place, size_t limit = kMaxShownName)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + placeText (place, limit) + ".";
}

/** Over the program `replaced`, after the question that named it. */
inline std::string savedReplacing (const std::string& name, const SlotPlace& place, const std::string& replaced, size_t limit = kMaxShownName)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + placeText (place, limit) + ", replacing " + quoted (shortName (replaced, limit)) + ".";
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
           + (previous.empty() ? std::string ("the factory bank") : quoted (shortName (previous, limit))) + " is unchanged.";
}

/** The file's name stands where the other confirmations name a folder: `withFolder` false drops it. */
inline std::string savedIntoBankFile (const std::string& name, const SlotPlace& place, const std::string& fileName, size_t limit = kMaxShownName,
                                      bool withFolder = true)
{
    return "Saved " + quoted (shortName (name, limit)) + " into " + placeText (place, limit)
           + (withFolder ? " (" + shortFile (fileName, limit) + ")" : std::string()) + ". The grid now shows it.";
}

/** " in Exitium/Vintage Synth/Programs" */
inline std::string inPath (const std::string& path, size_t limit, bool withFolder)
{
    return withFolder ? " in " + shortFolder (path, limit) : std::string();
}

inline std::string savedProgramFile (const std::string& name, const std::string& fileName, const std::string& path, size_t limit = kMaxShownName,
                                     bool withFolder = true)
{
    return "Saved a copy of " + quoted (shortName (name, limit)) + " as " + shortFile (fileName, limit) + inPath (path, limit, withFolder) + ".";
}

inline std::string savedToneFile (const std::string& part, const std::string& fileName, const std::string& folder, size_t limit = kMaxShownName,
                                  bool withFolder = true)
{
    return "Saved the " + part + " part's sound as " + shortFile (fileName, limit) + folderPart (folder, limit, withFolder) + ". Nothing else changed.";
}

/** The stored programs of the bank shown, in a file. `programs`: how many it holds (empty slots not counted);
    `changedProgram`: the current program's name when it has unsaved changes (they are not in the file), else empty. */
inline std::string savedBankFile (const std::string& bank, int programs, const std::string& fileName, const std::string& path, const std::string& changedProgram,
                                  size_t limit = kMaxShownName, bool withFolder = true)
{
    auto t = "Saved " + quoted (shortName (bank, limit)) + " (" + std::to_string (programs) + (programs == 1 ? " program" : " programs") + ") as "
             + shortFile (fileName, limit) + inPath (path, limit, withFolder) + ".";
    if (! changedProgram.empty())
        t += " Your unsaved changes to " + quoted (shortName (changedProgram, limit)) + " are not in it.";
    return t;
}

/** R19's sentence, a message of its own shown after the confirmation (R26), when a bank file was written outside the
    Banks folder; else empty. */
inline std::string banksWarning (bool outsideBanks) { return outsideBanks ? std::string (kOutsideBanks) : std::string(); }

// ---- The More... menu (R50) ----
inline constexpr const char* kSaveGroup = "Save what you hear";
inline constexpr const char* kLoadGroup = "Load";
inline constexpr const char* kSaveProgramItem = "As a program file...";
inline std::string saveToneItem (const std::string& part) { return part + " part only, as a tone file..."; }
inline constexpr const char* kLoadProgramItem = "Program file...";
inline std::string loadToneItem (const std::string& part) { return "Tone file into " + part + "..."; }
inline std::string bankGroup (int size) { return "Bank files (" + std::to_string (size) + " programs in one file)"; }
inline constexpr const char* kOpenBankItem = "Open bank file...";
inline std::string saveBankItem (const std::string& bank) { return "Save " + quoted (shortName (bank)) + " as a bank file..."; }
// The two saves of the old Save window; they stay here until the slot actions of a bank file replace them (U4).
inline constexpr const char* kIntoBankFileItem = "Save this program into a bank file...";
inline constexpr const char* kIntoNewBankItem = "Save this program into a new bank file...";

// ---- File dialog titles ----
inline std::string titleSaveProgram (const std::string& name) { return "Save the program " + quoted (name) + " as a program file"; }
inline std::string titleSaveTone (const std::string& part) { return "Save the " + part + " part's sound as a tone file"; }
inline std::string titleNewBank (int size) { return "Name the new bank file (" + std::to_string (size) + " programs)"; }
inline std::string titleIntoBankFile (const std::string& name) { return "Choose the bank file to save " + quoted (name) + " into"; }
inline std::string titleBankCopy (const std::string& bank, int size)
{
    return "Save " + quoted (bank) + " as a bank file (" + std::to_string (size) + " programs)";
}
inline std::string titleLoadProgram() { return "Load a program file (both parts and all settings)"; }
inline std::string titleLoadBank (int size) { return "Open a bank file (" + std::to_string (size) + " programs)"; }
inline std::string titleLoadTone (const std::string& part) { return "Load a tone file into the " + part + " part"; }
} // namespace vs::ui::model
