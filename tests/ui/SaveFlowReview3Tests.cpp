// Third independent review of B-2 step 2 (the editor's save flow): R25 and R26 made exact, message labels, errors
// that close with the editor (docs/ui/save-design.md, "Added on 2026-12-08 after the second review").

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../preset_unit/PresetTestHelpers.h"
#include "../support/UserBank.h"
#include "../support/ui/SaveWindowStates.h"
#include "common/ui/SaveWindow.h"
#include "common/ui/models/SaveModel.h"
#include "common/ui/pages/BrowserPage.h"

#include <atomic>
#include <thread>

using namespace vs;
using namespace vs::itest;
using namespace vs::ptest;
namespace m = vs::ui::model;

namespace
{
constexpr int kBrowserPage = 6;

struct Rig3 : EditorRig
{
    TempDir temp;
    Rig3()
    {
        proc.getPresets().setLocations ({ temp.dir });
        proc.getPresets().getGate().setTimeouts (0, 0);
        show();
    }
    void show()
    {
        editor->setVisible (true);
        editor->selectPage (kBrowserPage, 0);
        tick();
    }
    presets::PresetManager& pm() { return proc.getPresets(); }
    ui::EditorFrame& frame() { return editor->getFrame(); }
    presets::PresetBar& bar() { return editor->getBar(); }
    ui::BrowserPage& page() { return editor->getBrowserPage(); }
    juce::File makeUserBank (const juce::String& name, const juce::String& fileName)
    {
        const auto file = pm().getLocations().banks().getChildFile (fileName);
        REQUIRE (vs::tsupport::adoptAsUserBank (pm(), file, name).isEmpty());
        REQUIRE (pm().selectProgram (0));
        return file;
    }
};

struct Flush3 : juce::ModalComponentManager
{
    static void run()
    {
        // No cast: the singleton is a ModalComponentManager, not this type (a downcast to it is undefined behaviour,
        // rejected by UBSan's vptr check). &Flush3::handleAsyncUpdate names the protected member through this class, which
        // the language allows here; its type is void (ModalComponentManager::*)(), called on the real object.
        auto* manager = juce::ModalComponentManager::getInstance();
        (manager->*(&Flush3::handleAsyncUpdate))();
    }
};

float slotCutoff (const juce::File& bankFile, int slot)
{
    PresetRig other;
    REQUIRE (other.presets().loadBankFile (bankFile).isEmpty());
    REQUIRE (other.presets().selectProgram (slot));
    return other.get ("lower.vcf.cutoff");
}

bool nearTo (float a, float b) { return std::abs (a - b) < 0.01f; }
} // namespace

