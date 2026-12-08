// Test helper: makes the next save into an existing bank file fail, on every system.
//
// A read-only FOLDER does not stop a write inside it on Windows (the attribute is ignored), so it cannot be the
// provocation. A read-only FILE does on all three: macOS and Linux refuse it before writing (PresetManager::writeFile,
// "The file is read-only") and Windows refuses to replace it (ReplaceFile, "The file could not be replaced"). The same
// provocation is used by the test "Saves: a read-only file is refused; file and state unchanged" in
// tests/preset_unit/PresetSaveSafetyTests.cpp, which is not excluded on Windows.
#pragma once

#include <juce_core/juce_core.h>

namespace vs::tsupport
{
/** Makes `file` read-only until the scope ends or `release()` is called (Windows deletes no read-only file, so the
    flag is always taken off again before the temporary folder goes). `stopsWrites()` is false where read-only does not
    stop a write (a user with root rights on macOS or Linux). */
class ReadOnlyFileScope
{
public:
    explicit ReadOnlyFileScope (const juce::File& f) : file (f), active (f.setReadOnly (true, false)) {}
    ~ReadOnlyFileScope() { release(); }
    ReadOnlyFileScope (const ReadOnlyFileScope&) = delete;
    ReadOnlyFileScope& operator= (const ReadOnlyFileScope&) = delete;

    bool stopsWrites() const { return active && ! file.hasWriteAccess(); }
    void release()
    {
        if (active)
            file.setReadOnly (false, false);
        active = false;
    }

private:
    juce::File file;
    bool active;
};
} // namespace vs::tsupport
