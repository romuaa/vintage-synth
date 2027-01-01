// Second independent review of the User bank in the manager (docs/ui/user-bank-design.md, R41, R43 to R45;
// docs/architecture.md 6b.7 "Threads"): a bank taken into memory on a host's thread beside the message thread, and
// "Replace" compared with what the question named. A hidden test, with its own tag only, exposes an open defect.
#include "PresetTestHelpers.h"

#include "../support/UserBankScript.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <thread>
#include <utility>

using namespace vs::ptest;
namespace ub = vs::tsupport::userbank;
using vs::presets::PresetManager;
using vs::presets::Program;
using vs::presets::StoreOver;
using vs::presets::UserBankState;

namespace
{
constexpr auto kPatience = std::chrono::seconds (20);

/** A manager with tables, on the rig's processor. `onParse` runs once, on the thread whose parse of a table comes next
    after `armed` was set: while a file is being read, after its stamp and the bank's generations were taken. */
struct TableRig
{
    PresetRig rig;
    std::atomic<bool> armed { false };
    std::function<void()> onParse;
    std::unique_ptr<PresetManager> pm;
    juce::File file;

    TableRig()
    {
        auto instrument = tableTestInstrument();
        instrument.validateTable = [this, plain = instrument.validateTable] (const std::vector<std::string>& lines)
        {
            if (armed.exchange (false))
                onParse();
            return plain (lines);
        };
        const auto schema = vs::presets::Schema::fromProcessor (rig.proc, { "lower.", "upper." },
                                                                { "master.volume", "master.limiter", "master.limiter.ceiling" }, instrument);
        REQUIRE (schema.isValid());
        pm = std::make_unique<PresetManager> (rig.proc.getState(), schema, vs::presets::makeInitBank (schema), rig.presets().getGate(),
                                              vs::presets::Locations { rig.temp.dir });
        file = pm->userBankFile();
    }

    Program withTable (const juce::String& name, const std::string& line) const
    {
        auto p = vs::presets::makeInitProgram (pm->getSchema());
        p.meta.name = name;
        p.data = { { line }, {} };
        return p;
    }
};

/** Whether another thread can take both locks of the manager now. */
bool locksAreFree (PresetManager& pm)
{
    bool free = false;
    std::thread ([&]
    {
        if (pm.writerLock().tryEnter())
        {
            pm.writerLock().exit();
            free = true;
        }
    }).join();
    auto names = std::make_shared<std::promise<void>>();
    auto done = names->get_future();
    std::thread reader ([&pm, names] { juce::ignoreUnused (pm.currentName()); names->set_value(); }); // takes `lock`
    const bool read = done.wait_for (std::chrono::seconds (2)) == std::future_status::ready;
    if (read)
        reader.join();
    else
        reader.detach(); // it ends when the lock is let go
    return free && read;
}
} // namespace

// The generations are copied before the file is read: what an older read found never replaces a newer store.
TEST_CASE ("User bank review 2: a refresh that began before a store does not undo it in memory", "[presets][user-bank][review]")
{
    TableRig t;
    auto& pm = *t.pm;
    const auto& schema = pm.getSchema();
    ub::writeSlot (schema, t.file, 4, t.withTable ("Four", "ok four"));
    REQUIRE (pm.showUser() == juce::String());
    ub::writeSlot (schema, t.file, 5, t.withTable ("Five", "ok five"));

    int slot = 9;
    juce::String stored = "not run";
    t.onParse = [&] { stored = pm.storeInUser (slot, "Mine"); };
    t.armed = true;
    pm.refreshUserBank(); // reads the file without "Mine", which is stored before that read is taken in
    REQUIRE (stored == juce::String());
    REQUIRE (slot == 9);
    CHECK (pm.userSlotMeta (9).name == "Mine");
    CHECK (pm.programName (9) == "Mine");
    CHECK (pm.programName (5) == "Five");
    CHECK (pm.linkedIndex() == 9);
    CHECK_FALSE (pm.isModified());
}

// The same with the older read on a host's thread, by a rename that is refused.
TEST_CASE ("User bank review 2: a host's refused rename does not undo a store made while it read", "[presets][user-bank][review]")
{
    TableRig t;
    auto& pm = *t.pm;
    const auto& schema = pm.getSchema();
    ub::writeSlot (schema, t.file, 4, t.withTable ("Four", "ok four"));
    REQUIRE (pm.showUser() == juce::String());
    ub::writeSlot (schema, t.file, 4, t.withTable ("Theirs", "ok theirs"));

    std::promise<void> reading, goOn;
    auto isReading = reading.get_future();
    auto mayGoOn = goOn.get_future();
    t.onParse = [&]
    {
        reading.set_value();
        mayGoOn.wait_for (kPatience);
    };
    t.armed = true;
    juce::String renamed;
    std::thread host ([&] { renamed = pm.renameProgram (4, "Renamed"); });
    const bool began = isReading.wait_for (kPatience) == std::future_status::ready;
    int slot = 9;
    const auto stored = pm.storeInUser (slot, "Mine");
    goOn.set_value();
    host.join();
    REQUIRE (began);
    REQUIRE (stored == juce::String());
    CHECK (renamed == vs::presets::kRenameSlotHoldsAnother);
    CHECK (pm.programName (9) == "Mine");
    CHECK (pm.userSlotMeta (9).name == "Mine");
    CHECK (pm.programName (4) == "Theirs");
    CHECK_FALSE (pm.isModified());
    CHECK (ub::bankIn (schema, t.file).programs[4].meta.name == "Theirs");
    CHECK (ub::bankIn (schema, t.file).programs[9].meta.name == "Mine");
}

