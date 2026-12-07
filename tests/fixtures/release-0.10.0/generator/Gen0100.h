#pragma once

// Fixture generator for release 0.10.0 (see README.md next to this file). It runs inside the tree of
// tag v0.10.0 and uses that release's own classes the way the editor and a host do: the processor,
// its PresetManager (select, edit through the host parameter API, save and load files, store in a
// bank), getStateInformation and setStateInformation. Nothing here is built by later trees.
//
// Every fixture is written to <out>/<file>; next to it <file>.expected.txt holds what the release
// itself read back from the fixture in a second, fresh instance (format: see README.md).

#include "common/presets/PresetFormat.h"
#include "common/presets/PresetManager.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

namespace gen0100
{
using namespace vs::presets;

inline std::string hex32 (float v)
{
    std::uint32_t b = 0;
    std::memcpy (&b, &v, 4);
    char buf[16];
    std::snprintf (buf, sizeof buf, "0x%08x", static_cast<unsigned> (b));
    return buf;
}

inline std::string dec9 (float v)
{
    char buf[40];
    std::snprintf (buf, sizeof buf, "%.9g", static_cast<double> (v));
    return buf;
}

inline std::string str (const juce::String& s) { return std::string (s.toRawUTF8()); }

inline const char* statusName (BankStatus s)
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

inline std::string readBytes (const juce::File& f)
{
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb))
    {
        std::fprintf (stderr, "cannot read %s\n", f.getFullPathName().toRawUTF8());
        std::exit (2);
    }
    return std::string (static_cast<const char*> (mb.getData()), mb.getSize());
}

inline void writeBytes (const juce::File& f, const std::string& s)
{
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (os.failedToOpen() || ! os.write (s.data(), s.size()))
    {
        std::fprintf (stderr, "cannot write %s\n", f.getFullPathName().toRawUTF8());
        std::exit (2);
    }
}

inline void need (bool ok, const char* what)
{
    if (! ok)
    {
        std::fprintf (stderr, "generator check failed: %s\n", what);
        std::exit (3);
    }
}

inline void needOk (const juce::String& error, const char* what)
{
    if (error.isNotEmpty())
    {
        std::fprintf (stderr, "generator: %s: %s\n", what, error.toRawUTF8());
        std::exit (3);
    }
}

/** One processor with its own temporary user folder (never the real one). */
template <class P>
struct Inst
{
    P proc;
    juce::File root;

    Inst()
        : root (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("gen0100_" + juce::Uuid().toString()))
    {
        root.createDirectory();
        pm().setLocations ({ root });
        pm().getGate().setTimeouts (0, 0); // nothing runs on another thread
    }
    ~Inst() { root.deleteRecursively(); }

    PresetManager& pm() { return proc.getPresets(); }
    const Schema& schema() { return proc.getPresets().getSchema(); }
    juce::File userBankPath (const juce::String& fileName) { return pm().getLocations().banks().getChildFile (fileName); }

    float value (int i) { return proc.getState().getRawParameterValue (schema().spec (i).id)->load(); }

    /** Sets parameter i to `fraction` of its range through the host API (as a host or the editor does). */
    void setFraction (int i, double fraction)
    {
        const auto& s = schema().spec (i);
        const float plain = schema().sanitise (i, static_cast<double> (s.lo) + fraction * static_cast<double> (s.hi - s.lo));
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getState().getParameter (s.id));
        need (p != nullptr, "parameter exists");
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
    }

    /** A dozen edits spread over the parameter list (both parts and the globals); `variant` changes them. */
    void edit (int variant)
    {
        const int n = schema().numParams();
        int changed = 0;
        for (int k = 1; k <= 12; ++k)
        {
            const int i = (k * n) / 13;
            if (schema().isExcluded (i))
                continue;
            const float before = value (i);
            setFraction (i, std::fmod (0.21 + 0.137 * k + 0.05 * variant, 1.0));
            const float after = value (i);
            if (std::memcmp (&before, &after, 4) != 0)
                ++changed;
        }
        need (changed >= 6, "edits changed at least six parameters");
    }

    std::string state()
    {
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        return std::string (static_cast<const char*> (mb.getData()), mb.getSize());
    }

    void restore (const std::string& blob) { proc.setStateInformation (blob.data(), static_cast<int> (blob.size())); }
};

