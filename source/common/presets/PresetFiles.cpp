#include "common/presets/PresetFiles.h"

#include "common/presets/PresetModel.h"

#include <filesystem>
#include <system_error>

#if ! JUCE_WINDOWS
 #include <cerrno>
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace vs::presets
{
namespace
{
juce::String errorFor (const juce::File& f, const juce::String& what) { return what + " (" + f.getFileName() + ")"; }

std::filesystem::path pathOf (const juce::File& f)
{
#if JUCE_WINDOWS
    return std::filesystem::path (f.getFullPathName().toWideCharPointer());
#else
    return std::filesystem::path (f.getFullPathName().toRawUTF8());
#endif
}

juce::File fileOf (const std::filesystem::path& p)
{
#if JUCE_WINDOWS
    return juce::File (juce::String (p.c_str()));
#else
    return juce::File (juce::String::fromUTF8 (p.c_str()));
#endif
}

constexpr int kMaxLinkHops = 40; // a longer chain is taken for a loop

/** Whether the name `file`, under which nothing could be opened, is really free: no link that leads nowhere, and no
    placeholder (readPresetFileState). A folder that is there but cannot be listed may hide one: not free. */
bool nothingStandsFor (const juce::File& file)
{
    if (isLinkFile (file))
        return false;
    std::error_code ec;
    const auto folder = pathOf (file.getParentDirectory());
    const auto status = std::filesystem::status (folder, ec);
    if (status.type() == std::filesystem::file_type::not_found || (! ec && ! std::filesystem::is_directory (status)))
        return true; // no folder, so no file
    const auto name = pathOf (file).filename().native();
    std::filesystem::path::string_type prefix;
    prefix += static_cast<std::filesystem::path::value_type> ('.');
    prefix += name;
    prefix += static_cast<std::filesystem::path::value_type> ('.');
    std::filesystem::directory_iterator it (folder, ec);
    for (const std::filesystem::directory_iterator end; ! ec && it != end; it.increment (ec))
        if (it->path().filename().native().rfind (prefix, 0) == 0)
            return false;
    return ! ec;
}

juce::String readFile (const juce::File& file, size_t maxBytes, bool followSymlinks, std::string& out, bool& missing);
} // namespace

juce::String readPresetFile (const juce::File& file, size_t maxBytes, bool followSymlinks, std::string& out)
{
    bool missing = false;
    return readFile (file, maxBytes, followSymlinks, out, missing);
}

FileState readPresetFileState (const juce::File& file, size_t maxBytes, bool followSymlinks, std::string& out, juce::String& message)
{
    bool missing = false;
    message = readFile (file, maxBytes, followSymlinks, out, missing);
    if (message.isEmpty())
        return FileState::Ok;
    return missing && nothingStandsFor (file) ? FileState::Absent : FileState::Unreadable;
}

FileStamp stampOf (const juce::File& file)
{
    FileStamp s;
    s.known = true;
    s.link = isLinkFile (file);
    std::error_code ec;
    const auto path = pathOf (file);
    const auto status = std::filesystem::status (path, ec);
    if (! std::filesystem::is_regular_file (status))
        return s;
    const auto size = std::filesystem::file_size (path, ec);
    if (ec)
        return s;
    const auto time = std::filesystem::last_write_time (path, ec);
    if (ec)
        return s;
    s.exists = true;
    s.permissions = status.permissions();
    s.size = size;
    s.time = time;
    return s;
}

namespace
{
/** The bounded read. `missing`: the system says there is no such name (a dangling link that is followed included). */
juce::String readFile (const juce::File& file, size_t maxBytes, bool followSymlinks, std::string& out, bool& missing)
{
    out.clear();
    missing = false;
    if (file == juce::File())
        return "No file was given.";

#if JUCE_WINDOWS
    // Windows: no FIFOs on the file system, but devices ("\\.\..."), UNC paths to other machines
    // and reparse points exist. The status is checked first, then the file is read through a
    // stream that never reads more than maxBytes + 1 bytes.
    std::error_code ec;
    const std::filesystem::path path (file.getFullPathName().toWideCharPointer());
    const auto linkStatus = std::filesystem::symlink_status (path, ec);
    if (linkStatus.type() == std::filesystem::file_type::not_found)
    {
        missing = true;
        return errorFor (file, "The file does not exist");
    }
    if (ec || ! std::filesystem::exists (linkStatus))
        return errorFor (file, "The file could not be opened");
    if (! followSymlinks && std::filesystem::is_symlink (linkStatus))
        return errorFor (file, "The file is a link: not read");
    const auto status = std::filesystem::status (path, ec);
    if (ec || ! std::filesystem::is_regular_file (status))
        return errorFor (file, "Not an ordinary file: not read");
    const auto size = std::filesystem::file_size (path, ec);
    if (ec)
        return errorFor (file, "The file could not be read");
    if (size == 0)
        return errorFor (file, "The file is empty");
    if (size > maxBytes)
        return errorFor (file, "The file is too large to be a preset");
    juce::FileInputStream in (file);
    if (! in.openedOk())
        return errorFor (file, "The file could not be read");
    // The buffer starts a little above the file's size and grows (at most to maxBytes + 1), so a small
    // file costs a small buffer whatever the cap is, and a file that grows while it is read still
    // ends at maxBytes + 1 bytes read.
    out.resize (std::min<size_t> (maxBytes + 1, static_cast<size_t> (size) + 4096u));
    size_t total = 0;
    while (total < maxBytes + 1)
    {
        if (total == out.size())
            out.resize (std::min<size_t> (maxBytes + 1, out.size() * 2u));
        const auto chunk = static_cast<int> (std::min<size_t> (out.size() - total, 65536u));
        const int got = in.read (out.data() + total, chunk);
        if (got <= 0)
            break;
        total += static_cast<size_t> (got);
    }
#else
    int flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC; // O_NONBLOCK: opening a FIFO without a writer returns at once
    if (! followSymlinks)
        flags |= O_NOFOLLOW;
    const int fd = ::open (file.getFullPathName().toRawUTF8(), flags);
    if (fd < 0)
    {
        const int why = errno;
        missing = why == ENOENT || why == ENOTDIR;
        return errorFor (file, why == ENOENT ? "The file does not exist"
                                             : (why == ELOOP ? "The file is a link: not read" : "The file could not be opened"));
    }
    struct Closer
    {
        int fd;
        ~Closer() { ::close (fd); }
    } closer { fd };

    struct stat st {};
    if (::fstat (fd, &st) != 0)
        return errorFor (file, "The file could not be read");
    if (! S_ISREG (st.st_mode))
        return errorFor (file, "Not an ordinary file: not read");
    if (st.st_size <= 0)
        return errorFor (file, "The file is empty");
    if (static_cast<unsigned long long> (st.st_size) > static_cast<unsigned long long> (maxBytes))
        return errorFor (file, "The file is too large to be a preset");
    // A regular file: reads do not block on O_NONBLOCK, and none reads more than is left of maxBytes + 1.
    // The buffer starts a little above the file's size and grows (at most to maxBytes + 1), so a small
    // file costs a small buffer whatever the cap is, and a file that grows while it is read still
    // ends at maxBytes + 1 bytes read.
    out.resize (std::min<size_t> (maxBytes + 1, static_cast<size_t> (st.st_size) + 4096u));
    size_t total = 0;
    while (total < maxBytes + 1)
    {
        if (total == out.size())
            out.resize (std::min<size_t> (maxBytes + 1, out.size() * 2u));
        const auto r = ::read (fd, out.data() + total, std::min<size_t> (out.size() - total, 65536u));
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0)
        {
            out.clear();
            return errorFor (file, "The file could not be read");
        }
        if (r == 0)
            break;
        total += static_cast<size_t> (r);
    }
#endif
    if (total > maxBytes)
    {
        out.clear();
        return errorFor (file, "The file is too large to be a preset");
    }
    if (total == 0)
    {
        out.clear();
        return errorFor (file, "The file is empty");
    }
    out.resize (total);
    return {};
}
} // namespace