// 6b.7 "Threads", R34: a refused rename on a host's thread waits for nothing but `lock`, and tells the host with none held.
TEST_CASE ("User bank review 2: a host's refused rename needs no writer lock and tells the host with no lock held", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const bool inUser = GENERATE (true, false);
    const auto file = inUser ? ub::userFile (rig) : ub::bankFileNamed (rig, "Live");
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.3f));
    REQUIRE (pm.loadBankFile (file) == juce::String());
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Night Bus", 0.9f));

    SECTION ("while the message thread holds the writer lock")
    {
        std::promise<void> ended;
        auto end = ended.get_future();
        bool inTime = false;
        std::thread host;
        {
            const juce::ScopedLock w (pm.writerLock());
            host = std::thread ([&] { rig.proc.changeProgramName (6, "Slow Pad"); ended.set_value(); });
            inTime = end.wait_for (std::chrono::seconds (5)) == std::future_status::ready;
        }
        host.join();
        CHECK (inTime);
    }
    SECTION ("the host's notification")
    {
        struct Listener final : juce::AudioProcessorListener
        {
            PresetManager& manager;
            int told = 0, toldLocked = 0;
            juce::String name;
            explicit Listener (PresetManager& m) : manager (m) {}
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override
            {
                ++told;
                toldLocked += locksAreFree (manager) ? 0 : 1;
                name = manager.programName (6);
            }
        } listener (pm);
        rig.proc.addListener (&listener);
        ub::onHostThread ([&] { rig.proc.changeProgramName (6, "Slow Pad"); });
        rig.proc.removeListener (&listener);
        CHECK (listener.told == 1);
        CHECK (listener.toldLocked == 0);
        CHECK (listener.name == "Night Bus"); // what the host reads when it asks again
    }
    CHECK (pm.programName (6) == "Night Bus");
    CHECK (ub::bankIn (schema, file).programs[6].meta.name == "Night Bus");
}

// R14, R41 on an instrument with tables: the table is part of the sound the question named.
TEST_CASE ("User bank review 2: Replace compares the table of the program the question named", "[presets][user-bank][review]")
{
    TableRig t;
    auto& pm = *t.pm;
    const auto& schema = pm.getSchema();
    ub::writeSlot (schema, t.file, 4, t.withTable ("Four", "ok four"));
    REQUIRE (pm.showUser() == juce::String());
    const auto asked = pm.userSlotProgram (4);
    REQUIRE (asked.has_value());

    SECTION ("another table under the same name and parameters is another program")
    {
        ub::writeSlot (schema, t.file, 4, t.withTable ("Four", "ok other"));
        if (GENERATE (true, false))
            pm.refreshUserBank();
        const auto bytes = readText (t.file);
        CHECK (pm.replaceInUser (4, asked, "Mine") == vs::presets::kSlotHoldsAnother);
        CHECK (pm.storeInBank (4, "Mine", {}, StoreOver::Shown, asked) == vs::presets::kSlotHoldsAnother);
        CHECK (readText (t.file) == bytes);
    }
    SECTION ("the same table written differently is the same program")
    {
        ub::writeSlot (schema, t.file, 4, t.withTable ("Four", "ok four  "));
        CHECK (pm.replaceInUser (4, asked, "Mine") == juce::String());
        CHECK (ub::bankIn (schema, t.file).programs[4].meta.name == "Mine");
    }
    SECTION ("a slot emptied meanwhile is written; one filled after an \"empty\" answer is not")
    {
        const auto empty = pm.userSlotProgram (7);
        ub::writeSlot (schema, t.file, 4, vs::presets::makeInitProgram (schema));
        ub::writeSlot (schema, t.file, 7, t.withTable ("Seven", "ok seven"));
        CHECK (pm.replaceInUser (7, empty, "Mine") == vs::presets::kSlotHoldsAnother);
        CHECK (pm.replaceInUser (4, asked, "Mine") == juce::String());
        CHECK (ub::bankIn (schema, t.file).programs[7].meta.name == "Seven");
    }
}