struct Sidecar
{
    std::string text;
    void line (const std::string& key, const std::string& value) { text += key + "\t" + value + "\n"; }
    void line (const std::string& key, const juce::String& value) { line (key, str (value)); }
    void line (const std::string& key, bool value) { line (key, std::string (value ? "1" : "0")); }
    void line (const std::string& key, int value) { line (key, std::to_string (value)); }
};

/** What the manager of a fresh instance holds now. */
template <class P>
void describe (Inst<P>& in, Sidecar& sc, const std::string& prefix = {})
{
    auto& pm = in.pm();
    sc.line (prefix + "name", pm.currentName());
    sc.line (prefix + "category", pm.currentCategory());
    sc.line (prefix + "author", pm.currentAuthor());
    sc.line (prefix + "modified", pm.isModified());
    sc.line (prefix + "detached", pm.isDetached());
    sc.line (prefix + "currentIndex", pm.currentIndex());
    sc.line (prefix + "bankStatus", std::string (statusName (pm.bankStatus())));
    sc.line (prefix + "bankName", pm.bankName());
    sc.line (prefix + "isFactoryBank", pm.isFactoryBank());
    for (int i = 0; i < in.schema().numParams(); ++i)
    {
        const float v = in.value (i);
        sc.text += prefix + "param\t" + str (in.schema().spec (i).id) + "\t" + dec9 (v) + "\t" + hex32 (v) + "\n";
    }
    if (pm.hasTables())
        for (int t = 0; t < in.schema().numTones(); ++t)
        {
            const auto lines = pm.currentTable (t);
            sc.text += prefix + "tableLines\t" + str (in.schema().toneKey (t)) + "\t" + std::to_string (lines.size()) + "\n";
            for (size_t k = 0; k < lines.size(); ++k)
                sc.text += prefix + "table\t" + str (in.schema().toneKey (t)) + "\t" + std::to_string (k) + "\t" + lines[k] + "\n";
        }
}

inline void describeMeta (Sidecar& sc, const std::string& prefix, const Meta& m)
{
    sc.line (prefix + "name", m.name);
    sc.line (prefix + "category", m.category);
    sc.line (prefix + "author", m.author);
}

/** The Preset child (and the list of children) of a session blob. */
inline void describeSession (Sidecar& sc, const std::string& prefix, const std::string& blob)
{
    auto xml = juce::AudioProcessor::getXmlFromBinary (blob.data(), static_cast<int> (blob.size()));
    need (xml != nullptr, "session blob is XML");
    const auto tree = juce::ValueTree::fromXml (*xml);
    std::string kinds;
    for (int i = 0; i < tree.getNumChildren(); ++i)
        if (tree.getChild (i).getType().toString() != "PARAM") // the parameters themselves: one child each
            kinds += (kinds.empty() ? "" : ",") + str (tree.getChild (i).getType().toString());
    sc.line (prefix + "children", kinds);
    const auto preset = tree.getChildWithName ("Preset");
    need (preset.isValid(), "session has a Preset child");
    for (int i = 0; i < preset.getNumProperties(); ++i)
    {
        const auto name = preset.getPropertyName (i);
        sc.line (prefix + "preset." + str (name.toString()), preset.getProperty (name).toString());
    }
}

template <class P>
void finish (Sidecar& sc, const juce::File& fixture)
{
    juce::File side (fixture.getFullPathName() + ".expected.txt");
    writeBytes (side, sc.text);
}

