// Hidden "[.uishots]" test (docs/architecture.md 9.6): renders every page x part at 100 % and
// 200 % to PNG for human review. Never compared (image snapshots are no gate). Writes only to
// $VS_UISHOT_DIR (outside the repository); does nothing without it.
//
//   VS_UISHOT_DIR=$TMPDIR/shots VintageSynthTests "[.uishots]"

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../support/ui/SaveWindowStates.h"
#include "common/ui/SaveWindow.h"

using namespace vs;
using namespace vs::itest;

TEST_CASE ("UI shots: every page and part at 100 % and 200 % as PNG", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());

    EditorRig rig;
    // A sound with something to see: some resonance, a high-pass, sync on Upper.
    rig.set ("lower.vcf.resonance", 0.55f);
    rig.set ("lower.hpf.cutoff", 0.25f);
    rig.set ("upper.vco2.sync", 1.0f);
    rig.set ("upper.vco1.range", 4.0f);
    rig.set ("upper.vcf.slope", 0.0f);
    rig.set ("upper.vcf.cutoff", 0.45f);
    rig.tick();

    for (int scale : { 100, 200 })
    {
        rig.editor->setSizePercent (scale);
        for (int page = 0; page < static_cast<int> (ui::kVintagePageNames.size()); ++page)
            for (int part = 0; part < 2; ++part)
            {
                if (page >= 3 && part == 1)
                    continue; // global pages look the same for both parts
                rig.editor->selectPage (page, part);
                rig.tick();
                const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
                const auto file = out.getChildFile (juce::String (ui::kVintagePageNames[static_cast<size_t> (page)]) + (page < 3 ? (part == 0 ? "_lower" : "_upper") : "")
                                                    + "_" + juce::String (scale) + ".png");
                file.deleteFile();
                juce::FileOutputStream stream (file);
                REQUIRE (stream.openedOk());
                REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
            }
    }
}

TEST_CASE ("UI shots: the save flow (Browser, Save window, confirmation) at 100 % as PNG", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vs_saveshots_" + juce::Uuid().toString());
    REQUIRE (temp.createDirectory());

    {
        EditorRig rig;
        auto& pm = rig.proc.getPresets();
        pm.setLocations ({ temp });
        rig.editor->setSizePercent (100);
        rig.editor->setVisible (true);
        const auto write = [&] (const juce::String& name) {
            rig.tick();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile (name + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        };
        auto& bar = rig.editor->getBar();
        auto& frame = rig.editor->getFrame();
        rig.editor->selectPage (6, 0);
        REQUIRE (pm.selectProgram (2));
        rig.set ("lower.vcf.cutoff", 0.4f);
        write ("01_browser_factory_changed");

        bar.getActions().saveAs (bar.getSaveButton());
        write ("02_save_window_new_program");
        auto* window = dynamic_cast<ui::SaveWindow*> (frame.getDialog());
        REQUIRE (window != nullptr);
        window->commit();
        write ("03_browser_after_save"); // User, A1 selected, SAVED in the help line

        // Another version in the slot, User full, and User unreadable: real files, as another instance leaves them.
        const auto user = pm.userBankFile();
        const auto another = [&] { // the same file as it is after a store by another copy of the plugin
            REQUIRE (user.replaceWithText (user.loadFileAsString().replace (pm.currentName(), "Glass Pad")));
            REQUIRE (user.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (5)));
        };
        another();
        rig.set ("lower.vcf.cutoff", 0.6f);
        bar.getActions().save (bar.getSaveButton());
        write ("04_save_window_other_version");
        frame.closeDialog();

        REQUIRE (pm.selectProgram (0));
        for (int slot = 0; pm.firstEmptySlot() >= 0;)
            REQUIRE (pm.storeInUser (slot, "Pad " + juce::String (pm.firstEmptySlot() + 1)).isEmpty());
        bar.getActions().saveAs (bar.getSaveButton());
        write ("05_save_window_user_full");
        frame.closeDialog();

        REQUIRE (user.replaceWithText ("{ \"format\": 2 }"));
        bar.getActions().saveAs (bar.getSaveButton());
        write ("06_save_window_user_unreadable");
        frame.closeDialog();
        write ("07_browser_user_unreadable");
    }
    temp.deleteRecursively();
}

// The eight pictures of Exitium Vintage Synth that docs/screenshots.md shows, under their file names, at 100 % (1360 x 784
// pixels, the factor of the B-Side pictures). Each scene starts from the factory program "Solar Sync" as the program choice
// loads it; only Play, the arpeggiator and the sequencer are then edited (so only those show the changed star). No audio is
// rendered: the Sound page's scopes are computed from the parameters. To retake the pictures, copy the files to docs/images
// after looking at each one.
//
//   VS_UISHOT_DIR=$TMPDIR/shots VintageSynthTests "UI shots: the eight*"
TEST_CASE ("UI shots: the eight pictures of docs/screenshots.md", "[.uishots]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    // an empty folder for user programs: nothing of this machine's own gets into a picture
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vs_docshots_" + juce::Uuid().toString());
    REQUIRE (temp.createDirectory());

    {
        EditorRig rig;
        auto& pm = rig.proc.getPresets();
        pm.setLocations ({ temp });
        rig.editor->setSizePercent (100);

        int slot = -1;
        for (int i = 0; i < pm.bankSize() && slot < 0; ++i)
            if (pm.programName (i) == "Solar Sync")
                slot = i;
        REQUIRE (slot >= 0);

        const auto load = [&] {
            REQUIRE (pm.selectProgram (slot));
            for (int i = 0; i < 4; ++i)
                rig.tick();
            REQUIRE_FALSE (pm.isModified());
        };
        const auto shoot = [&] (int page, const char* name) {
            rig.editor->selectPage (page, 0);
            // long enough for the outside-change markers of the values set here to fade
            for (int i = 0; i < 4; ++i)
                rig.tick (1000.0);
            // the preset bar reads the changed star on a timer, which does not run here
            pm.changes().sendSynchronousChangeMessage();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile (juce::String (name) + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        };

        // pages in the rail's order: Sound, Envelopes, LFO, Play, Arp + Seq, Effects, Browser
        load();
        shoot (0, "sound");
        shoot (1, "envelopes");
        shoot (2, "lfo");
        shoot (5, "effects");
        shoot (6, "browser");

        // Dual, so the picture shows both parts on the keys
        rig.set ("key.mode", 1.0f);
        shoot (3, "play");

        load();
        rig.set ("arp.mode", 1.0f);
        shoot (4, "arpeggiator");

        load();
        rig.set ("arp.mode", 2.0f);
        // a pattern with something to see: pitches up and down, a few softer steps
        const int semitones[] { 0, 0, 12, 7, -16, 4, -4, 12, 0, 0, -11, 0, 16, 0, 0, -5 };
        for (int step = 0; step < 16; ++step)
            rig.set (seqStepParamID (step + 1, SeqStepField::Note), static_cast<float> (semitones[step]));
        rig.set ("seq.step03.velocity", 0.75f);
        rig.set ("seq.step05.velocity", 0.8f);
        rig.set ("seq.step08.velocity", 0.7f);
        rig.set ("seq.step13.velocity", 0.55f);
        shoot (4, "sequencer");
    }
    temp.deleteRecursively();
}
