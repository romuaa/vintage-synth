// Independent review of R35 (docs/ui/save-design.md; bug B-12). Cases the author's tests do not reach: the outer apply's
// only differing parameter is the one being written, a tone file or a bank file as the outer action, R34 and R25 together
// with R35, other nested actions (New blank program, a program file, a session without preset info, a session that is
// refused), and two defects that the fix leaves (hidden: a replacement made from the host's gesture-begin report of a
// write; a bank switch nested in an apply). One thread; the host thread that queues a request is joined before the apply.

#include <catch2/catch_test_macros.hpp>

#include "PresetTestHelpers.h"
#include "../support/UserBank.h"

#include <cstring>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

using namespace vs;
using namespace vs::presets;
using namespace vs::ptest;

namespace
{
/** Runs `during` once, from the `at`-th parameter value report (or gesture-begin report) the host gets. */
struct ReviewNth final : juce::AudioProcessorListener
{
    juce::AudioProcessor& proc;
    bool onGestureBegin = false;
    int count = 0;
    int at = 1;
    std::function<void()> during;
    explicit ReviewNth (juce::AudioProcessor& p, bool gestureBegin = false) : proc (p), onGestureBegin (gestureBegin) { proc.addListener (this); }
    ~ReviewNth() override { proc.removeListener (this); }
    void fire()
    {
        ++count;
        if (during && count == at)
            std::exchange (during, nullptr)();
    }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override
    {
        if (! onGestureBegin)
            fire();
    }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override
    {
        if (onGestureBegin)
            fire();
    }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};

std::vector<float> reviewSlotValues (PresetRig& rig, int slot)
{
    std::vector<float> v;
    for (int i = 0; i < rig.schema().numParams(); ++i)
        v.push_back (rig.presets().slotValue (slot, i));
    return v;
}

Program reviewSlotProgram (PresetRig& rig, int slot)
{
    Program p;
    p.meta = rig.presets().slotMeta (slot);
    p.values = reviewSlotValues (rig, slot);
    return p;
}

/** A user bank "Mine" shown, random programs "Slot N" in slots 2, 4, 6 and 8, slot 2 chosen. */
juce::File reviewUserBank (PresetRig& rig)
{
    auto& pm = rig.presets();
    const auto file = (rig.temp / "Banks").getChildFile ("Mine.vsbank");
    REQUIRE (vs::tsupport::adoptAsUserBank (pm, file, "Mine").isEmpty());
    for (const int slot : { 2, 4, 6, 8 })
    {
        rig.setAll (randomProgram (rig.schema(), 300u + static_cast<unsigned> (slot)).values);
        REQUIRE (pm.storeInBank (slot, "Slot " + juce::String (slot)).isEmpty());
    }
    REQUIRE (pm.selectProgram (2));
    return file;
}

/** The sound, name, slot and "unchanged" mark are program `slot`'s (of the bank shown), and nothing is left held. */
void reviewWhole (PresetRig& rig, int slot)
{
    auto& pm = rig.presets();
    INFO ("expected slot " << slot << "; linked " << pm.linkedIndex() << " named " << pm.currentName() << "; modified "
                           << (pm.isModified() ? "yes" : "no") << "; differing " << rig.differences (reviewSlotValues (rig, slot)).joinIntoString (" "));
    CHECK_FALSE (pm.isDetached());
    CHECK (pm.linkedIndex() == slot);
    CHECK (pm.currentName() == pm.programName (slot));
    CHECK (rig.differences (reviewSlotValues (rig, slot)).isEmpty());
    CHECK_FALSE (pm.isModified());
    CHECK (pm.getGate().holdDepth() == 0);
    CHECK_FALSE (pm.getGate().isHolding());
}

/** Counts how many reports `apply` gives the probe from the current state; `back` restores that state. */
int reviewWrites (ReviewNth& probe, const std::function<void()>& apply, const std::function<void()>& back)
{
    probe.count = 0;
    apply();
    const int n = probe.count;
    back();
    probe.count = 0;
    return n;
}
} // namespace