/** The whole set for one plugin. `ext` are the instrument's file extensions; `tables`: B-Side. */
template <class P>
void generate (const juce::File& outDir, const std::string& plugin)
{
    outDir.createDirectory();
    const auto probe = std::make_unique<Inst<P>>();
    const auto& inst = probe->schema().instrument();
    const juce::String progExt = inst.programExtension, toneExt = inst.toneExtension, bankExt = inst.bankExtension;
    const bool tables = probe->pm().hasTables();
    const std::vector<std::string> tableA = { "bside-table 1", "[wave1]", "    wave pulse+gate +0 ticks 0", "loop:", "    pitch +0", "    pitch +4", "    pitch +7", "    jump loop", "release:", "    gate off ticks 0", "    jump loop", "[pulse1]", "    set 25%" };
    const std::vector<std::string> tableB = { "bside-table 1", "[restart]", "mode classic", "lead 2", "[wave1]", "    adsr 0 9 0 9, wave noise+gate =C#7", "    wave pulse+gate =A3", "    wave pulse+gate =F3", "    wave noise+gate =D6 ticks 4", "    wave noise =D6        # gate off: the release rings out", "    end", "[pulse1]", "    set 2048" };
    const std::vector<std::string> tableC = { "bside-table 1", "[wave1]", "    wave pulse+gate +0 ticks 12", "vib:", "    pitch +0.12 ticks 2", "    pitch -0.12 ticks 2", "    jump vib", "[pulse1]", "    set 512" };
    const juce::String userBankFile = "user_bank" + bankExt;
    const auto makeName = [&] (const juce::String& base, const juce::String& ext) { return outDir.getChildFile (base + ext); };

    // ---- Programs ----
    {
        Inst<P> a;
        a.pm().selectProgram (21);
        a.edit (0);
        if (tables)
        {
            needOk (a.pm().setTable (0, tableA), "setTable lower");
            needOk (a.pm().setTable (1, tableB), "setTable upper");
        }
        const auto f = makeName ("program_edited", progExt);
        f.getParentDirectory().createDirectory();
        needOk (a.pm().saveProgramFile (f), "save edited program");
        Inst<P> b;
        needOk (b.pm().loadProgramFile (f), "read back edited program");
        Sidecar sc;
        sc.line ("plugin", plugin); sc.line ("kind", std::string ("program"));
        auto parsed = parseProgram (b.schema(), readBytes (f));
        need (parsed.ok, "parse edited program");
        describeMeta (sc, "file.", parsed.value.meta);
        if (tables)
            for (size_t t = 0; t < parsed.value.data.size(); ++t)
                for (size_t k = 0; k < parsed.value.data[t].size(); ++k)
                    sc.text += "file.table\t" + str (b.schema().toneKey (static_cast<int> (t))) + "\t" + std::to_string (k) + "\t" + parsed.value.data[t][k] + "\n";
        describe (b, sc);
        finish<P> (sc, f);
    }
    for (const auto& which : { std::string ("factory"), std::string ("init") })
    {
        Inst<P> a;
        if (which == "factory")
            a.pm().selectProgram (37);
        else
            a.pm().initialise();
        const auto f = makeName ("program_" + juce::String (which), progExt);
        needOk (a.pm().saveProgramFile (f), "save program");
        Inst<P> b;
        needOk (b.pm().loadProgramFile (f), "read back program");
        Sidecar sc;
        sc.line ("plugin", plugin); sc.line ("kind", std::string ("program"));
        auto parsed = parseProgram (b.schema(), readBytes (f));
        need (parsed.ok, "parse program");
        describeMeta (sc, "file.", parsed.value.meta);
        if (tables)
            for (size_t t = 0; t < parsed.value.data.size(); ++t)
                for (size_t k = 0; k < parsed.value.data[t].size(); ++k)
                    sc.text += "file.table\t" + str (b.schema().toneKey (static_cast<int> (t))) + "\t" + std::to_string (k) + "\t" + parsed.value.data[t][k] + "\n";
        describe (b, sc);
        finish<P> (sc, f);
    }

    // ---- Tones: one file per part (B-Side: lower with a table, upper without) ----
    {
        Inst<P> a;
        a.pm().selectProgram (9);
        a.edit (1);
        if (tables)
        {
            needOk (a.pm().setTable (0, tableC), "setTable lower");
            needOk (a.pm().setTable (1, {}), "clear upper table");
            need (a.pm().currentTable (1).empty(), "upper has no table");
        }
        for (int part = 0; part < 2; ++part)
        {
            const auto f = makeName (part == 0 ? "tone_lower" : "tone_upper", toneExt);
            needOk (a.pm().saveToneFile (f, part), "save tone");
            Inst<P> b;
            needOk (b.pm().loadToneFile (f, part == 0 ? 1 : 0), "read back tone"); // into the other part
            Sidecar sc;
            sc.line ("plugin", plugin); sc.line ("kind", std::string ("tone")); sc.line ("loadedIntoPart", part == 0 ? 1 : 0);
            auto parsed = parseTone (b.schema(), readBytes (f));
            need (parsed.ok, "parse tone");
            describeMeta (sc, "file.", parsed.value.meta);
            for (size_t k = 0; k < parsed.value.data.size(); ++k)
                sc.text += "file.table\t" + std::to_string (k) + "\t" + parsed.value.data[k] + "\n";
            describe (b, sc);
            finish<P> (sc, f);
        }
    }

    // ---- Banks ----
    {
        Inst<P> a;
        const auto f = makeName ("factory_bank_copy", bankExt);
        needOk (a.pm().saveBankFile (f, a.pm().bankName()), "save factory bank copy");
    }
    {
        Inst<P> a;
        const auto f = makeName ("user_bank", bankExt);
        needOk (a.pm().saveBankFile (f, "Fixture Bank"), "save user bank");
        a.pm().selectProgram (3);
        a.edit (2);
        needOk (a.pm().storeInBank (3), "store 3");
        a.pm().selectProgram (10);
        a.edit (3);
        if (tables)
            needOk (a.pm().setTable (0, tableA), "table for slot 10");
        needOk (a.pm().storeInBank (10), "store 10");
        a.pm().selectProgram (20);
        a.edit (4);
        if (tables)
        {
            needOk (a.pm().setTable (0, tableB), "table for slot 20");
            needOk (a.pm().setTable (1, tableC), "table for slot 20");
        }
        needOk (a.pm().renameProgram (20, "Renamed Fixture"), "rename 20"); // renames the current program (slot 20)
        needOk (a.pm().storeInBank (20), "store 20");
        a.pm().selectProgram (47);
        a.edit (5);
        needOk (a.pm().storeInBank (47), "store 47");
    }
    for (const auto& base : { std::string ("factory_bank_copy"), std::string ("user_bank") })
    {
        const auto f = makeName (juce::String (base), bankExt);
        Inst<P> b;
        needOk (b.pm().loadBankFile (f), "read back bank");
        Sidecar sc;
        sc.line ("plugin", plugin); sc.line ("kind", std::string ("bank"));
        auto parsed = parseBank (b.schema(), readBytes (f));
        need (parsed.ok, "parse bank");
        sc.line ("file.bankName", parsed.value.name);
        sc.line ("file.bankAuthor", parsed.value.author);
        sc.line ("file.programs", static_cast<int> (parsed.value.programs.size()));
        for (size_t s = 0; s < parsed.value.programs.size(); ++s)
        {
            const auto& p = parsed.value.programs[s];
            sc.text += "slot\t" + std::to_string (s) + "\t" + str (p.meta.name) + "\t" + str (p.meta.category) + "\t" + str (p.meta.author) + "\n";
            if (b.pm().hasTables())
                for (size_t t = 0; t < p.data.size(); ++t)
                    for (size_t k = 0; k < p.data[t].size(); ++k)
                        sc.text += "slotTable\t" + std::to_string (s) + "\t" + str (b.schema().toneKey (static_cast<int> (t))) + "\t" + std::to_string (k) + "\t" + p.data[t][k] + "\n";
        }
        // What the manager shows once the file is the current bank (stored values through its own accessor).
        for (int s = 0; s < b.pm().bankSize(); ++s)
        {
            std::string row = "managerSlotValues\t" + std::to_string (s) + "\t";
            for (int i = 0; i < b.schema().numParams(); ++i)
                row += (i > 0 ? " " : "") + hex32 (b.pm().slotValue (s, i)).substr (2);
            sc.text += row + "\n";
            const auto m = b.pm().slotMeta (s);
            sc.text += "managerSlotMeta\t" + std::to_string (s) + "\t" + str (m.name) + "\t" + str (m.category) + "\t" + str (m.author) + "\n";
        }
        describe (b, sc);
        finish<P> (sc, f);
    }

    // ---- Sessions ----
    const auto saveSession = [&] (const char* name, const std::string& blob, bool userBank)
    {
        const auto f = outDir.getChildFile (name);
        writeBytes (f, blob);
        Inst<P> r;
        Sidecar sc;
        sc.line ("plugin", plugin); sc.line ("kind", std::string ("session"));
        sc.line ("userBankFile", userBank ? str (userBankFile) : std::string());
        if (userBank)
        {
            const auto bank = outDir.getChildFile (userBankFile);
            writeBytes (r.userBankPath (userBankFile), readBytes (bank));
        }
        describeSession (sc, "fixture.", blob);
        r.restore (blob);
        sc.line ("bankStatusBeforePoll", std::string (statusName (r.pm().bankStatus())));
        r.pm().pollRequests();
        describe (r, sc);
        describeSession (sc, "resaved.", r.state());
        finish<P> (sc, f);
    };
    {   // s1: fresh instance, factory program untouched
        Inst<P> a;
        saveSession ("session_s1_fresh.state", a.state(), false);
    }
    {   // s2: factory program edited
        Inst<P> a;
        a.pm().selectProgram (14);
        a.edit (6);
        need (a.pm().isModified(), "s2 modified");
        saveSession ("session_s2_edited.state", a.state(), false);
    }
    {   // s3: after "save program file" from a factory slot: a non-factory name in a factory slot
        Inst<P> a;
        a.pm().selectProgram (30);
        a.edit (7);
        needOk (a.pm().saveProgramFile (a.root.getChildFile ("Programs").getChildFile ("Saved Elsewhere" + progExt), "Saved Elsewhere"), "s3 save");
        need (! a.pm().isModified() && a.pm().currentName() == "Saved Elsewhere", "s3 state");
        saveSession ("session_s3_saved_program.state", a.state(), false);
    }
    {   // s4: Init in the factory bank
        Inst<P> a;
        a.pm().selectProgram (50);
        a.pm().initialise();
        saveSession ("session_s4_init.state", a.state(), false);
    }
    {   // s5 and s6: a user bank inside Banks/, a stored slot selected
        Inst<P> a;
        const auto inBanks = a.userBankPath (userBankFile);
        writeBytes (inBanks, readBytes (outDir.getChildFile (userBankFile)));
        needOk (a.pm().loadBankFile (inBanks), "s5 load bank");
        a.pm().selectProgram (10);
        need (! a.pm().isModified() && a.pm().bankStatus() == BankStatus::User, "s5 state");
        saveSession ("session_s5_user_bank.state", a.state(), true);
        a.edit (8);
        need (a.pm().isModified(), "s6 modified");
        saveSession ("session_s6_user_bank_edited.state", a.state(), true);
    }
    if (tables)
    {   // s7: tables in both parts
        Inst<P> a;
        a.pm().selectProgram (18);
        a.edit (9);
        needOk (a.pm().setTable (0, tableB), "s7 lower");
        needOk (a.pm().setTable (1, tableA), "s7 upper");
        saveSession ("session_s7_tables.state", a.state(), false);
    }
}
} // namespace gen0100
