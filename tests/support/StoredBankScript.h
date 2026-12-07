// Test script for rule R2 of docs/architecture.md 6b.6, bit for bit: after createBankFile, storeInBankFile and
// storeInBank, the bank shown (slotValue of every parameter, slotMeta of every slot) is exactly what a new
// instance reads from the file that was written. The parameters that are not part of a program (master volume,
// the output limiter) are set away from their defaults first: the file holds their defaults, so a bank in
// memory made from the live values would differ there.
//
// A template over the rig so that both plugins run the same script. The rig must provide `proc` (a
// BiTimbralProcessor), `presets()` and `temp.dir` (a temporary folder), and be default-constructible.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include "FactoryBankScript.h" // editSomething
#include "UserBank.h"
#include "common/presets/PresetFormat.h"
#include "common/presets/PresetManager.h"

#include <cstring>

namespace vs::tsupport
{
/** Every parameter that is not part of a program set away from its default, and one program parameter changed. */
template <class RigT>
void setLeftOutParameters (RigT& rig)
{
    const auto& schema = rig.presets().getSchema();
    int changed = 0;
    for (int i = 0; i < schema.numParams(); ++i)
    {
        if (! schema.isExcluded (i))
            continue;
        auto* p = rig.proc.getState().getParameter (schema.spec (i).id);
        REQUIRE (p != nullptr);
        const float target = p->getDefaultValue() < 0.5f ? 0.9f : 0.1f;
        p->setValueNotifyingHost (target);
        ++changed;
    }
    REQUIRE (changed > 0);
}

/** The bank shown by `pm` equals the bank shown by `fromFile` in every slot: meta and every value, bit for bit. */
inline void checkBankShownEquals (presets::PresetManager& pm, presets::PresetManager& fromFile, const char* step)
{
    INFO ("after: " << step);
    REQUIRE (pm.bankSize() == fromFile.bankSize());
    CHECK (pm.bankName() == fromFile.bankName());
    int differing = 0;
    for (int s = 0; s < pm.bankSize(); ++s)
    {
        const auto a = pm.slotMeta (s), b = fromFile.slotMeta (s);
        if (a.name != b.name || a.category != b.category || a.author != b.author)
            FAIL_CHECK ("slot " << s << " meta differs: '" << a.name << "' shown, '" << b.name << "' in the file");
        for (int p = 0; p < pm.getSchema().numParams(); ++p)
        {
            const float v = pm.slotValue (s, p), w = fromFile.slotValue (s, p);
            if (std::memcmp (&v, &w, sizeof (float)) != 0 && ++differing <= 5)
                FAIL_CHECK ("slot " << s << ", " << pm.getSchema().spec (p).id << ": " << v << " shown, " << w << " in the file");
        }
    }
    CHECK (differing == 0);
}

template <class RigT>
void checkShownIsFile (RigT& rig, const juce::File& file, const char* step)
{
    RigT fresh;
    REQUIRE (fresh.presets().loadBankFile (file).isEmpty());
    checkBankShownEquals (rig.presets(), fresh.presets(), step);
}

template <class RigT>
void runStoredBankScript()
{
    {
        RigT rig;
        auto& pm = rig.presets();
        const auto file = rig.temp.dir.getChildFile ("Banks").getChildFile ("created" + pm.getSchema().instrument().bankExtension);
        REQUIRE (pm.selectProgram (5));
        setLeftOutParameters (rig);
        editSomething (rig);
        REQUIRE (pm.createBankFile (file, "Created", 7).isEmpty());
        checkShownIsFile (rig, file, "createBankFile");
    }
    {
        RigT rig;
        auto& pm = rig.presets();
        const auto file = rig.temp.dir.getChildFile ("Banks").getChildFile ("target" + pm.getSchema().instrument().bankExtension);
        REQUIRE (pm.saveBankCopy (file, "Target").isEmpty()); // a bank file that is not shown
        REQUIRE (pm.selectProgram (6));
        setLeftOutParameters (rig);
        editSomething (rig);
        REQUIRE (pm.storeInBankFile (file, 9, "Nine").isEmpty());
        checkShownIsFile (rig, file, "storeInBankFile");
    }
    {
        RigT rig;
        auto& pm = rig.presets();
        const auto file = rig.temp.dir.getChildFile ("Banks").getChildFile ("shown" + pm.getSchema().instrument().bankExtension);
        REQUIRE (adoptAsUserBank (pm, file, "Shown").isEmpty());
        REQUIRE (pm.selectProgram (3));
        setLeftOutParameters (rig);
        editSomething (rig);
        REQUIRE (pm.storeInBank (11, "Eleven").isEmpty());
        checkShownIsFile (rig, file, "storeInBank");
    }
}
} // namespace vs::tsupport
