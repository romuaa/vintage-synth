// Test helper for the saves onto symbolic links (docs/ui/save-design.md R37). Creating a link needs a
// privilege on Windows: makeLink then returns false and the test skips.
#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace vs::tsupport
{
inline std::filesystem::path fsPath (const juce::File& f)
{
#if JUCE_WINDOWS
    return std::filesystem::path (f.getFullPathName().toWideCharPointer());
#else
    return std::filesystem::path (f.getFullPathName().toRawUTF8());
#endif
}

/** `link` points to `target` (absolute, or relative to the link's folder, kept as given). The link's folder
    is created. `toFolder`: Windows tells links to folders from links to files. */
inline bool makeLink (const juce::File& link, const std::filesystem::path& target, bool toFolder = false)
{
    link.getParentDirectory().createDirectory();
    std::error_code ec;
    if (toFolder)
        std::filesystem::create_directory_symlink (target, fsPath (link), ec);
    else
        std::filesystem::create_symlink (target, fsPath (link), ec);
    return ! ec;
}

/** Whether `f` is a symbolic link. Throws (the test fails) when that cannot be told, also when there is
    nothing at `f`: an error must not read as "no link". */
inline bool isLink (const juce::File& f)
{
    std::error_code ec;
    const auto status = std::filesystem::symlink_status (fsPath (f), ec);
    if (ec || ! std::filesystem::exists (status))
        throw std::runtime_error ("isLink: nothing to ask at " + f.getFullPathName().toStdString());
    return std::filesystem::is_symlink (status);
}

/** The bytes the system itself finds when it opens `f` (plain file I/O: every link is followed by the system,
    by no code of ours), or "<nothing readable>" (nothing there, a folder, a loop, an empty file). */
inline std::string readAsTheSystemOpens (const juce::File& f)
{
    std::ifstream in (fsPath (f), std::ios::binary);
    std::string bytes;
    // get(), not a stream buffer iterator: GCC's library opens a folder and throws out of the iterator's read.
    for (char c = 0; in.get (c);)
        bytes.push_back (c);
    return bytes.empty() ? "<nothing readable>" : bytes;
}

/** The names in `folder` (also hidden ones, such as a temporary file left behind), sorted. A folder that
    cannot be listed gives an "<error: ...>" entry, so it is neither empty nor equal to any expected names. */
inline std::vector<std::string> entriesOf (const juce::File& folder)
{
    std::vector<std::string> names;
    std::error_code ec;
    for (std::filesystem::directory_iterator it (fsPath (folder), ec), end; ! ec && it != end; it.increment (ec))
    {
        // As UTF-8: string() throws on Windows for a name the system's code page cannot spell.
        const auto name = it->path().filename().u8string();
        names.emplace_back (reinterpret_cast<const char*> (name.data()), name.size());
    }
    std::sort (names.begin(), names.end());
    if (ec)
        names.push_back ("<error: " + ec.message() + ">");
    return names;
}
} // namespace vs::tsupport
