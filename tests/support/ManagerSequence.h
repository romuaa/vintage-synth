// Test script for the preset manager's rules of docs/architecture.md 6b.6 under any order of actions: a
// sequence of manager, host and session actions drawn from a fixed seed, with the invariants checked after
// every step.
//   R1        the factory bank (also while a session's bank is pending or missing) shows the built-in bank,
//             metadata and every value.
//   R2        a user bank shows exactly what its file reads back as: its name, and every slot's metadata and
//             every parameter, bit for bit.
//   R10       unlinked and unchanged: the sound is the program file's or the session's it came from.
//             linked and unchanged: the sound and name are the slot's (not right after a session restore,
//             see below).
//   Host      unlinked: the host's current program is 0.
//
// A template over the rig so that both plugins run the same script. The rig must provide `proc` (a
// BiTimbralProcessor), `presets()` and `temp.dir` (a temporary folder), and be default-constructible.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include "common/presets/PresetFiles.h"
#include "common/presets/PresetFormat.h"
#include "common/presets/PresetManager.h"

#include <cmath>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <thread>

namespace vs::tsupport
{
namespace sequence
{
inline bool sameBits (float a, float b) { return std::memcmp (&a, &b, sizeof (float)) == 0; }

template <class RigT>
std::vector<float> soundOf (RigT& rig)
{
    const auto& schema = rig.presets().getSchema();
    std::vector<float> v;
    for (int i = 0; i < schema.numParams(); ++i)
        v.push_back (rig.proc.getState().getRawParameterValue (schema.spec (i).id)->load());
    return v;
}

/** The parameters of a program equal, to the precision of the host's normalised round trip. */
inline bool sameSound (const presets::Schema& schema, const std::vector<float>& a, const std::vector<float>& b)
{
    for (int i = 0; i < schema.numParams(); ++i)
    {
        if (schema.isExcluded (i))
            continue;
        const auto& s = schema.spec (i);
        if (std::abs (a[static_cast<size_t> (i)] - b[static_cast<size_t> (i)]) > 2.0e-6f * (s.hi - s.lo))
            return false;
    }
    return true;
}

inline bool readBank (const presets::Schema& schema, const juce::File& f, presets::Bank& out)
{
    std::string data;
    if (presets::readPresetFile (f, schema.instrument().fileCap(), true, data).isNotEmpty())
        return false;
    auto parsed = presets::parseBank (schema, data);
    if (! parsed.ok)
        return false;
    out = std::move (parsed.value);
    out.programs.resize (static_cast<size_t> (schema.bankSize()), presets::makeInitProgram (schema));
    return true;
}

/** "" if the bank shown equals `expected` in every slot (meta and every value, bit for bit), else the first difference. */
inline juce::String bankShownDiffers (presets::PresetManager& pm, const presets::Bank& expected)
{
    for (int s = 0; s < pm.bankSize(); ++s)
    {
        const auto& e = expected.programs[static_cast<size_t> (s)];
        const auto m = pm.slotMeta (s);
        if (m.name != e.meta.name || m.category != e.meta.category || m.author != e.meta.author || pm.programName (s) != e.meta.name)
            return "slot " + juce::String (s) + " meta: shows '" + m.name + "', holds '" + e.meta.name + "'";
        for (int p = 0; p < pm.getSchema().numParams(); ++p)
            if (! sameBits (pm.slotValue (s, p), e.values[static_cast<size_t> (p)]))
                return "slot " + juce::String (s) + " value " + pm.getSchema().spec (p).id + " shows " + juce::String (pm.slotValue (s, p), 9) + ", holds "
                       + juce::String (e.values[static_cast<size_t> (p)], 9);
    }
    return {};
}
} // namespace sequence

/** Runs `steps` actions drawn from `seed` and checks the invariants after each. Every broken invariant is
    reported with the seed, the step and the action (the first occurrence of each kind). */
template <class RigT>
void runManagerSequence (unsigned seed, int steps, const presets::Bank& factory)
{
    using namespace sequence;
    using presets::BankStatus;
    RigT rig;
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    const auto& inst = schema.instrument();
    const auto dir = rig.temp.dir;
    std::mt19937 rng (seed);
    const auto pick = [&] (int n) { return static_cast<int> (rng() % static_cast<unsigned> (n)); };

    std::vector<juce::File> banks, programs;
    for (int i = 0; i < 3; ++i)
    {
        banks.push_back (dir.getChildFile ("Banks").getChildFile ("b" + juce::String (i) + inst.bankExtension));
        programs.push_back (dir.getChildFile ("Programs").getChildFile ("p" + juce::String (i) + inst.programExtension));
    }
    const auto toneFile = dir.getChildFile ("Tones").getChildFile ("t" + inst.toneExtension);
    juce::File shown;                     // the user bank file shown (none: factory, pending or missing)
    std::vector<float> unlinkedReference; // the sound an unlinked, unchanged program must have
    struct Session
    {
        juce::MemoryBlock state;
        juce::File bank;
    };
    std::vector<Session> sessions;
    bool sinceRestore = false; // the link and the flag still come from a restored session
    std::uint32_t restoredEpoch = 0;

    std::map<std::string, int> broken;
    std::map<std::string, std::string> first;
    const auto violate = [&] (const std::string& kind, const juce::String& where)
    {
        if (broken[kind]++ == 0)
            first[kind] = where.toStdString();
    };
    const auto edit = [&]
    {
        for (int tries = 0; tries < 100; ++tries)
        {
            const int i = pick (schema.numParams());
            const auto& s = schema.spec (i);
            if (! (s.hi > s.lo))
                continue; // a parameter that is not part of a program (master volume, the limiter) too
            rig.proc.getState().getParameter (s.id)->setValueNotifyingHost (static_cast<float> (rng() % 1000u) / 999.0f);
            return;
        }
    };

    for (int step = 0; step < steps; ++step)
    {
        juce::String what;
        bool definesUnlinked = false;
        switch (pick (25))
        {
            case 0: case 1: what = "select"; pm.selectProgram (pick (64)); break;
            case 2: case 3: what = "edit"; edit(); break;
            case 4: what = "init"; pm.initialise(); break;
            case 5:
                what = "saveProgramFile";
                definesUnlinked = pm.saveProgramFile (programs[static_cast<size_t> (pick (3))], "P" + juce::String (pick (100))).isEmpty();
                break;
            case 6:
            {
                what = "loadProgramFile";
                const auto f = programs[static_cast<size_t> (pick (3))];
                definesUnlinked = f.existsAsFile() && pm.loadProgramFile (f).isEmpty();
                break;
            }
            case 7: what = "saveToneFile"; pm.saveToneFile (toneFile, pick (2)); break;
            case 8: what = "loadToneFile"; if (toneFile.existsAsFile()) pm.loadToneFile (toneFile, pick (2)); break;
            case 9: what = "toneFromSlot"; pm.applyToneFromSlot (pick (64), pick (2), pick (2)); break;
            case 10: what = "saveBankCopy"; pm.saveBankCopy (banks[static_cast<size_t> (pick (3))], "Copy"); break;
            case 11:
            {
                what = "createBankFile";
                const auto f = banks[static_cast<size_t> (pick (3))];
                if (pm.createBankFile (f, "New", pick (64), pick (2) == 0 ? juce::String() : juce::String ("C")).isEmpty())
                    shown = f;
                break;
            }
            case 12:
            {
                what = "storeInBankFile";
                const auto f = banks[static_cast<size_t> (pick (3))];
                if (pm.storeInBankFile (f, pick (64), pick (2) == 0 ? juce::String() : juce::String ("S")).isEmpty())
                    shown = f;
                break;
            }
            case 13: what = "storeInBank"; pm.storeInBank (pick (2) == 0 ? pm.currentIndex() : pick (64)); break;
            case 14:
                what = "hostRename";
                rig.proc.changeProgramName (pick (2) == 0 ? rig.proc.getCurrentProgram() : pick (64), "H" + juce::String (pick (100)));
                break;
            case 15:
                what = "factoryBankChosen";
                if (pm.bankStatus() != BankStatus::Factory)
                {
                    const bool keep = pm.isModified();
                    pm.setBank ({}, juce::File());
                    if (! keep)
                        pm.selectProgram (0);
                    shown = juce::File();
                }
                break;
            case 16:
            {
                what = "loadBankFile";
                const auto f = banks[static_cast<size_t> (pick (3))];
                if (f.existsAsFile() && pm.loadBankFile (f).isEmpty())
                    shown = f;
                break;
            }
            case 17:
            {
                what = "saveSession";
                Session s;
                rig.proc.getStateInformation (s.state);
                s.bank = pm.bankStatus() == BankStatus::User ? shown : juce::File();
                sessions.push_back (std::move (s));
                break;
            }
            case 18:
                what = "restoreSession";
                if (! sessions.empty())
                {
                    const auto& s = sessions[static_cast<size_t> (pick (static_cast<int> (sessions.size())))];
                    rig.proc.setStateInformation (s.state.getData(), static_cast<int> (s.state.getSize()));
                    pm.pollRequests();
                    shown = pm.bankStatus() == BankStatus::User ? s.bank : juce::File();
                    definesUnlinked = true;
                }
                break;
            case 19:
            {
                what = "hostProgramFromAnotherThread";
                const int i = pick (64);
                std::thread host ([&rig, i] { rig.proc.setCurrentProgram (i); });
                host.join();
                pm.pollRequests();
                break;
            }
            case 20: what = "next"; pm.selectNext(); break;
            case 21: what = "previous"; pm.selectPrevious(); break;
            case 22:
            {
                what = "storeInUser";
                int slot = pick (2) == 0 ? -1 : pick (64);
                if (pm.storeInUser (slot, "U" + juce::String (pick (100))).isEmpty())
                    shown = pm.userBankFile();
                break;
            }
            case 23:
                what = "showUser";
                if (pm.showUser().isEmpty())
                    shown = pm.userBankFile();
                break;
            default: what = "refreshUserBank"; pm.refreshUserBank(); break; // nobody else writes: nothing changes
        }
        if (definesUnlinked)
            unlinkedReference = soundOf (rig);
        // Until the program is replaced, stored or edited: an action that did nothing (a file that is not there, an
        // edit of a parameter that is in no program) leaves the restored name and link as they are.
        if (what == "restoreSession")
        {
            sinceRestore = true;
            restoredEpoch = pm.programEpoch();
        }
        else if (pm.programEpoch() != restoredEpoch || pm.isModified() || what.startsWith ("storeIn") || what == "createBankFile")
            sinceRestore = false;

        const auto where = "seed " + juce::String (seed) + ", step " + juce::String (step) + " (" + what + ")";
        if (pm.bankStatus() == BankStatus::User)
        {
            presets::Bank onDisk;
            if (shown == pm.userBankFile() && ! shown.exists()) // User without a file: 64 empty slots (R38)
            {
                onDisk = presets::makeInitBank (schema);
                onDisk.name = "User";
                if (auto d = bankShownDiffers (pm, onDisk); d.isNotEmpty())
                    violate ("R38: User without a file is empty", where + ": " + d);
            }
            else if (! readBank (schema, shown, onDisk))
                violate ("R2: the user bank's file reads back", where);
            else if (auto d = bankShownDiffers (pm, onDisk); d.isNotEmpty())
                violate ("R2: a user bank shows what its file holds", where + ": " + d);
            else if (pm.bankName() != onDisk.name)
                violate ("R2: a user bank shows what its file holds", where + ": bank name '" + pm.bankName() + "', in the file '" + onDisk.name + "'");
        }
        else if (auto d = bankShownDiffers (pm, factory); d.isNotEmpty())
            violate ("R1: the factory bank shows the built-in programs", where + ": " + d);

        const auto sound = soundOf (rig);
        if (pm.isDetached())
        {
            if (rig.proc.getCurrentProgram() != 0)
                violate ("Host: an unlinked program is program 0", where);
            if (! pm.isModified() && ! unlinkedReference.empty() && ! sameSound (schema, sound, unlinkedReference))
                violate ("R10: unlinked and unchanged is the file's or the session's sound", where);
        }
        else if (! pm.isModified() && ! sinceRestore)
        {
            // Not right after a session restore: a session linked to a slot of a user bank whose slot was
            // rewritten since the song was saved plays the session's sound under that slot. That is a known
            // defect, tracked in TODO.md as item B-5.
            std::vector<float> slot;
            const int s = pm.currentIndex();
            for (int p = 0; p < schema.numParams(); ++p)
                slot.push_back (pm.slotValue (s, p));
            if (! sameSound (schema, sound, slot))
                violate ("R10: linked and unchanged is the slot's sound", where + ", slot " + juce::String (s));
            else if (pm.currentName() != pm.programName (s))
                violate ("R10: linked and unchanged has the slot's name", where + ": '" + pm.currentName() + "', slot '" + pm.programName (s) + "'");
        }
    }
    for (const auto& [kind, n] : broken)
        FAIL_CHECK (kind << ": broken " << n << " times; first at " << first[kind]);
    CHECK (broken.empty());
}
} // namespace vs::tsupport
