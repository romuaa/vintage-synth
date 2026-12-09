// R36 (docs/ui/save-design.md; bug B-5) for the chip synth, whose programs carry patch tables: when a session's user
// bank is read, a session that came back unchanged and linked to a slot is compared with the slot's stored program, its
// tables in canonical form. A reformatted table is the same table; a different one sets the changed mark; when a table
// did not check out, nothing is marked.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../unit/TableTestUtil.h"
#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"
#include "bside/presets/BSideTables.h"
#include "common/presets/PresetFiles.h"
#include "common/presets/PresetFormat.h"

#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace vs::presets;

namespace
{
constexpr int kR36Slot = 5;

struct R36TempDir
{
    juce::File dir;
    R36TempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_r36_test_" + juce::Uuid().toString())) {}
    ~R36TempDir() { dir.deleteRecursively(); }
};

struct R36Rig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    R36TempDir temp;

    R36Rig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
        REQUIRE (presets().getLocations().banks().createDirectory());
    }
    PresetManager& presets() { return proc.getPresets(); }
    const Schema& schema() { return proc.getPresets().getSchema(); }
    juce::File bankFile() { return presets().getLocations().banks().getChildFile ("R36.bsbank"); }

    juce::MemoryBlock session()
    {
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        return mb;
    }

    void writeBank (const Bank& b)
    {
        const auto text = toJson (schema(), b);
        REQUIRE (bankFile().replaceWithData (text.data(), text.size()));
    }

    /** Another sound first, then the session restored on a host thread (its bank pending), then the poll. */
    void reopen (const juce::MemoryBlock& s)
    {
        presets().showFactoryBankFirstProgram();
        std::thread host ([this, &s] { proc.setStateInformation (s.getData(), static_cast<int> (s.getSize())); });
        host.join();
        REQUIRE (presets().bankStatus() == BankStatus::Pending);
        presets().pollRequests();
        REQUIRE (presets().bankStatus() == BankStatus::User);
    }
};

std::vector<std::string> r36Lines (const std::string& text)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == '\n')
        {
            out.emplace_back (text, start, i - start);
            start = i + 1;
        }
    if (start < text.size())
        out.emplace_back (text, start, text.size() - start);
    return out;
}

/** A bank of Init programs whose slot kR36Slot is "Five" with a table in each part. */
Bank r36Bank (const Schema& schema)
{
    auto b = makeInitBank (schema);
    auto& p = b.programs[static_cast<size_t> (kR36Slot)];
    p.meta.name = "Five";
    p.data = { r36Lines (bst::kSnare), r36Lines (bst::kArpeggio) };
    return b;
}
} // namespace

// "reformatted" fails with a comparison of the verbatim lines (no canonical form); "different" fails without the fix
// (B-5: the bank's arrival never compared anything); "does not check out" fails with a comparison that goes on to the
// parameters or tables when the restored table was rejected (the slot's parameter and table both differ there).
TEST_CASE ("R36: tables compare in canonical form, and a table that does not check out marks nothing (B-Side)", "[presets][save-rules][r36]")
{
    R36Rig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    REQUIRE (schema.numTones() == 2);
    auto bank = r36Bank (schema);
    rig.writeBank (bank);
    REQUIRE (pm.loadBankFile (rig.bankFile()).isEmpty());
    REQUIRE (pm.selectProgram (kR36Slot));
    REQUIRE_FALSE (pm.isModified());
    auto session = rig.session();
    auto& slot = bank.programs[static_cast<size_t> (kR36Slot)];
    bool expectMark = false, tableRejected = false;

    SECTION ("reformatted to the same canonical form: no mark")
    {
        for (auto& table : slot.data)
        {
            auto canonical = bs::canonicalTableLines (table);
            REQUIRE_FALSE (canonical.empty());
            REQUIRE (canonical != table); // the stored text really changes
            table = std::move (canonical);
        }
    }
    SECTION ("a different table: the mark")
    {
        slot.data[1] = r36Lines (bst::kFilterBass);
        expectMark = true;
    }
    SECTION ("the session's table does not check out: no mark, although the slot differs")
    {
        const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
        REQUIRE (xml != nullptr);
        auto tree = juce::ValueTree::fromXml (*xml);
        auto tables = tree.getChildWithName (kTablesInfoType);
        REQUIRE (tables.isValid());
        tables.setProperty (juce::Identifier (schema.toneKey (0)), "not a table\n", nullptr);
        tableRejected = true;
        session.reset();
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), session);
        slot.data[1] = r36Lines (bst::kFilterBass);
        int stored = -1;
        for (int i = 0; i < schema.numParams() && stored < 0; ++i)
            if (! schema.isExcluded (i) && schema.spec (i).hi - schema.spec (i).lo >= 2.0f)
                stored = i;
        REQUIRE (stored >= 0);
        auto& v = slot.values[static_cast<size_t> (stored)];
        v = v + 1.0f <= schema.spec (stored).hi ? v + 1.0f : v - 1.0f;
    }
    rig.writeBank (bank);
    rig.reopen (session);
    CHECK (pm.tableError (0).isNotEmpty() == tableRejected);
    CHECK (pm.isModified() == expectMark);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == kR36Slot);
    CHECK (pm.currentName() == "Five");
}

// As the Vintage case: s5 fails with a comparison that marks an untouched 0.10.0 song (its tables included), s6 if the
// bank's arrival clears a saved mark.
TEST_CASE ("R36: the 0.10.0 user-bank sessions keep their marks once the bank is read (B-Side)", "[presets][save-rules][r36]")
{
    const auto dir = juce::File (BS_FIXTURE_DIR).getChildFile ("release-0.10.0").getChildFile ("bside");
    const auto [file, modified] = GENERATE (table<const char*, bool> ({ { "session_s5_user_bank.state", false }, { "session_s6_user_bank_edited.state", true } }));
    INFO (file);
    R36Rig rig;
    auto& pm = rig.presets();
    REQUIRE (dir.getChildFile ("user_bank.bsbank").copyFileTo (pm.getLocations().banks().getChildFile ("user_bank.bsbank")));
    juce::MemoryBlock blob;
    REQUIRE (dir.getChildFile (file).loadFileAsData (blob));
    rig.proc.setStateInformation (blob.getData(), static_cast<int> (blob.getSize()));
    REQUIRE (pm.bankStatus() == BankStatus::Pending);
    pm.pollRequests();
    REQUIRE (pm.bankStatus() == BankStatus::User);
    CHECK (pm.isModified() == modified);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == 10);
}
