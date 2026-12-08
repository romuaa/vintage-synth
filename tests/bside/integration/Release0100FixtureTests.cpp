// Files written by release 0.10.0 still load as the release read them (docs/architecture.md 6b.6, gate 2,
// rule R22; the design note's R22). tests/fixtures/release-0.10.0/bside/ holds program, tone, bank and
// session files written by the code of tag v0.10.0, each with <file>.expected.txt: what that release itself
// read back from the file in a second, fresh instance (tests/fixtures/release-0.10.0/README.md). Here the
// current code loads each file and compares it with what the release read: every float parameter value
// (`param` and `managerSlotValues`) bit for bit on macOS arm64, where the fixtures were recorded, and elsewhere within
// 2 ulp of the parameter's range (tests/support/FixtureFloatCompare.h says why); everything else (names, categories,
// flags, counts, tables line by line, bank status, the session's children and properties) exactly, everywhere.
//
// Not asserted, because the saving work changes them on purpose: isDetached(), currentIndex(), and the
// programName() / slotMeta() of the CURRENT slot. They are in the expected files all the same.
//
// The checks return a list of mismatches (empty = identical) so that the same code can be shown to
// fail on a deliberately altered copy of a fixture. The float comparison mode is a parameter of every check
// (default: the platform's, fixturecompare::kDefaultFloatMode), so both modes are exercised on every platform.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "bside/PluginProcessor.h"
#include "bside/presets/BSidePresets.h"
#include "common/presets/PresetFormat.h"
#include "common/presets/PresetManager.h"

#include "../../support/FixtureFloatCompare.h"

#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace vs;
using namespace vs::presets;
using fixturecompare::FloatMode;

namespace
{
struct TempDir
{
    juce::File dir;
    TempDir() : dir (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_fixture_test_" + juce::Uuid().toString())) {}
    ~TempDir() { dir.deleteRecursively(); }
    juce::File operator/ (const juce::String& name) const { return dir.getChildFile (name); }
};

/** B-Side's processor with presets pointed at a temporary folder (no other thread runs unless a test starts it). */
struct BsRig
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    TempDir temp;

    BsRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
    }
    PresetManager& presets() { return proc.getPresets(); }
    const Schema& schema() { return proc.getPresets().getSchema(); }
};

std::string readText (const juce::File& f)
{
    juce::MemoryBlock mb;
    f.loadFileAsData (mb);
    return std::string (static_cast<const char*> (mb.getData()), mb.getSize());
}

using Fields = std::vector<std::string>;
using Problems = std::vector<std::string>;

juce::File fixtureDir() { return juce::File (BS_FIXTURE_DIR).getChildFile ("release-0.10.0").getChildFile ("bside"); }

Fields splitTabs (const std::string& line, size_t maxFields)
{
    Fields out;
    size_t start = 0;
    while (out.size() + 1 < maxFields)
    {
        const auto tab = line.find ('\t', start);
        if (tab == std::string::npos)
            break;
        out.push_back (line.substr (start, tab - start));
        start = tab + 1;
    }
    out.push_back (line.substr (start));
    return out;
}

/** How many TAB-separated fields a record has; the last one is the rest of the line (README.md of the fixtures). */
size_t fieldCount (const std::string& key, bool tone)
{
    if (key == "param" || key == "table" || (key == "file.table" && ! tone))
        return 4;
    if (key == "file.table" || key == "tableLines" || key == "managerSlotValues")
        return 3;
    if (key == "slot" || key == "managerSlotMeta")
        return 5;
    if (key == "slotTable")
        return 5;
    return 2;
}

struct Expected
{
    std::vector<Fields> rows;

    explicit Expected (const juce::File& file, bool tone = false)
    {
        REQUIRE (file.existsAsFile());
        const auto text = readText (file); // binary: the bytes as they are in the checkout
        size_t start = 0;
        while (start < text.size())
        {
            auto end = text.find ('\n', start);
            if (end == std::string::npos)
                end = text.size();
            auto line = text.substr (start, end - start);
            if (! line.empty() && line.back() == '\r')
                line.pop_back();
            start = end + 1;
            if (line.empty())
                continue;
            rows.push_back (splitTabs (line, fieldCount (line.substr (0, line.find ('\t')), tone)));
        }
        REQUIRE (! rows.empty());
    }

