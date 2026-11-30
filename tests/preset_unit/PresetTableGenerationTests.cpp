// The preset manager's table reads for an editor (docs/architecture.md 9.9.1, E1a): tableGeneration
// (bumped by every replacement of a part's table), currentTable (part, generation) (the lines and their
// generation read together) and slotHasTable (whether a stored program of the shown bank has a table).
// Generic layer, as PresetTableManagerTests.cpp: a manager with tables over the Vintage processor's
// parameters, with the stand-in validator of PresetTestHelpers.h and a sink that prepares nothing real.
#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"

#include <atomic>
#include <thread>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
struct LinesTable final : PreparedTable
{
    std::vector<std::string> lines;
};

struct PlainSink final : TableSink
{
    LinesTable none;
    std::unique_ptr<PreparedTable> prepareTable (int, const std::vector<std::string>& lines) override
    {
        auto t = std::make_unique<LinesTable>();
        t->lines = lines;
        return t;
    }
    void publishTable (int, PreparedTable&) noexcept override {}
    PreparedTable& emptyTable (int) noexcept override { return none; }
};

struct GenRig
{
    PresetRig rig;
    Schema schema;
    std::unique_ptr<PresetManager> pm;

    GenRig()
    {
        schema = Schema::fromProcessor (rig.proc, { "lower.", "upper." },
                                        { "master.volume", "master.limiter", "master.limiter.ceiling" }, tableTestInstrument());
        REQUIRE (schema.isValid());
        pm = std::make_unique<PresetManager> (rig.proc.getState(), schema, makeInitBank (schema), rig.presets().getGate(),
                                              Locations { rig.temp.dir }, std::make_unique<PlainSink>());
    }

    Program program (std::vector<std::string> lower, std::vector<std::string> upper)
    {
        auto p = makeInitProgram (schema);
        p.meta.name = "Gen";
        p.data = { std::move (lower), std::move (upper) };
        return p;
    }

    void restore (const juce::String& lower, const juce::String& upper)
    {
        juce::ValueTree info (kTablesInfoType);
        info.setProperty ("lower", lower, nullptr);
        info.setProperty ("upper", upper, nullptr);
        auto prepared = pm->prepareTablesInfo (info);
        pm->withParametersHeld ([&] { pm->restoreTables (std::move (prepared)); });
    }
};
} // namespace

TEST_CASE ("Table generation: every replacement of a part's table bumps that part's generation only", "[presets][tables][generation]")
{
    GenRig t;
    CHECK (t.pm->tableGeneration (0) == 0u);
    CHECK (t.pm->tableGeneration (1) == 0u);
    CHECK (t.pm->tableGeneration (-1) == 0u);
    CHECK (t.pm->tableGeneration (2) == 0u);

    // A program replaces both tables.
    t.pm->applyProgram (t.program ({ "ok a" }, {}), 0, false);
    auto g0 = t.pm->tableGeneration (0), g1 = t.pm->tableGeneration (1);
    CHECK (g0 > 0u);
    CHECK (g1 > 0u);

    // The same program again: the same lines, still a replacement (the editor adopts the new generation).
    t.pm->applyProgram (t.program ({ "ok a" }, {}), 0, false);
    CHECK (t.pm->tableGeneration (0) != g0);
    CHECK (t.pm->tableGeneration (1) != g1);
    g0 = t.pm->tableGeneration (0);
    g1 = t.pm->tableGeneration (1);

    // A tone replaces only its part's table.
    Tone tone;
    tone.meta.name = "T";
    tone.values = toneOf (t.schema, makeInitProgram (t.schema), 0).values;
    tone.data = { "ok tone" };
    t.pm->applyTone (tone, 1);
    CHECK (t.pm->tableGeneration (0) == g0);
    CHECK (t.pm->tableGeneration (1) != g1);
    g1 = t.pm->tableGeneration (1);

    // setTable: a success bumps; a refused table changes nothing.
    CHECK (t.pm->setTable (0, { "ok b" }).isEmpty());
    CHECK (t.pm->tableGeneration (0) != g0);
    CHECK (t.pm->tableGeneration (1) == g1);
    g0 = t.pm->tableGeneration (0);
    CHECK (t.pm->setTable (0, { "nope" }).isNotEmpty());
    CHECK (t.pm->tableGeneration (0) == g0);
    CHECK (t.pm->currentTable (0) == std::vector<std::string> { "ok b" });

    // Init replaces both.
    t.pm->initialise();
    CHECK (t.pm->tableGeneration (0) != g0);
    CHECK (t.pm->tableGeneration (1) != g1);
    g0 = t.pm->tableGeneration (0);
    g1 = t.pm->tableGeneration (1);

    // A session restore replaces both, also with a table that cannot be read (no table plus an error).
    t.restore ("ok restored", "not ok");
    CHECK (t.pm->tableGeneration (0) != g0);
    CHECK (t.pm->tableGeneration (1) != g1);
    CHECK (t.pm->currentTable (0) == std::vector<std::string> { "ok restored" });
    CHECK (t.pm->currentTable (1).empty());
    CHECK (t.pm->tableError (1).isNotEmpty());
}

