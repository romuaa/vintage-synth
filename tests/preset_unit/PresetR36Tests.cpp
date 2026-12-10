// R36 (docs/ui/save-design.md; bug B-5): a session restored in a user bank is shown unchanged in its slot only if its
// sound is what that slot holds. When the session's bank has been read, a session that came back unchanged and linked
// to a slot is compared with the slot's stored program; if they differ, only the changed mark is set (slot, name and
// bank stay as restored). Parameters a program stores count, within 2^-16 of the larger magnitude of the range ends;
// names and parameters a program does not store do not.
//
// Every case restores the session on a host thread (the bank is then pending) and drives the message-thread poll that
// reads the bank, as a host and the plugin's timer do.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "PresetTestHelpers.h"
#include "../support/UserBank.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
constexpr int kR36Slot = 5;

juce::File r36BankFile (PresetRig& rig) { return (rig.temp / "Banks").getChildFile ("R36.vsbank"); }

/** A user bank file (a copy of the factory bank) with slot kR36Slot holding a random sound stored by Save, shown, and
    that slot selected: unchanged and linked to it. `beforeStore` may adjust the sound before it is stored. */
juce::File r36Setup (PresetRig& rig, unsigned seed = 36, const std::function<void()>& beforeStore = {})
{
    auto& pm = rig.presets();
    const auto f = r36BankFile (rig);
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, f, "R36 Bank").isEmpty());
    rig.setAll (randomProgram (rig.schema(), seed).values);
    if (beforeStore)
        beforeStore();
    REQUIRE (pm.storeInBank (kR36Slot, "Five").isEmpty());
    REQUIRE (pm.selectProgram (kR36Slot));
    REQUIRE_FALSE (pm.isModified());
    REQUIRE_FALSE (pm.isDetached());
    return f;
}

juce::MemoryBlock r36Session (PresetRig& rig)
{
    juce::MemoryBlock mb;
    rig.proc.getStateInformation (mb);
    return mb;
}

Bank r36Read (PresetRig& rig, const juce::File& f)
{
    std::string data;
    REQUIRE (readPresetFile (f, rig.schema().instrument().fileCap(), true, data).isEmpty());
    auto parsed = parseBank (rig.schema(), data);
    REQUIRE (parsed.ok);
    return parsed.value;
}

void r36WriteText (const juce::File& f, const std::string& text) { REQUIRE (f.replaceWithData (text.data(), text.size())); }

/** The bank file rewritten directly (as another program or another plugin instance would): `edit` changes the bank. */
void r36Rewrite (PresetRig& rig, const juce::File& f, const std::function<void (Bank&)>& edit)
{
    auto b = r36Read (rig, f);
    edit (b);
    r36WriteText (f, toJson (rig.schema(), b));
}

/** The session with `edit` applied to its state tree. */
juce::MemoryBlock r36EditSession (const juce::MemoryBlock& mb, const std::function<void (juce::ValueTree&)>& edit)
{
    const auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), static_cast<int> (mb.getSize()));
    REQUIRE (xml != nullptr);
    auto tree = juce::ValueTree::fromXml (*xml);
    edit (tree);
    const auto out = tree.createXml();
    REQUIRE (out != nullptr);
    juce::MemoryBlock result;
    juce::AudioProcessor::copyXmlToBinary (*out, result);
    return result;
}

juce::ValueTree r36ParamNode (juce::ValueTree& tree, const juce::String& id)
{
    // One return after the search: MSVC calls a `return` straight after FAIL unreachable (C4702), Clang and GCC need it.
    juce::ValueTree found;
    for (int c = 0; c < tree.getNumChildren() && ! found.isValid(); ++c)
        if (auto child = tree.getChild (c); child.hasType ("PARAM") && child.getProperty ("id").toString() == id)
            found = child;
    if (! found.isValid())
        FAIL ("no PARAM node for " << id);
    return found;
}

/** Another sound replaces the current one first (so the restore really restores), then the session is restored on a
    host thread (its bank is pending) and the poll reads the bank. */