    const Fields* find (const std::string& key) const
    {
        for (const auto& r : rows)
            if (r[0] == key)
                return &r;
        return nullptr;
    }
    std::string value (const std::string& key) const
    {
        const auto* r = find (key);
        REQUIRE (r != nullptr);
        REQUIRE (r->size() >= 2);
        return (*r)[1];
    }
};

std::string text (const juce::String& s) { return std::string (s.toRawUTF8()); }

std::uint32_t bitsOf (float v)
{
    std::uint32_t b = 0;
    std::memcpy (&b, &v, sizeof b);
    return b;
}

std::uint32_t parseHex (const std::string& s)
{
    return static_cast<std::uint32_t> (std::stoul (s, nullptr, 16)); // "0x3f800000" or "3f800000"
}

std::string hex (std::uint32_t b)
{
    char buf[16];
    std::snprintf (buf, sizeof buf, "0x%08x", static_cast<unsigned> (b));
    return buf;
}

const char* statusName (BankStatus s)
{
    switch (s)
    {
        case BankStatus::Factory: return "Factory";
        case BankStatus::User: return "User";
        case BankStatus::Pending: return "Pending";
        case BankStatus::Missing: return "Missing";
    }
    return "?";
}

void expectEqual (Problems& out, const std::string& what, const std::string& actual, const std::string& expected)
{
    if (actual != expected)
        out.push_back (what + ": got \"" + actual + "\", release read \"" + expected + "\"");
}

/** Whether a loaded float value passes against the release's for parameter i of the schema (FixtureFloatCompare.h). */
bool valueMatches (const Schema& schema, int i, std::uint32_t got, std::uint32_t expected, FloatMode mode)
{
    const auto& spec = schema.spec (i);
    return fixturecompare::floatValueMatches (got, expected, spec.lo, spec.hi, mode);
}

/** Every parameter's value: bit for bit, or within the bound (FixtureFloatCompare.h). */
void compareParams (BsRig& rig, const Expected& e, Problems& out, FloatMode mode)
{
    int seen = 0;
    for (const auto& r : e.rows)
    {
        if (r[0] != "param")
            continue;
        const int i = rig.schema().indexOf (juce::String (r[1]));
        if (i < 0)
        {
            out.push_back ("parameter " + r[1] + " no longer exists");
            continue;
        }
        ++seen;
        const auto actual = bitsOf (rig.proc.getState().getRawParameterValue (juce::String (r[1]))->load());
        if (! valueMatches (rig.schema(), i, actual, parseHex (r[3]), mode))
            out.push_back (r[1] + ": got " + hex (actual) + ", release read " + r[3] + " (" + r[2] + ")");
    }
    if (seen != rig.schema().numParams())
        out.push_back ("parameters in the expected file: " + std::to_string (seen) + ", now " + std::to_string (rig.schema().numParams()));
}

/** The table lines of one record family, in order: rows `key <selector...> <n> <text>`; n must count 0, 1, 2, ... */
std::vector<std::string> expectedLines (const Expected& e, const std::string& key, const Fields& selector, Problems& out)
{
    std::vector<std::string> lines;
    for (const auto& r : e.rows)
    {
        if (r[0] != key || r.size() != selector.size() + 3)
            continue;
        if (! std::equal (selector.begin(), selector.end(), r.begin() + 1))
            continue;
        if (r[selector.size() + 1] != std::to_string (lines.size()))
            out.push_back (key + ": line numbers out of order in the expected file");
        lines.push_back (r.back());
    }
    return lines;
}

void compareLines (Problems& out, const std::string& what, const std::vector<std::string>& actual, const std::vector<std::string>& expected)
{
    if (actual.size() != expected.size())
        out.push_back (what + ": " + std::to_string (actual.size()) + " lines, release read " + std::to_string (expected.size()));
    for (size_t i = 0; i < std::min (actual.size(), expected.size()); ++i)
        if (actual[i] != expected[i])
            out.push_back (what + " line " + std::to_string (i) + ": got \"" + actual[i] + "\", release read \"" + expected[i] + "\"");
}

/** The tables the manager holds, line by line. */
void compareTables (BsRig& rig, const Expected& e, Problems& out)
{
    for (int t = 0; t < rig.schema().numTones(); ++t)
    {
        const auto key = text (rig.schema().toneKey (t));
        compareLines (out, "table " + key, rig.presets().currentTable (t), expectedLines (e, "table", { key }, out));
    }
}