// Everything that can run beside a host's renames, for a short while; then memory must be able to follow the file.
// (Most useful under the thread sanitizer.)
TEST_CASE ("User bank review 2: after renames beside stores, refreshes and applies, memory follows the file", "[presets][user-bank][review]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    for (int i = 0; i < 8; ++i)
        ub::writeSlot (schema, file, i, ub::programNamed (schema, "P" + juce::String (i), 0.1f * static_cast<float> (i + 1)));
    REQUIRE (pm.showUser() == juce::String());

    std::atomic<bool> stop { false };
    std::atomic<int> renames { 0 };
    std::thread host ([&]
    {
        for (int k = 0; ! stop.load(); ++k)
        {
            rig.proc.changeProgramName (k % 8, "H" + juce::String (k));
            juce::ignoreUnused (rig.proc.getProgramName (k % 8));
            ++renames;
            std::this_thread::sleep_for (std::chrono::microseconds (200)); // the locks are not fair: let the other thread in
        }
    });
    PresetRig other; // another instance on the same folder
    other.presets().setLocations ({ rig.temp.dir });
    for (int k = 0; k < 60; ++k)
    {
        juce::ignoreUnused (other.presets().storeInBankFile (file, k % 8, "O" + juce::String (k)));
        pm.refreshUserBank();
        juce::ignoreUnused (pm.selectProgram ((k + 3) % 8));
        int slot = -1;
        if (k % 10 == 0)
            juce::ignoreUnused (pm.storeInUser (slot, "S" + juce::String (k)));
        juce::ignoreUnused (pm.checkSaveInPlace());
    }
    stop = true;
    host.join();
    CHECK (renames.load() > 0);
    pm.refreshUserBank();
    REQUIRE (pm.userBankState() == UserBankState::Ready);
    const auto now = ub::bankIn (schema, file);
    for (int i = 0; i < pm.bankSize(); ++i)
    {
        INFO ("slot " << i);
        CHECK (pm.programName (i) == now.programs[static_cast<size_t> (i)].meta.name);
        CHECK (pm.userSlotMeta (i).name == now.programs[static_cast<size_t> (i)].meta.name);
    }
}

// ---- Open findings -----------------------------------------------------------------------------------------------------

// R44: "An unchanged current program that differs from its slot is marked changed." The bank is taken in on a host's
// thread while the message thread applies the slot's old program: the apply links that program as unchanged, and no later
// refresh finds a difference to mark.
TEST_CASE ("User bank review 2-1: a slot replaced in memory while its old program is applied marks that program changed", "[.f12-review2-1]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.3f));
    REQUIRE (pm.showUser() == juce::String());

    struct DuringApply final : juce::AudioProcessorParameter::Listener
    {
        std::function<void()> once;
        void parameterValueChanged (int, float) override
        {
            if (const auto f = std::exchange (once, {}))
                f();
        }
        void parameterGestureChanged (int, bool) override {}
    } during;
    bool ran = false;
    during.once = [&]
    {
        ran = true;
        ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Night Bus", 0.9f));
        ub::onHostThread ([&] { rig.proc.changeProgramName (6, "Slow Pad"); });
    };
    auto* param = rig.proc.getState().getParameter (schema.spec (ub::someParam (schema)).id);
    param->addListener (&during);
    REQUIRE (pm.selectProgram (6));
    param->removeListener (&during);
    REQUIRE (ran);
    REQUIRE (pm.programName (6) == "Night Bus");
    REQUIRE (pm.currentName() == "Old Pad");
    pm.refreshUserBank();
    CHECK (pm.isModified());
}

// "While User is shown, `bank` holds the same programs" (PresetManager.h). showUser copies the User bank, then waits for
// `writer`; a host's refused rename takes a newer file in between. The older copy is shown, and since takeIn compares the
// file with the User bank held, not with the bank shown, neither a refresh nor a rename ever corrects it.
TEST_CASE ("User bank review 2-2: the bank shown follows the file after showUser beside a host's refused rename", "[.f12-review2-2]")
{
    PresetRig rig;
    auto& pm = rig.presets();
    const auto& schema = rig.schema();
    const auto file = ub::userFile (rig);
    ub::writeSlot (schema, file, 6, ub::programNamed (schema, "Old Pad", 0.3f));
    REQUIRE (pm.showUser() == juce::String());
    const auto newer = ub::programNamed (schema, "Night Bus", 0.9f);

    std::promise<void> held;
    auto isHeld = held.get_future();
    std::thread host ([&]
    {
        const juce::ScopedLock w (pm.writerLock()); // showUser stops before it switches the bank
        held.set_value();
        std::this_thread::sleep_for (std::chrono::milliseconds (400));
        auto b = vs::presets::makeInitBank (schema);
        b.programs[6] = newer;
        const auto text = vs::presets::toJson (schema, b);
        file.replaceWithData (text.data(), text.size());
        rig.proc.changeProgramName (6, "Slow Pad");
    });
    isHeld.wait();
    const auto shown = pm.showUser();
    host.join();
    REQUIRE (shown == juce::String());
    REQUIRE (pm.userSlotMeta (6).name == "Night Bus");
    pm.refreshUserBank();
    CHECK (pm.programName (6) == "Night Bus");
    juce::ignoreUnused (pm.renameProgram (6, "Slow Pad")); // refused at most once: it shows what the slot holds
    CHECK (pm.renameProgram (6, "Slow Pad") == juce::String());
}