bool isLinkFile (const juce::File& file)
{
    // std::filesystem, not juce: on Windows juce calls every reparse point a link (cloud files too).
    std::error_code ec;
    return std::filesystem::is_symlink (std::filesystem::symlink_status (pathOf (file), ec));
}

bool isMarkedReadOnly (const juce::File& file)
{
    std::error_code ec;
    const auto status = std::filesystem::status (pathOf (file), ec);
    return ! ec && std::filesystem::exists (status) && status.permissions() != std::filesystem::perms::unknown
           && (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none;
}

bool isSpecialFile (const juce::File& file)
{
    std::error_code ec;
    const auto status = std::filesystem::status (pathOf (file), ec);
    return ! ec && std::filesystem::exists (status) && ! std::filesystem::is_regular_file (status) && ! std::filesystem::is_directory (status);
}

juce::String resolveSaveTarget (const juce::File& file, bool followSymlinks, juce::File& target)
{
    target = file;
    const bool isLink = isLinkFile (file);
    if (! followSymlinks)
        return isLink ? errorFor (file, "The file is a link: not saved") : juce::String();
    if (! isLink)
        return {};

    const auto lost = errorFor (file, "The link cannot be followed");
    const auto noFolder = errorFor (file, "The folder the link points to does not exist");
    std::error_code ec;
    auto path = pathOf (file);

    // Something is there: the system itself says what it opens through the link.
    if (const auto opened = std::filesystem::canonical (path, ec); ! ec)
    {
        target = fileOf (opened);
        return {};
    }
    if (ec == std::errc::too_many_symbolic_link_levels)
        return lost;

    // A dangling link: walked as the system walks it to create the file. `done` holds no link and no "..", so a
    // relative link text is applied to the link's real folder. The path starts again after every link.
    for (int hops = 0;;)
    {
#if JUCE_WINDOWS
        // Windows removes ".." (with the name before it) from a link's text before it looks at any name in it;
        // the other systems go to the parent of the folder they have reached by then.
        path = path.lexically_normal();
#endif
        auto done = path.root_path();
        const auto names = path.relative_path();
        bool restarted = false;
        for (auto name = names.begin(); name != names.end(); ++name)
        {
            if (*name == "." || *name == "..")
            {
                if (! std::filesystem::is_directory (done, ec))
                    return noFolder;
                if (*name == "..")
                    done = done.parent_path();
                continue;
            }
            const auto next = done / *name; // an empty last name (a slash at the end) stays: refused below
            // Not a junction of Windows: the system walks over one as over a folder.
            if (name->empty() || ! std::filesystem::is_symlink (std::filesystem::symlink_status (next, ec)))
            {
                done = next;
                continue;
            }
            const auto text = std::filesystem::read_symlink (next, ec);
            if (ec || ++hops > kMaxLinkHops)
                return lost;
#if JUCE_WINDOWS
            // '/' is no separator in the text of a relative link there: the system cannot open such a link.
            if (! text.is_absolute() && text.native().find (L'/') != std::wstring::npos)
                return lost;
#endif
            path = text.is_absolute() ? text : done / text;
            while (++name != names.end())
                path /= *name;
            restarted = true;
            break;
        }
        if (restarted)
            continue;
        if (! done.has_filename() || ! std::filesystem::is_directory (done.parent_path(), ec))
            return noFolder;
        target = fileOf (done);
        return {};
    }
}

juce::File fileInFolder (const juce::File& folder, const juce::String& name)
{
    auto path = folder.getFullPathName();
    if (! path.endsWith (juce::File::getSeparatorString()))
        path += juce::File::getSeparatorString();
    return juce::File (path + name); // a full path: a "~" inside it means nothing
}

bool isSameFilePath (const juce::File& a, const juce::File& b)
{
    // The canonical paths, not std::filesystem::equivalent: that is also true for two hard links.
    std::error_code first, second;
    const auto one = std::filesystem::canonical (pathOf (a), first);
    const auto two = std::filesystem::canonical (pathOf (b), second);
    return ! first && ! second && fileOf (one) == fileOf (two); // as juce compares names: case by the platform
}

bool isSafeBankFileName (const juce::String& name, const juce::String& extension)
{
    if (name.isEmpty() || name.length() > 128 || extension.isEmpty())
        return false;
    if (! name.endsWithIgnoreCase (extension) || name.length() <= extension.length())
        return false;
    if (name.contains ("..") || name.containsAnyOf ("/\\:<>\"|?*"))
        return false;
    for (auto c : name)
        if (isHiddenOrControlCharacter (c))
            return false;
    if (name.startsWithChar (' ') || name.endsWithChar (' ') || name.startsWithChar ('.') || name.endsWithChar ('.')
        || name.startsWithChar ('-'))
        return false;
    if (juce::File::isAbsolutePath (name))
        return false;
    // Windows device names, whatever follows the first dot ("NUL.vsbank" opens the null device).
    const auto stem = name.upToFirstOccurrenceOf (".", false, false).trimEnd().toUpperCase();
    static const char* const reserved[] = { "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" };
    for (const auto* r : reserved)
        if (stem == r)
            return false;
    if (stem.length() == 4 && (stem.startsWith ("COM") || stem.startsWith ("LPT")) && juce::CharacterFunctions::isDigit (stem[3]))
        return false;
    return true;
}

juce::File resolveBankFile (const juce::File& banksFolder, const juce::String& name, const juce::String& extension)
{
    if (banksFolder == juce::File() || ! isSafeBankFileName (name, extension))
        return {};
    const auto f = banksFolder.getChildFile (name);
    if (f.getParentDirectory() != banksFolder || f.getFileName() != name)
        return {};
    if (isLinkFile (f)) // not juce::File::isSymbolicLink: on Windows that is true for every reparse point (cloud files)
        return {};
    return f;
}
} // namespace vs::presets