/** The tables of a parsed program, as the release's parser read them. */
void compareFileTables (BsRig& rig, const std::vector<std::vector<std::string>>& data, const Expected& e, Problems& out)
{
    for (int t = 0; t < rig.schema().numTones(); ++t)
    {
        const auto key = text (rig.schema().toneKey (t));
        const std::vector<std::string> none;
        compareLines (out, "file table " + key, static_cast<size_t> (t) < data.size() ? data[static_cast<size_t> (t)] : none,
                      expectedLines (e, "file.table", { key }, out));
    }
}

/** Names, the flags and the bank, without what the saving work changes on purpose. */
void compareManager (BsRig& rig, const Expected& e, Problems& out)
{
    auto& pm = rig.presets();
    expectEqual (out, "name", text (pm.currentName()), e.value ("name"));
    expectEqual (out, "category", text (pm.currentCategory()), e.value ("category"));
    expectEqual (out, "author", text (pm.currentAuthor()), e.value ("author"));
    expectEqual (out, "modified", pm.isModified() ? "1" : "0", e.value ("modified"));
    expectEqual (out, "bankStatus", statusName (pm.bankStatus()), e.value ("bankStatus"));
    expectEqual (out, "bankName", text (pm.bankName()), e.value ("bankName"));
    expectEqual (out, "isFactoryBank", pm.isFactoryBank() ? "1" : "0", e.value ("isFactoryBank"));
}

void compareFileMeta (const Meta& m, const Expected& e, Problems& out)
{
    expectEqual (out, "file.name", text (m.name), e.value ("file.name"));
    expectEqual (out, "file.category", text (m.category), e.value ("file.category"));
    expectEqual (out, "file.author", text (m.author), e.value ("file.author"));
}

Problems checkProgramFile (const juce::File& file, const Expected& e, FloatMode mode = fixturecompare::kDefaultFloatMode)
{
    Problems out;
    BsRig rig;
    if (const auto error = rig.presets().loadProgramFile (file); error.isNotEmpty())
        return { "the file is rejected: " + text (error) };
    const auto parsed = parseProgram (rig.schema(), readText (file));
    if (! parsed.ok)
        return { "the file does not parse: " + text (parsed.error) };
    compareFileMeta (parsed.value.meta, e, out);
    compareFileTables (rig, parsed.value.data, e, out);
    compareParams (rig, e, out, mode);
    compareTables (rig, e, out);
    compareManager (rig, e, out);
    return out;
}

Problems checkToneFile (const juce::File& file, const Expected& e, FloatMode mode = fixturecompare::kDefaultFloatMode)
{
    Problems out;
    BsRig rig;
    const int part = std::stoi (e.value ("loadedIntoPart"));
    if (const auto error = rig.presets().loadToneFile (file, part); error.isNotEmpty())
        return { "the file is rejected: " + text (error) };
    const auto parsed = parseTone (rig.schema(), readText (file));
    if (! parsed.ok)
        return { "the file does not parse: " + text (parsed.error) };
    compareFileMeta (parsed.value.meta, e, out);
    compareLines (out, "file table", parsed.value.data, expectedLines (e, "file.table", {}, out));
    compareParams (rig, e, out, mode);
    compareTables (rig, e, out);
    compareManager (rig, e, out);
    return out;
}

