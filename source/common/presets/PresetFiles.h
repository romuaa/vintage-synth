#pragma once

// File access for presets: the one bounded reader every preset file read goes through, and the
// rules for the bank reference stored in a host session (untrusted: a session can come from
// anywhere). Message thread only (never the audio thread, never from setStateInformation).

#include <juce_core/juce_core.h>

#include <cstdint>
#include <filesystem>
#include <string>

namespace vs::presets
{
/** Reads a preset file into `out`. Only a regular file is read (not a FIFO, device, socket or
    directory), its size must be > 0 and <= maxBytes, and at most maxBytes + 1 bytes are ever read
    through a stream (a file that grows while being read is rejected, nothing is read "to the end").
    On POSIX the file is opened without blocking (a FIFO cannot stall the open) and checked on the
    open descriptor (no gap between the check and the read). With followSymlinks false a symbolic
    link is refused. Returns an empty string on success, else a message (and `out` is empty). */
juce::String readPresetFile (const juce::File& file, size_t maxBytes, bool followSymlinks, std::string& out);

/** What a read found (R45 of docs/ui/user-bank-design.md): "no file" is not "a file that cannot be read". */
enum class FileState
{
    Ok,
    Absent,    // there is nothing of that name (nor its folder)
    Unreadable // something is there, or may be (no permission, a link not followed, a folder, empty, too large, a
               // placeholder of a file a cloud service has not downloaded): never to be treated as "no file"
};
/** readPresetFile, telling those apart. `message`: as readPresetFile returns it ("" for Ok). A placeholder is a
    hidden file beside the missing one named "." + its whole name + "." + anything. */
FileState readPresetFileState (const juce::File& file, size_t maxBytes, bool followSymlinks, std::string& out, juce::String& message);

/** When and how large a file is now, to see whether it changed since it was read (R44). Asks the file system only:
    the file is not opened. Links are followed; whether it is one, and the permissions, count too: both can make a
    file readable or not with its time and size as before (R45). */
struct FileStamp
{
    bool known = false;  // false: never asked; differs from every stamp that was
    bool exists = false; // an ordinary file is there
    bool link = false;   // the name is a symbolic link (also one that leads nowhere)
    std::filesystem::perms permissions = std::filesystem::perms::none;
    std::uintmax_t size = 0;
    std::filesystem::file_time_type time {};
    bool operator== (const FileStamp& o) const noexcept
    {
        return known == o.known && exists == o.exists && link == o.link && permissions == o.permissions && size == o.size && time == o.time;
    }
    bool operator!= (const FileStamp& o) const noexcept { return ! (*this == o); }
};
FileStamp stampOf (const juce::File& file);

/** Whether the file carries no write permission for its owner; on Windows: its read-only attribute. False when that
    cannot be told (the write then decides). */
bool isMarkedReadOnly (const juce::File& file);

/** Whether `file` itself is a symbolic link (not: any other reparse point of Windows). */
bool isLinkFile (const juce::File& file);

/** Whether there is something at `file` (at the end of its links) that is neither an ordinary file nor a
    folder: a pipe, a device, a socket. A save must not replace it. */
bool isSpecialFile (const juce::File& file);

/** The file a save onto `file` writes (docs/ui/save-design.md R37), in `target`: a save never replaces a
    symbolic link by a plain file. Not a link: `file` itself. A link, with followSymlinks true: the file the
    system itself opens or would create through it, with the links of its folder resolved too (it need not
    exist; its folder must).
    A link, with followSymlinks false (a place whose links are not read either): refused. Returns "" or
    the message (and nothing may be written). The caller still checks what `target` is. */
juce::String resolveSaveTarget (const juce::File& file, bool followSymlinks, juce::File& target);

/** The file `name` (a file name, no path) in `folder`. The name is never read as a path, unlike with getChildFile and
    getSiblingFile, which take "~x" for a home folder. */
juce::File fileInFolder (const juce::File& folder, const juce::String& name);

/** Whether `a` and `b` name one existing file once every link on the way (the file's or a folder's) is
    followed. Two hard links to a file are two names, not one. */
bool isSameFilePath (const juce::File& a, const juce::File& b);

/** Whether `name` may be used as the file name of a user bank stored in a session: a plain file
    name with the given extension, nothing that can leave the banks folder or name something other
    than an ordinary file there. Refused: empty or longer than 128 characters, absolute paths,
    "." or "..", anything containing "..", '/', '\\' or ':' (drives, UNC and URL-like prefixes),
    control characters (C0, DEL, C1), Unicode format characters (bidirectional controls and the
    like), a leading or trailing space or dot, a leading '-', the Windows reserved device names
    (CON, PRN, AUX, NUL, COM1-9, LPT1-9, with or without an extension) and characters Windows does
    not allow in file names (<>"|?*). */
bool isSafeBankFileName (const juce::String& name, const juce::String& extension);

/** The file `name` names inside `banksFolder`, or juce::File() when the name is not safe
    (isSafeBankFileName) or the result is not a direct child of the folder, or is a symbolic link. */
juce::File resolveBankFile (const juce::File& banksFolder, const juce::String& name, const juce::String& extension);
} // namespace vs::presets
