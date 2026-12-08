// Test script for rule R1 of docs/architecture.md 6b.6: "The factory bank never changes". It runs every
// user, host and session action there is against the factory bank and, after EACH step, compares all 64
// slots (slotMeta, programName, slotValue of every parameter) with the built-in factory bank.
//
// A template over the rig so that both plugins run the same script. The rig must provide `proc` (a
// BiTimbralProcessor: state, program names, state blob), `presets()` and `temp.dir` (a temporary folder).
#pragma once

#include <catch2/catch_test_macros.hpp>

#include "common/presets/PresetFormat.h"
#include "common/presets/PresetManager.h"

#include <cstring>

namespace vs::tsupport
{
/** Changes one non-excluded parameter through the host API, as an edit would. */
template <class RigT>
void editSomething (RigT& rig)
{
    auto& pm = rig.presets();
    const auto& schema = pm.getSchema();
    for (int i = 0; i < schema.numParams(); ++i)
    {
        const auto& s = schema.spec (i);
        if (schema.isExcluded (i) || ! (s.hi > s.lo))
            continue;
        auto* p = rig.proc.getState().getParameter (s.id);
        REQUIRE (p != nullptr);
        const float now = rig.proc.getState().getRawParameterValue (s.id)->load();
        const float mid = 0.5f * (s.lo + s.hi);
        const float target = (now < mid || now > mid) ? mid : s.hi;
        p->setValueNotifyingHost (p->convertTo0to1 (target));
        return;
    }
    FAIL ("no editable parameter");
}

/** All 64 slots of the bank shown equal the built-in factory bank. */
inline void checkFactoryUnchanged (presets::PresetManager& pm, const presets::Bank& factory, const char* step)
{
    INFO ("after step: " << step);
    REQUIRE (pm.isFactoryBank());
    REQUIRE (pm.bankSize() == static_cast<int> (factory.programs.size()));
    for (int s = 0; s < pm.bankSize(); ++s)
    {
        const auto& f = factory.programs[static_cast<size_t> (s)];
        INFO ("slot " << s);
        const auto m = pm.slotMeta (s);
        CHECK (m.name == f.meta.name);
        CHECK (m.category == f.meta.category);
        CHECK (m.author == f.meta.author);
        CHECK (pm.programName (s) == f.meta.name);
        for (int p = 0; p < pm.getSchema().numParams(); ++p)
        {
            const float v = pm.slotValue (s, p), e = f.values[static_cast<size_t> (p)];
            if (std::memcmp (&v, &e, sizeof (float)) != 0)
            {
                FAIL_CHECK ("slotValue differs at slot " << s << ", parameter " << pm.getSchema().spec (p).id);
                break;
            }
        }
    }
}

template <class RigT>
void runFactoryBankScript (RigT& rig, const presets::Bank& factory)
{
    auto& pm = rig.presets();
    const auto& inst = pm.getSchema().instrument();
    const auto dir = rig.temp.dir;
    const auto check = [&] (const char* step) { checkFactoryUnchanged (pm, factory, step); };
    const auto showFactoryAgain = [&] { pm.setBank ({}, juce::File()); };

    check ("start");
    editSomething (rig);
    check ("edit");
    pm.initialise();
    check ("Init");
    REQUIRE (pm.selectProgram (5));
    editSomething (rig);
    check ("select, edit");

    const auto programFile = dir.getChildFile ("Programs").getChildFile ("p" + inst.programExtension);
    REQUIRE (pm.saveProgramFile (programFile, "My Lead").isEmpty());
    check ("save program file");
    editSomething (rig);
    REQUIRE (pm.loadProgramFile (programFile).isEmpty());
    check ("load program file");

    const auto toneFile = dir.getChildFile ("Tones").getChildFile ("t" + inst.toneExtension);
    REQUIRE (pm.saveToneFile (toneFile, 0, "A Tone").isEmpty());
    check ("save tone file");
    REQUIRE (pm.loadToneFile (toneFile, 1).isEmpty());
    check ("load tone file");
    REQUIRE (pm.applyToneFromSlot (9, 0, 1).isEmpty());
    check ("tone from a slot");

    const auto copyFile = dir.getChildFile ("Banks").getChildFile ("copy" + inst.bankExtension);
    REQUIRE (pm.saveBankCopy (copyFile, "Copy").isEmpty());
    check ("save bank copy");

    CHECK (pm.storeInBank (5).isNotEmpty());
    check ("store refused");
    CHECK (pm.storeInBank (5, "Named").isNotEmpty());
    check ("store with a name refused");

    rig.proc.changeProgramName (5, "Host Name");
    rig.proc.changeProgramName (pm.currentIndex(), "Host Name 2");
    rig.proc.changeProgramName (0, "Host Name 3");
    check ("host rename");
    CHECK (pm.renameProgram (5, "Direct").isNotEmpty());
    check ("rename refused");

    // Another bank shown, then the factory bank again with a changed sound kept (the bank chooser).
    REQUIRE (pm.loadBankFile (copyFile).isEmpty());
    REQUIRE (pm.selectProgram (4));
    editSomething (rig);
    showFactoryAgain();
    check ("bank chooser, factory, changed sound kept");

    // Files of the user's own that are made from the factory program: shown, then the factory bank again.
    REQUIRE (pm.createBankFile (dir.getChildFile ("Banks").getChildFile ("new" + inst.bankExtension), "New", 3).isEmpty());
    REQUIRE (pm.storeInBankFile (dir.getChildFile ("Banks").getChildFile ("new" + inst.bankExtension), 6, "Six").isEmpty());
    showFactoryAgain();
    check ("new bank file, store into a bank file, factory shown again");

    // The session: saved in the factory bank with a changed sound and with an unlinked program, restored in
    // the same instance and in a new one.
    editSomething (rig);
    juce::MemoryBlock state;
    rig.proc.getStateInformation (state);
    rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    pm.pollRequests();
    check ("session saved and restored (same instance)");
    {
        RigT second;
        second.presets().setLocations ({ second.temp.dir });
        second.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        second.presets().pollRequests();
        checkFactoryUnchanged (second.presets(), factory, "session restored (new instance)");
    }
}
} // namespace vs::tsupport