Problems checkBankFile (const juce::File& file, const Expected& e, FloatMode mode = fixturecompare::kDefaultFloatMode)
{
    Problems out;
    BsRig rig;
    if (const auto error = rig.presets().loadBankFile (file); error.isNotEmpty())
        return { "the file is rejected: " + text (error) };
    const auto parsed = parseBank (rig.schema(), readText (file));
    if (! parsed.ok)
        return { "the file does not parse: " + text (parsed.error) };
    expectEqual (out, "file.bankName", text (parsed.value.name), e.value ("file.bankName"));
    expectEqual (out, "file.bankAuthor", text (parsed.value.author), e.value ("file.bankAuthor"));
    expectEqual (out, "file.programs", std::to_string (parsed.value.programs.size()), e.value ("file.programs"));

    // All 64 slots as the file's parser reads them, then as the manager shows them once the bank is current.
    int slots = 0, valueRows = 0, metaRows = 0;
    for (const auto& r : e.rows)
    {
        if (r[0] == "slot")
        {
            ++slots;
            const auto s = static_cast<size_t> (std::stoi (r[1]));
            if (s >= parsed.value.programs.size())
            {
                out.push_back ("slot " + r[1] + " is missing");
                continue;
            }
            const auto& m = parsed.value.programs[s].meta;
            expectEqual (out, "slot " + r[1], text (m.name) + "|" + text (m.category) + "|" + text (m.author), r[2] + "|" + r[3] + "|" + r[4]);
            for (int t = 0; t < rig.schema().numTones(); ++t)
            {
                const auto key = text (rig.schema().toneKey (t));
                const auto& data = parsed.value.programs[s].data;
                const std::vector<std::string> none;
                const auto expectedTable = expectedLines (e, "slotTable", { r[1], key }, out);
                compareLines (out, "slot " + r[1] + " table " + key, static_cast<size_t> (t) < data.size() ? data[static_cast<size_t> (t)] : none, expectedTable);
                if (rig.presets().slotHasTable (static_cast<int> (s), t) != ! expectedTable.empty())
                    out.push_back ("slot " + r[1] + " table " + key + ": slotHasTable disagrees with the release");
            }
        }
        else if (r[0] == "managerSlotValues")
        {
            ++valueRows;
            const int s = std::stoi (r[1]);
            size_t pos = 0;
            for (int i = 0; i < rig.schema().numParams(); ++i)
            {
                const auto end = r[2].find (' ', pos);
                const auto token = r[2].substr (pos, end == std::string::npos ? std::string::npos : end - pos);
                pos = end == std::string::npos ? r[2].size() : end + 1;
                if (token.empty() || ! valueMatches (rig.schema(), i, bitsOf (rig.presets().slotValue (s, i)), parseHex (token), mode))
                    out.push_back ("slot " + r[1] + " value of " + text (rig.schema().spec (i).id) + ": got " + hex (bitsOf (rig.presets().slotValue (s, i))) + ", release read 0x" + token);
            }
        }
        else if (r[0] == "managerSlotMeta")
        {
            ++metaRows;
            const int s = std::stoi (r[1]);
            if (s == rig.presets().currentIndex()) // the current slot's name is not asserted (the saving work changes it)
                continue;
            const auto m = rig.presets().slotMeta (s);
            expectEqual (out, "managed slot " + r[1], text (m.name) + "|" + text (m.category) + "|" + text (m.author), r[2] + "|" + r[3] + "|" + r[4]);
        }
    }
    if (slots != rig.presets().bankSize() || valueRows != rig.presets().bankSize() || metaRows != rig.presets().bankSize())
        out.push_back ("the expected file does not cover all slots: " + std::to_string (slots) + ", " + std::to_string (valueRows) + ", " + std::to_string (metaRows));
    compareParams (rig, e, out, mode);
    compareTables (rig, e, out);
    compareManager (rig, e, out);
    return out;
}

std::vector<std::string> presetChildNames (const juce::MemoryBlock& blob)
{
    std::vector<std::string> names;
    const auto xml = juce::AudioProcessor::getXmlFromBinary (blob.getData(), static_cast<int> (blob.getSize()));
    if (xml == nullptr)
        return { "<not a session>" };
    const auto preset = juce::ValueTree::fromXml (*xml).getChildWithName ("Preset");
    if (! preset.isValid())
        return { "<no Preset child>" };
    for (int i = 0; i < preset.getNumProperties(); ++i)
        names.push_back (text (preset.getPropertyName (i).toString()));
    return names;
}

std::vector<std::string> expectedPresetNames (const Expected& e, const std::string& prefix)
{
    std::vector<std::string> names;
    const std::string head = prefix + "preset.";
    for (const auto& r : e.rows)
        if (r[0].rfind (head, 0) == 0)
            names.push_back (r[0].substr (head.size()));
    return names;
}