void r36Reopen (PresetRig& rig, const juce::MemoryBlock& session)
{
    auto& pm = rig.presets();
    pm.showFactoryBankFirstProgram();
    std::thread host ([&rig, &session] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
    host.join();
    REQUIRE (pm.bankStatus() == BankStatus::Pending);
    pm.pollRequests();
    REQUIRE (pm.bankStatus() == BankStatus::User);
}

void r36CheckLinked (PresetRig& rig, const juce::File& f)
{
    auto& pm = rig.presets();
    CHECK (pm.bankFile() == f);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == kR36Slot);
    CHECK (pm.currentName() == "Five");
}

/** The first parameter a program stores that matches `want` (discrete with at least two steps, or continuous). */
int r36PickParam (const Schema& schema, bool discrete)
{
    for (int i = 0; i < schema.numParams(); ++i)
    {
        const auto& s = schema.spec (i);
        if (! schema.isExcluded (i) && s.discrete == discrete && s.hi - s.lo >= 2.0f)
            return i;
    }
    return -1;
}

/** `v` moved by `delta`, inside [lo, hi] (the other way when it would leave the range). */
float r36Move (const ParamSpec& s, float v, double delta)
{
    const double up = static_cast<double> (v) + delta;
    return static_cast<float> (up <= static_cast<double> (s.hi) ? up : static_cast<double> (v) - delta);
}

double r36Bound (const ParamSpec& s) { return std::ldexp (1.0, -16) * std::max (std::abs (static_cast<double> (s.lo)), std::abs (static_cast<double> (s.hi))); }
} // namespace

// Fails without the fix (B-5): the bank's arrival only linked the restored program to the rewritten slot, keeping the
// session's "unchanged" flag, so a song reopened over a rewritten slot showed no mark.
TEST_CASE ("R36: a slot rewritten after the session was saved reopens marked changed, still linked, with the session's name",
           "[presets][save-rules][r36]")
{
    PresetRig rig;
    const auto f = r36Setup (rig);
    const auto session = r36Session (rig);

    SECTION ("rewritten directly in the file")
    {
        const auto other = randomProgram (rig.schema(), 99).values;
        r36Rewrite (rig, f, [&] (Bank& b) {
            for (int i = 0; i < rig.schema().numParams(); ++i)
                if (! rig.schema().isExcluded (i))
                    b.programs[static_cast<size_t> (kR36Slot)].values[static_cast<size_t> (i)] = other[static_cast<size_t> (i)];
        });
    }
    SECTION ("stored there by another instance of the plugin")
    {
        PresetRig second;
        second.presets().setLocations ({ rig.temp.dir });
        REQUIRE (second.presets().loadBankFile (f).isEmpty());
        second.setAll (randomProgram (second.schema(), 77).values);
        REQUIRE (second.presets().storeInBank (kR36Slot, "Five").isEmpty());
    }
    r36Reopen (rig, session);
    CHECK (rig.presets().isModified());
    r36CheckLinked (rig, f);
    CHECK (rig.presets().programName (kR36Slot) == "Five"); // the slot's stored name: names do not count
}