TEST_CASE ("R35 review: the outer apply's only differing parameter is the one the nested choice comes from", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    // Slot 4 becomes slot 2 with one parameter changed: choosing 4 from 2 writes exactly one parameter.
    rig.setAll (reviewSlotValues (rig, 2));
    const int cutoff = rig.schema().indexOf ("lower.vcf.cutoff");
    REQUIRE (cutoff >= 0);
    const auto& spec = rig.schema().spec (cutoff);
    const float mid = 0.5f * (spec.lo + spec.hi);
    rig.set ("lower.vcf.cutoff", pm.slotValue (2, cutoff) > mid ? spec.lo + 0.25f * (spec.hi - spec.lo) : spec.lo + 0.75f * (spec.hi - spec.lo));
    REQUIRE (pm.storeInBank (4, "One off").isEmpty());
    REQUIRE (pm.selectProgram (2));
    ReviewNth probe (rig.proc);
    const int writes = reviewWrites (probe, [&pm] { REQUIRE (pm.selectProgram (4)); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    REQUIRE (writes == 1);
    SECTION ("another program")
    {
        probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        reviewWhole (rig, 6);
    }
    SECTION ("the program it started from (the nested apply writes only that parameter back)")
    {
        probe.during = [&rig] { rig.proc.setCurrentProgram (2); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        reviewWhole (rig, 2);
    }
    SECTION ("the same program (the nested apply writes nothing)")
    {
        probe.during = [&rig] { rig.proc.setCurrentProgram (4); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        reviewWhole (rig, 4);
    }
}

TEST_CASE ("R35 review: a program chosen from inside a tone file's apply wins", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    const auto toneFile = rig.temp.dir.getChildFile ("Four.vstone");
    REQUIRE (toneFile.replaceWithText (toJson (rig.schema(), toneOf (rig.schema(), reviewSlotProgram (rig, 4), 1))));
    ReviewNth probe (rig.proc);
    const int n = reviewWrites (probe, [&] { REQUIRE (pm.loadToneFile (toneFile, 1).isEmpty()); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    REQUIRE (n >= 3);
    SECTION ("first") { probe.at = 1; }
    SECTION ("middle") { probe.at = n / 2; }
    SECTION ("last") { probe.at = n; }
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    CHECK (pm.loadToneFile (toneFile, 1).isEmpty());
    REQUIRE (probe.during == nullptr);
    reviewWhole (rig, 6);
}

TEST_CASE ("R35 review: a program chosen from inside a bank file's apply of its first program wins in that bank", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    juce::MemoryBlock mineSession;
    rig.proc.getStateInformation (mineSession); // Mine, slot 2
    const auto other = (rig.temp / "Banks").getChildFile ("Other.vsbank");
    REQUIRE (pm.saveBankCopy (other, "Other").isEmpty()); // slots 2, 4, 6, 8 as in Mine
    REQUIRE (pm.selectProgram (6));                       // the bank file's first program differs from the sound
    ReviewNth probe (rig.proc);
    const int n = reviewWrites (probe, [&] { REQUIRE (pm.loadBankFile (other).isEmpty()); }, [&] { REQUIRE (pm.loadBankFile (other).isEmpty()); REQUIRE (pm.selectProgram (6)); });
    REQUIRE (n >= 3);
    probe.at = n / 2;
    SECTION ("a host program change")
    {
        probe.during = [&rig] { rig.proc.setCurrentProgram (8); };
        CHECK (pm.loadBankFile (other).isEmpty());
        REQUIRE (probe.during == nullptr);
        CHECK (pm.bankFile() == other);
        CHECK (pm.bankName() == "Other");
        reviewWhole (rig, 8);
    }
    SECTION ("a session restore: the session's bank and program, not the file's")
    {
        probe.during = [&rig, &mineSession] { rig.proc.setStateInformation (mineSession.getData(), static_cast<int> (mineSession.getSize())); };
        pm.loadBankFile (other); // its message is not asserted (see the review: it reports success)
        REQUIRE (probe.during == nullptr);
        CHECK (pm.bankStatus() == BankStatus::Pending);
        pm.pollRequests();
        CHECK (pm.bankStatus() == BankStatus::User);
        CHECK (pm.bankName() == "Mine");
        CHECK (pm.bankFile().getFileName() == "Mine.vsbank");
        reviewWhole (rig, 2);
    }
}

// R34 with R35: a session whose user bank is pending is restored from inside the poll's apply of a queued host request;
// a MIDI Program Change that arrived before the poll is not taken while the bank is pending, and the next poll applies
// it in the session's bank, after looking that bank up.
TEST_CASE ("R35 review: a pending session restored inside the poll's apply then the poll applies a waiting Program Change in that bank", "[presets][save-rules][r35][r34]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    REQUIRE (pm.selectProgram (8));
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session); // Mine, slot 8
    REQUIRE (pm.selectProgram (2));
    // A factory bank shown before the poll, so that slot 6 of the session's bank differs from slot 6 shown now.
    pm.setBank ({}, juce::File());
    REQUIRE (pm.selectProgram (2));
    ReviewNth probe (rig.proc);
    std::thread hostThread ([&rig] { rig.proc.setCurrentProgram (4); });
    hostThread.join();
    pm.getGate().postMidiProgram (6);
    probe.at = 2;
    probe.during = [&rig, &session] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); };
    pm.pollRequests();
    REQUIRE (probe.during == nullptr);
    CHECK (pm.bankStatus() == BankStatus::Pending);
    CHECK (pm.linkedIndex() == 8);
    CHECK (pm.currentName() == "Slot 8");
    CHECK (pm.getGate().hasMidiProgram()); // not taken while the session's bank is pending (R34)
    CHECK (pm.currentIndex() == 8);        // the queued request was taken and its apply stopped; nothing else queued
    pm.pollRequests();                     // looks the bank up, then applies the Program Change in it
    CHECK (pm.bankStatus() == BankStatus::User);
    CHECK_FALSE (pm.getGate().hasMidiProgram());
    reviewWhole (rig, 6);
    CHECK (pm.currentName() == "Slot 6");
}

// R25 with R35: a Save opened for the program before the stopped apply is refused; one opened afterwards saves the
// nested program's sound.
TEST_CASE ("R35 review: a save that names the program before a stopped apply is refused", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    const auto before = pm.programEpoch();
    const auto slot5 = reviewSlotValues (rig, 5);
    ReviewNth probe (rig.proc);
    probe.at = 3;
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    CHECK (pm.selectProgram (4));
    REQUIRE (probe.during == nullptr);
    reviewWhole (rig, 6);
    CHECK (pm.programEpoch() != before);
    CHECK (pm.storeInBank (5, "Too late", before) == kProgramChangedNothingSaved);
    CHECK (pm.programName (5) != "Too late");
    const auto slot5After = reviewSlotValues (rig, 5); // compared bit for bit (GCC rejects float ==)
    REQUIRE (slot5After.size() == slot5.size());
    CHECK (std::memcmp (slot5After.data(), slot5.data(), slot5.size() * sizeof (float)) == 0);
    REQUIRE (pm.storeInBank (5, "Now", pm.programEpoch()).isEmpty());
    CHECK (pm.programName (5) == "Now");
    CHECK (rig.differences (reviewSlotValues (rig, 5)).isEmpty());
    rig.set ("lower.vcf.cutoff", 0.37f); // an edit after the stop still counts
    CHECK (pm.isModified());
}

TEST_CASE ("R35 review: other nested replacements win and leave their own name and link and mark", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    ReviewNth probe (rig.proc);
    const int n = reviewWrites (probe, [&pm] { REQUIRE (pm.selectProgram (4)); }, [&pm] { REQUIRE (pm.selectProgram (2)); });
    REQUIRE (n >= 3);
    probe.at = n / 2;

    SECTION ("New blank program: the slot of the sound linked when it ran (the outer apply had not linked yet)")
    {
        probe.during = [&pm] { pm.initialise(); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        CHECK (pm.currentName() == "Init");
        CHECK_FALSE (pm.isDetached());
        CHECK (pm.linkedIndex() == 2);
        CHECK (pm.isModified());
        CHECK (rig.differences (makeInitProgram (rig.schema()).values).isEmpty());
        CHECK (pm.getGate().holdDepth() == 0);
    }
    SECTION ("a program file")
    {
        auto file = reviewSlotProgram (rig, 8);
        file.meta.name = "From a file";
        const auto f = rig.temp.dir.getChildFile ("Eight.vsprog");
        REQUIRE (f.replaceWithText (toJson (rig.schema(), file)));
        probe.during = [&pm, f] { REQUIRE (pm.loadProgramFile (f).isEmpty()); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        CHECK (pm.isDetached());
        CHECK (pm.currentName() == "From a file");
        CHECK_FALSE (pm.isModified());
        CHECK (rig.differences (file.values).isEmpty());
    }
    SECTION ("the editor's choice (it tells the host itself)")
    {
        probe.during = [&pm] { REQUIRE (pm.selectProgram (6)); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        reviewWhole (rig, 6);
    }
    SECTION ("a session saved before presets existed: its sound, detached, Untitled, modified")
    {
        REQUIRE (pm.selectProgram (8));
        const auto eight = reviewSlotValues (rig, 8);
        juce::MemoryBlock full;
        rig.proc.getStateInformation (full);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (full.getData(), static_cast<int> (full.getSize()));
        REQUIRE (xml != nullptr);
        auto tree = juce::ValueTree::fromXml (*xml);
        for (int c = tree.getNumChildren(); --c >= 0;)
            if (! tree.getChild (c).hasType ("PARAM")) // keep the parameters only
                tree.removeChild (c, nullptr);
        juce::MemoryBlock bare;
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), bare);
        REQUIRE (pm.selectProgram (2));
        probe.count = 0;
        probe.during = [&rig, &bare] { rig.proc.setStateInformation (bare.getData(), static_cast<int> (bare.getSize())); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        CHECK (pm.isDetached());
        CHECK (pm.currentName() == "Untitled");
        CHECK (pm.isModified());
        CHECK (rig.differences (eight).isEmpty()); // the restore shows the factory bank: compare with the values saved
        CHECK (pm.getGate().holdDepth() == 0);
    }
    SECTION ("a refused session replaces nothing: the outer program is applied whole")
    {
        const char junk[] = "not a session";
        probe.during = [&rig, &junk] { rig.proc.setStateInformation (junk, static_cast<int> (sizeof (junk))); };
        CHECK (pm.selectProgram (4));
        REQUIRE (probe.during == nullptr);
        reviewWhole (rig, 4);
    }
}

// Fixed in the B-12 fix round (was hidden as [r35-review-gesture-begin]). The host hears of each write twice: a gesture
// begins, then the value is reported. A replacement made from the gesture-begin report (still the same apply, same
// thread) was detected only after the outer apply had written its own value of that parameter over the nested program:
// the nested program was linked, unmodified, with one parameter of the outer program. Now the value is not written then.
TEST_CASE ("R35 review: a program chosen from the gesture-begin report of a write wins whole", "[presets][save-rules][r35]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    ReviewNth probe (rig.proc, true);
    probe.at = 2;
    probe.during = [&rig] { rig.proc.setCurrentProgram (6); };
    CHECK (pm.selectProgram (4));
    REQUIRE (probe.during == nullptr);
    reviewWhole (rig, 6);
}

// Hidden: documents an older defect outside R35's whole replacements (a bank switch replaces no sound, so it does not stop
// the apply). A bank switch that keeps a changed sound, made from inside an apply's report (only possible from a nested
// message loop), leaves the apply going on: it links its slot and name, read from the old bank, into the new bank (R34).
// Run it with the tag [r35-review-nested-bank-switch].
TEST_CASE ("R35 review: a bank switch from inside an apply's report leaves a program and slot of one bank", "[.][r35-review-nested-bank-switch]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    reviewUserBank (rig);
    rig.set ("lower.vcf.cutoff", 0.37f);
    REQUIRE (pm.isModified());
    ReviewNth probe (rig.proc);
    probe.at = 2;
    probe.during = [&pm] { pm.setBank ({}, juce::File()); };
    CHECK (pm.selectProgram (4));
    REQUIRE (probe.during == nullptr);
    INFO ("linked " << pm.linkedIndex() << " named " << pm.currentName() << " in " << pm.bankName());
    if (! pm.isDetached())
        CHECK (pm.currentName() == pm.programName (pm.linkedIndex()));
}