/** `bankDir` holds the user bank a session names (copied into the test's own Banks folder). */
Problems checkSession (const juce::File& blobFile, const juce::File& bankDir, const Expected& e, FloatMode mode = fixturecompare::kDefaultFloatMode)
{
    Problems out;
    BsRig rig;
    const auto bankName = e.value ("userBankFile");
    if (bankName.empty() == false)
    {
        const auto target = rig.presets().getLocations().banks().getChildFile (juce::String (bankName));
        if (! target.getParentDirectory().createDirectory() || ! bankDir.getChildFile (juce::String (bankName)).copyFileTo (target))
            return { "cannot place the user bank in the test's folder" };
    }

    juce::MemoryBlock blob;
    if (! blobFile.loadFileAsData (blob) || blob.getSize() == 0)
        return { "cannot read the session" };
    expectEqual (out, "the fixture's Preset child property names", [&] { std::string s; for (const auto& n : presetChildNames (blob)) s += n + ","; return s; }(),
                 [&] { std::string s; for (const auto& n : expectedPresetNames (e, "fixture.")) s += n + ","; return s; }());

    rig.proc.setStateInformation (blob.getData(), static_cast<int> (blob.getSize()));
    expectEqual (out, "bank status before the poll", statusName (rig.presets().bankStatus()), e.value ("bankStatusBeforePoll"));
    rig.presets().pollRequests(); // the message-thread poll that resolves a user bank
    compareParams (rig, e, out, mode);
    compareTables (rig, e, out);
    compareManager (rig, e, out);

    // A state saved again has a Preset child with the same property names as the release's.
    juce::MemoryBlock resaved;
    rig.proc.getStateInformation (resaved);
    const auto resavedNames = presetChildNames (resaved);
    if (resavedNames != expectedPresetNames (e, "fixture."))
        out.push_back ("the Preset child of a state saved again has other property names than the fixture's");
    if (resavedNames != expectedPresetNames (e, "resaved."))
        out.push_back ("the Preset child of a state saved again has other property names than the release's own");
    return out;
}

void report (const Problems& problems)
{
    std::string all;
    for (const auto& p : problems)
        all += "\n  " + p;
    INFO ("mismatches with what release 0.10.0 read back:" << all);
    CHECK (problems.empty());
}
} // namespace

TEST_CASE ("Release 0.10.0 fixtures: program files load as the release read them", "[presets][fixtures][release0100]")
{
    const auto name = GENERATE (as<std::string> {}, "program_edited.bsprog", "program_factory.bsprog", "program_init.bsprog");
    INFO (name);
    const Expected e (fixtureDir().getChildFile (juce::String (name + ".expected.txt")));
    report (checkProgramFile (fixtureDir().getChildFile (juce::String (name)), e));
}

TEST_CASE ("Release 0.10.0 fixtures: tone files load as the release read them", "[presets][fixtures][release0100]")
{
    const auto name = GENERATE (as<std::string> {}, "tone_lower.bstone", "tone_upper.bstone");
    INFO (name);
    const Expected e (fixtureDir().getChildFile (juce::String (name + ".expected.txt")), true);
    report (checkToneFile (fixtureDir().getChildFile (juce::String (name)), e));
}

TEST_CASE ("Release 0.10.0 fixtures: bank files load as the release read them, all 64 slots", "[presets][fixtures][release0100]")
{
    const auto name = GENERATE (as<std::string> {}, "factory_bank_copy.bsbank", "user_bank.bsbank");
    INFO (name);
    const Expected e (fixtureDir().getChildFile (juce::String (name + ".expected.txt")));
    report (checkBankFile (fixtureDir().getChildFile (juce::String (name)), e));
}

TEST_CASE ("Release 0.10.0 fixtures: sessions restore as the release read them", "[presets][fixtures][release0100]")
{
    const auto name = GENERATE (as<std::string> {}, "session_s1_fresh.state", "session_s2_edited.state", "session_s3_saved_program.state",
                                "session_s4_init.state", "session_s5_user_bank.state", "session_s6_user_bank_edited.state", "session_s7_tables.state");
    INFO (name);
    const Expected e (fixtureDir().getChildFile (juce::String (name + ".expected.txt")));
    report (checkSession (fixtureDir().getChildFile (juce::String (name)), fixtureDir(), e));
}