// Each section fails with a comparison that marks too much: one that ignores which slot is linked (a different slot),
// counts names (the rename), counts parameters a program does not store (master volume), compares bit for bit instead of
// within the bound (last-digit steps, T-23), or treats a parameter missing from the file as different.
TEST_CASE ("R36: no mark when the slot still holds the session's sound", "[presets][save-rules][r36]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const int missing = schema.indexOf ("key.split_point");
    REQUIRE (missing >= 0);
    REQUIRE_FALSE (schema.isExcluded (missing));
    // The parameter that one section removes from the file is at its default in the slot and in the session.
    const auto f = r36Setup (rig, 36, [&] { rig.set (schema.spec (missing).id, schema.spec (missing).def); });
    auto session = r36Session (rig);

    SECTION ("the slot untouched") {}
    SECTION ("a different slot rewritten")
    {
        r36Rewrite (rig, f, [&] (Bank& b) { b.programs[static_cast<size_t> (kR36Slot + 1)] = randomProgram (schema, 5, "Six"); });
    }
    SECTION ("the slot only renamed")
    {
        REQUIRE (pm.renameProgram (kR36Slot, "Renamed Five").isEmpty());
        REQUIRE (pm.currentName() == "Renamed Five");
        session = r36Session (rig); // a renamed slot renames the linked program: the session holds the new name
        r36Rewrite (rig, f, [] (Bank& b) {
            auto& m = b.programs[static_cast<size_t> (kR36Slot)].meta;
            m.name = "Renamed Again";
            m.category = "Other";
            m.author = "Someone Else";
        });
    }
    SECTION ("a parameter that programs do not store changed in the session")
    {
        const int vol = schema.indexOf ("master.volume");
        REQUIRE (vol >= 0);
        REQUIRE (schema.isExcluded (vol));
        const auto& s = schema.spec (vol);
        rig.set (s.id, r36Move (s, rig.get (s.id), 0.25 * static_cast<double> (s.hi - s.lo)));
        REQUIRE_FALSE (pm.isModified());
        session = r36Session (rig);
    }
    SECTION ("the slot's values a few last-digit steps apart, within the bound")
    {
        r36Rewrite (rig, f, [&] (Bank& b) {
            auto& v = b.programs[static_cast<size_t> (kR36Slot)].values;
            int moved = 0;
            for (int i = 0; i < schema.numParams(); ++i)
            {
                const auto& s = schema.spec (i);
                auto& x = v[static_cast<size_t> (i)];
                if (s.discrete || schema.isExcluded (i))
                    continue;
                float y = x;
                for (int k = 0; k < 4; ++k)
                    y = std::nextafter (y, s.hi);
                if (y > s.hi || ! (static_cast<double> (std::abs (y - x)) <= r36Bound (s)))
                    continue;
                x = y;
                ++moved;
            }
            REQUIRE (moved > 10);
        });
    }
    SECTION ("the session's values a few last-digit steps apart, within the bound")
    {
        session = r36EditSession (session, [&] (juce::ValueTree& t) {
            for (int i = 0; i < schema.numParams(); ++i)
            {
                const auto& s = schema.spec (i);
                if (s.discrete || schema.isExcluded (i))
                    continue;
                auto node = r36ParamNode (t, s.id);
                const auto x = static_cast<float> (static_cast<double> (node.getProperty ("value")));
                float y = x;
                for (int k = 0; k < 4; ++k)
                    y = std::nextafter (y, s.lo);
                if (y >= s.lo && static_cast<double> (std::abs (y - x)) <= r36Bound (s))
                    node.setProperty ("value", static_cast<double> (y), nullptr);
            }
        });
    }
    SECTION ("the bank file lacks a parameter the schema has (its default on both sides)")
    {
        auto text = toJson (schema, r36Read (rig, f));
        const std::string key = "\"" + schema.spec (missing).id.toStdString() + "\":";
        std::string kept;
        int dropped = 0;
        for (size_t start = 0; start < text.size();)
        {
            const auto end = text.find ('\n', start);
            const auto line = text.substr (start, end == std::string::npos ? std::string::npos : end - start + 1);
            if (line.find (key) == std::string::npos)
                kept += line;
            else
                ++dropped;
            start = end == std::string::npos ? text.size() : end + 1;
        }
        REQUIRE (dropped == pm.bankSize());
        r36WriteText (f, kept);
        REQUIRE (feq (r36Read (rig, f).programs[static_cast<size_t> (kR36Slot)].values[static_cast<size_t> (missing)], schema.spec (missing).def));
    }
    r36Reopen (rig, session);
    CHECK_FALSE (pm.isModified());
    CHECK (pm.bankFile() == f);
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == kR36Slot);
}

// Fails without the fix (B-5) as the first case does; also fails with a bound wider than one step of a stepped parameter
// or wider than 2^-13 of the range's larger end (eight times R36's bound).
TEST_CASE ("R36: one step of a stepped parameter, or a continuous value clearly beyond the bound, gives the mark", "[presets][save-rules][r36]")
{
    PresetRig rig;
    const auto& schema = rig.schema();
    const auto f = r36Setup (rig);
    const auto session = r36Session (rig);
    const bool discrete = GENERATE (true, false);
    const int i = r36PickParam (schema, discrete);
    REQUIRE (i >= 0);
    const auto& s = schema.spec (i);
    INFO ((discrete ? "stepped " : "continuous ") << s.id);
    r36Rewrite (rig, f, [&] (Bank& b) {
        auto& x = b.programs[static_cast<size_t> (kR36Slot)].values[static_cast<size_t> (i)];
        x = r36Move (s, x, discrete ? 1.0 : 8.0 * r36Bound (s));
    });
    r36Reopen (rig, session);
    CHECK (rig.presets().isModified());
    r36CheckLinked (rig, f);
}