TEST_CASE ("Review 3: Save in place refused at the capture shows NOT SAVED in the help row, no error window, nothing written", "[ui][save][stale][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig3 rig; // the editor's own handlers
    auto& pm = rig.pm();
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.11f);
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);
    REQUIRE (pm.selectProgram (5));
    rig.set ("lower.vcf.cutoff", 0.77f);
    const auto before = slotCutoff (file, 5);
    bool fired = false;
    pm.setBeforeCaptureHookForTest ([&] {
        if (fired)
            return;
        fired = true;
        std::thread host ([&] { rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
        host.join();
    });
    rig.bar().getActions().save (rig.bar().getSaveButton());
    pm.setBeforeCaptureHookForTest ({});
    REQUIRE (fired);
    auto* mcm = juce::ModalComponentManager::getInstance();
    CHECK (mcm->getNumModalComponents() == 0);
    auto& line = rig.frame().getHelpLine();
    CHECK (line.isMessage());
    CHECK (line.getLabel() == "NOT SAVED");
    CHECK (line.getText() == m::kProgramChanged);
    CHECK (nearTo (slotCutoff (file, 5), before));
    Flush3::run();
}

TEST_CASE ("Review 3: two error windows close with the editor; the next editor is not blocked", "[ui][save][default]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig3 rig;
    auto* mcm = juce::ModalComponentManager::getInstance();
    REQUIRE (mcm->getNumModalComponents() == 0);
    rig.page().getActions().report ("First error.");
    rig.bar().getActions().report ("Second error.");
    REQUIRE (mcm->getNumModalComponents() == 2);
    rig.editor.reset();
    Flush3::run();
    CHECK (mcm->getNumModalComponents() == 0);
    rig.open();
    rig.show();
    CHECK_FALSE (rig.frame().isCurrentlyBlockedByAnotherModalComponent());
    // One closed by the user before the editor closes: the other still goes with it.
    rig.page().getActions().report ("Third error.");
    rig.page().getActions().report ("Fourth error.");
    REQUIRE (mcm->getNumModalComponents() == 2);
    mcm->getModalComponent (0)->exitModalState (0);
    Flush3::run();
    REQUIRE (mcm->getNumModalComponents() == 1);
    rig.editor.reset();
    Flush3::run();
    CHECK (mcm->getNumModalComponents() == 0);
}

TEST_CASE ("Review 3: a reopened window whose question no longer fits what is there asks again and keeps the name typed", "[ui][save][errors][epoch]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig3 rig;
    auto& actions = rig.bar().getActions();
    juce::StringArray errors;
    actions.setErrorHandler ([&errors] (const juce::String& e) { errors.add (e); });
    auto& pm = rig.pm();
    for (int n = 0; n < pm.bankSize(); ++n)
    {
        int slot = -1;
        REQUIRE (pm.storeInUser (slot, "Mine " + juce::String (n + 1)).isEmpty());
    }
    const auto bytes = pm.userBankFile().loadFileAsString();
    REQUIRE (pm.selectProgram (3));
    rig.set ("lower.vcf.cutoff", 0.3f);
    // User was full when the first window opened too, but another program is in the chosen slot now.
    auto choices = vs::tsupport::saveChoicesFor (m::SaveAsk::Full, pm);
    choices.chosen = 6;
    choices.name = "Typed";
    actions.reopenSaveWindow (choices);
    auto* w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
    REQUIRE (w != nullptr);
    REQUIRE (w->chosenProgram() == 6);
    w->commit();
    CHECK (errors.isEmpty());
    w = dynamic_cast<ui::SaveWindow*> (rig.frame().getDialog());
    REQUIRE (w != nullptr);
    CHECK (w->ask() == m::SaveAsk::Full);
    CHECK (w->chosenProgram() == -1); // nothing preselected (R48)
    CHECK_FALSE (w->canSave());
    CHECK (w->getProgramList().getItemText (6) == "A7  Mine 7");
    CHECK (w->nameText() == "Typed");
    CHECK (pm.userBankFile().loadFileAsString() == bytes);
    w->cancel();
}

TEST_CASE ("Review 3 probe: Save in place against a host restore at a random moment of the click", "[.race3]")
{
    // A probe, not a gate (it depends on scheduling). Counts the outcomes of the bar's Save (in place) while a host
    // restores, on its own thread, a session of the same user bank with another program. Never allowed: the session's
    // sound written into a slot. Reported: an error window that does not say what happened.
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    Rig3 rig;
    auto& pm = rig.pm();
    auto& actions = rig.bar().getActions();
    juce::StringArray errors, messages;
    actions.setErrorHandler ([&] (const juce::String& e) { errors.add (e); });
    actions.setMessageHandler ([&] (const juce::String& t) { messages.add (t); });
    const auto file = rig.makeUserBank ("Mine", "mine.vsbank");
    REQUIRE (pm.selectProgram (2));
    rig.set ("lower.vcf.cutoff", 0.11f);
    juce::MemoryBlock session;
    rig.proc.getStateInformation (session);

    int saved = 0, refused = 0, restoredMeanwhile = 0, misleading = 0, other = 0, wrongSound = 0;
    juce::String firstMisleading, firstOther;
    juce::Random random (777);
    for (int i = 0; i < 1500; ++i)
    {
        for (int k = 0; k < 5 && pm.bankStatus() == presets::BankStatus::Pending; ++k)
            pm.pollRequests();
        REQUIRE (pm.bankStatus() == presets::BankStatus::User);
        REQUIRE (pm.selectProgram (5));
        rig.set ("lower.vcf.cutoff", 0.77f);
        errors.clear();
        messages.clear();
        const int spin = random.nextInt (400000);
        std::atomic<bool> go { false };
        std::thread host ([&] {
            while (! go.load())
                ;
            rig.proc.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
        });
        go = true;
        for (volatile int k = 0; k < spin;)
            k = k + 1; // a statement, not the for-increment: GCC 11 warns (-Wvolatile) about the latter
        actions.save (rig.bar().getSaveButton());
        host.join();
        rig.frame().closeDialog(); // a Save window opened because the bank was pending already
        if (! errors.isEmpty())
        {
            if (presets::PresetManager::isRestoredMeanwhile (errors[0]))
                ++restoredMeanwhile;
            else if (errors[0].startsWith ("Factory programs cannot be changed"))
            {
                if (misleading++ == 0)
                    firstMisleading = errors[0];
            }
            else if (other++ == 0)
                firstOther = errors[0];
        }
        else if (messages.contains (m::kProgramChanged))
            ++refused;
        else if (! messages.isEmpty())
            ++saved;
        if (i % 50 == 0 || ! errors.isEmpty())
            if (nearTo (slotCutoff (file, 2), 0.77f) || nearTo (slotCutoff (file, 5), 0.11f))
                ++wrongSound;
    }
    WARN ("saved " << saved << ", NOT SAVED " << refused << ", restored meanwhile " << restoredMeanwhile << ", factory error " << misleading
                   << " (" << firstMisleading << "), other " << other << " (" << firstOther << "), wrong sound in a slot " << wrongSound);
    CHECK (wrongSound == 0);
    CHECK (misleading == 0);
}