TEST_CASE ("Release 0.10.0 fixtures: the checks detect an altered copy of a fixture", "[presets][fixtures][release0100]")
{
    // Both float modes on every platform: an alteration far beyond the bound is reported in either. The unaltered
    // originals are checked in the platform's own mode (on other platforms than the recording one they are not exact).
    const auto mode = GENERATE (FloatMode::Exact, FloatMode::RangeUlps);
    INFO ("float mode: " << fixturecompare::modeName (mode));
    TempDir temp;
    REQUIRE (temp.dir.createDirectory());
    const auto contains = [] (const Problems& p, const std::string& needle)
    {
        for (const auto& s : p)
            if (s.find (needle) != std::string::npos)
                return true;
        return false;
    };
    const auto altered = [&] (const juce::String& fixture, const std::string& from, const std::string& to)
    {
        auto bytes = readText (fixtureDir().getChildFile (fixture));
        const auto at = bytes.find (from);
        REQUIRE (at != std::string::npos);
        bytes.replace (at, from.size(), to);
        const auto copy = temp / fixture;
        REQUIRE (copy.replaceWithData (bytes.data(), bytes.size()));
        return copy;
    };

    SECTION ("a program with one value changed")
    {
        const Expected e (fixtureDir().getChildFile ("program_edited.bsprog.expected.txt"));
        REQUIRE (checkProgramFile (fixtureDir().getChildFile ("program_edited.bsprog"), e).empty()); // the original passes
        const auto problems = checkProgramFile (altered ("program_edited.bsprog", "\"key.split_point\": 60,", "\"key.split_point\": 61,"), e, mode);
        CHECK (contains (problems, "key.split_point"));
    }
    SECTION ("a program with one continuous value changed by far more than the bound")
    {
        const Expected e (fixtureDir().getChildFile ("program_edited.bsprog.expected.txt"));
        // 1e-4 against a bound of 2 ulp(1) (about 2.4e-7) for this parameter's range (0 ... 1)
        const auto problems = checkProgramFile (altered ("program_edited.bsprog", "\"fx.delay.feedback\": 0.36842105,", "\"fx.delay.feedback\": 0.36852105,"), e, mode);
        CHECK (contains (problems, "fx.delay.feedback"));
    }
    SECTION ("a tone cut short is rejected")
    {
        const Expected e (fixtureDir().getChildFile ("tone_lower.bstone.expected.txt"), true);
        auto bytes = readText (fixtureDir().getChildFile ("tone_lower.bstone"));
        const auto copy = temp / "tone_lower.bstone";
        REQUIRE (copy.replaceWithData (bytes.data(), bytes.size() / 2));
        CHECK (contains (checkToneFile (copy, e, mode), "rejected"));
    }
    SECTION ("a bank with one program renamed")
    {
        const Expected e (fixtureDir().getChildFile ("user_bank.bsbank.expected.txt"));
        const auto problems = checkBankFile (altered ("user_bank.bsbank", "\"name\": \"Renamed Fixture\"", "\"name\": \"Renamed Fixtura\""), e, mode);
        CHECK (contains (problems, "Renamed Fixtura"));
    }
    SECTION ("a program with one table line changed")
    {
        const Expected e (fixtureDir().getChildFile ("program_edited.bsprog.expected.txt"));
        REQUIRE (checkProgramFile (fixtureDir().getChildFile ("program_edited.bsprog"), e).empty());
        const auto problems = checkProgramFile (altered ("program_edited.bsprog", "pitch +7", "pitch +9"), e, mode);
        CHECK (contains (problems, "pitch +9"));
    }
    SECTION ("a session with one parameter changed")
    {
        const Expected e (fixtureDir().getChildFile ("session_s2_edited.state.expected.txt"));
        juce::MemoryBlock blob;
        REQUIRE (fixtureDir().getChildFile ("session_s2_edited.state").loadFileAsData (blob));
        auto xml = juce::AudioProcessor::getXmlFromBinary (blob.getData(), static_cast<int> (blob.getSize()));
        REQUIRE (xml != nullptr);
        auto* param = xml->getChildByAttribute ("id", "key.split_point");
        REQUIRE (param != nullptr);
        param->setAttribute ("value", param->getDoubleAttribute ("value") + 1.0);
        juce::MemoryBlock changed;
        juce::AudioProcessor::copyXmlToBinary (*xml, changed);
        const auto copy = temp / "session_s2_edited.state";
        REQUIRE (copy.replaceWithData (changed.getData(), changed.getSize()));
        CHECK (contains (checkSession (copy, fixtureDir(), e, mode), "key.split_point"));
    }
}