TEST_CASE ("Table generation: currentTable (part, generation) gives the lines with their own generation", "[presets][tables][generation]")
{
    GenRig t;
    std::uint32_t gen = 99;
    CHECK (t.pm->currentTable (0, gen).empty());
    CHECK (gen == 0u);

    CHECK (t.pm->setTable (1, { "ok one", "ok two  " }).isEmpty());
    const auto lines = t.pm->currentTable (1, gen);
    CHECK (lines == std::vector<std::string> { "ok one", "ok two  " }); // verbatim, as currentTable (part)
    CHECK (lines == t.pm->currentTable (1));
    CHECK (gen == t.pm->tableGeneration (1));

    gen = 99;
    CHECK (t.pm->currentTable (5, gen).empty());
    CHECK (gen == 0u);
    gen = 99;
    CHECK (t.pm->currentTable (-1, gen).empty());
    CHECK (gen == 0u);
}

TEST_CASE ("Table generation: lines and generation stay paired while another thread replaces the table", "[presets][tables][generation]")
{
    // A host may restore state on its own thread while the editor reads. Each restore writes a table whose one
    // line names the restore's number; the generation goes up by one per restore, so a pair read together
    // must satisfy line == "ok <generation - base>".
    GenRig t;
    const auto base = t.pm->tableGeneration (0);
    constexpr int kRestores = 300;
    std::atomic<bool> done { false };
    std::thread writer ([&] {
        for (int k = 1; k <= kRestores; ++k)
            t.restore ("ok " + juce::String (k), {});
        done.store (true);
    });
    int mismatches = 0, reads = 0;
    while (! done.load() || reads == 0)
    {
        std::uint32_t gen = 0;
        const auto lines = t.pm->currentTable (0, gen);
        ++reads;
        const auto expected = gen == base ? std::vector<std::string>() : std::vector<std::string> { "ok " + std::to_string (gen - base) };
        if (lines != expected)
            ++mismatches;
    }
    writer.join();
    CHECK (mismatches == 0);
    CHECK (t.pm->tableGeneration (0) == base + static_cast<std::uint32_t> (kRestores));
}

TEST_CASE ("Table generation: slotHasTable tells which stored programs of the shown bank have a table", "[presets][tables][generation]")
{
    GenRig t;
    for (int slot = 0; slot < t.schema.bankSize(); ++slot)
        for (int tone = 0; tone < 2; ++tone)
            CHECK_FALSE (t.pm->slotHasTable (slot, tone)); // the init bank has none

    auto bank = makeInitBank (t.schema);
    bank.name = "With tables";
    bank.programs[3].data = { { "ok lower" }, {} };
    bank.programs[5].data = { {}, { "ok upper" } };
    bank.programs[6].data = { { "ok only lower" } }; // a program without an upper entry
    t.pm->setBank (bank, t.rig.temp.dir.getChildFile ("Banks").getChildFile ("with-tables.json"));
    CHECK (t.pm->slotHasTable (3, 0));
    CHECK_FALSE (t.pm->slotHasTable (3, 1));
    CHECK_FALSE (t.pm->slotHasTable (5, 0));
    CHECK (t.pm->slotHasTable (5, 1));
    CHECK (t.pm->slotHasTable (6, 0));
    CHECK_FALSE (t.pm->slotHasTable (6, 1));
    CHECK_FALSE (t.pm->slotHasTable (4, 0));

    // The stored program, not the sound playing now: a table set on the current sound does not change the answer.
    t.pm->selectProgram (4);
    CHECK (t.pm->setTable (0, { "ok edited" }).isEmpty());
    CHECK_FALSE (t.pm->slotHasTable (4, 0));

    // Out of range.
    CHECK_FALSE (t.pm->slotHasTable (-1, 0));
    CHECK_FALSE (t.pm->slotHasTable (t.schema.bankSize(), 0));
    CHECK_FALSE (t.pm->slotHasTable (3, -1));
    CHECK_FALSE (t.pm->slotHasTable (3, 2));
}

TEST_CASE ("Table generation: an instrument without tables answers 0 and false", "[presets][tables][generation]")
{
    PresetRig rig;
    auto& pm = rig.presets(); // Vintage's own manager: no tables
    REQUIRE_FALSE (pm.hasTables());
    pm.selectProgram (2);
    pm.initialise();
    std::uint32_t gen = 7;
    for (int part = 0; part < 2; ++part)
    {
        CHECK (pm.tableGeneration (part) == 0u);
        CHECK (pm.currentTable (part, gen).empty());
        CHECK (gen == 0u);
    }
    for (int slot = 0; slot < pm.bankSize(); ++slot)
        CHECK_FALSE (pm.slotHasTable (slot, 0));
}