// "Saved with its mark" fails with a comparison that clears the mark when the sound equals the slot (here the edit was
// undone, so it does). The factory section fails if the comparison were extended to factory sessions (R9: the slot's
// name decides there); the detached one fails without the "not detached" condition: a detached session's index is 0,
// and slot 0 holds another sound.
TEST_CASE ("R36: a marked session keeps its mark; factory and detached sessions are not compared", "[presets][save-rules][r36]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const int cont = r36PickParam (schema, false);
    REQUIRE (cont >= 0);
    const auto& s = schema.spec (cont);

    SECTION ("saved with its mark, the edit undone")
    {
        const auto f = r36Setup (rig);
        const float was = rig.get (s.id);
        rig.set (s.id, r36Move (s, was, 0.1 * static_cast<double> (s.hi - s.lo)));
        rig.set (s.id, was);
        REQUIRE (pm.isModified());
        r36Reopen (rig, r36Session (rig));
        CHECK (pm.isModified());
        r36CheckLinked (rig, f);
    }
    SECTION ("in the factory bank, the session's sound differing from the slot")
    {
        REQUIRE (pm.selectProgram (3));
        const auto session = r36EditSession (r36Session (rig), [&] (juce::ValueTree& t) {
            auto node = r36ParamNode (t, s.id);
            node.setProperty ("value", static_cast<double> (r36Move (s, static_cast<float> (static_cast<double> (node.getProperty ("value"))), 0.2 * static_cast<double> (s.hi - s.lo))), nullptr);
        });
        pm.selectProgram (9);
        std::thread host ([&rig, &session] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
        pm.pollRequests();
        CHECK (pm.isFactoryBank());
        CHECK (pm.linkedIndex() == 3);
        CHECK_FALSE (pm.isDetached());
        CHECK_FALSE (pm.isModified());
    }
    SECTION ("detached in a user bank (a program file loaded there)")
    {
        const auto f = r36Setup (rig);
        rig.setAll (randomProgram (schema, 4242).values);
        const auto prog = rig.temp / "Loose.vsprog";
        REQUIRE (pm.saveProgramFile (prog, "Loose").isEmpty());
        REQUIRE (pm.selectProgram (kR36Slot));
        REQUIRE (pm.loadProgramFile (prog).isEmpty());
        REQUIRE (pm.isDetached());
        REQUIRE_FALSE (pm.isModified());
        r36Reopen (rig, r36Session (rig));
        CHECK (pm.bankFile() == f);
        CHECK (pm.isDetached());
        CHECK_FALSE (pm.isModified());
    }
}

// R36's "never marks an untouched song", over every slot of a user bank made from the factory bank: fails if any
// parameter of any factory program does not come back within the bound after select, save and restore.
TEST_CASE ("R36: every slot of a copy of the factory bank reopens unchanged", "[presets][save-rules][r36]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto f = r36BankFile (rig);
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, f, "Factory Copy").isEmpty());
    for (int slot = 0; slot < pm.bankSize(); ++slot)
    {
        INFO ("slot " << slot);
        REQUIRE (pm.selectProgram (slot));
        const auto session = r36Session (rig);
        r36Reopen (rig, session);
        CHECK_FALSE (pm.isModified());
        CHECK (pm.linkedIndex() == slot);
    }
}

// The 0.10.0 fixtures: s5 (in the user bank, slot index 10, unchanged) stays unchanged once its bank is read, and s6
// (the same, edited) stays changed. s5 fails with a comparison that marks the last-digit differences of an old file or
// counts the slot's rename; s6 fails if the bank's arrival clears a saved mark.
TEST_CASE ("R36: the 0.10.0 user-bank sessions keep their marks once the bank is read (Vintage)", "[presets][save-rules][r36]")
{
    const auto dir = juce::File (VS_FIXTURE_DIR).getChildFile ("release-0.10.0").getChildFile ("vintage");
    const auto [file, modified] = GENERATE (table<const char*, bool> ({ { "session_s5_user_bank.state", false }, { "session_s6_user_bank_edited.state", true } }));
    INFO (file);
    PresetRig rig;
    auto& pm = rig.presets();
    const auto banks = pm.getLocations().banks();
    REQUIRE (banks.createDirectory());
    REQUIRE (dir.getChildFile ("user_bank.vsbank").copyFileTo (banks.getChildFile ("user_bank.vsbank")));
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
