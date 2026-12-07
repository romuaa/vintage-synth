// Test helper: make a file the user bank that is shown, from a copy of the bank shown.
//
// PresetManager::saveBankFile used to write the bank shown and make the file its user bank. Since the
// contract 6b.6 (R15) saveBankCopy only writes. Tests that need "a user bank with these 64 programs, the
// current sound untouched" use this: it saves the copy, reads it back and shows it with setBank.
#pragma once

#include "common/presets/PresetFiles.h"
#include "common/presets/PresetManager.h"
#include "../support/UserBank.h"

namespace vs::tsupport
{
/** Returns "" on success, else the message. The current sound, name and modified flag are not touched
    (setBank leaves a changed sound unlinked, R8). */
inline juce::String adoptAsUserBank (presets::PresetManager& pm, const juce::File& file, const juce::String& name = {})
{
    if (auto e = pm.saveBankCopy (file, name); e.isNotEmpty())
        return e;
    std::string data;
    if (auto e = presets::readPresetFile (file, pm.getSchema().instrument().fileCap(), true, data); e.isNotEmpty())
        return e;
    auto parsed = presets::parseBank (pm.getSchema(), data);
    if (! parsed.ok)
        return parsed.error;
    pm.setBank (std::move (parsed.value), file);
    return {};
}
} // namespace vs::tsupport
