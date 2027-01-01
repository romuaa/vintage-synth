// Independent review of B-2 step 2: B-Side's Browser (with its extra line, where the panel closes up) and the Save
// window at 150 %, as PNG for a human to look at. Hidden ([.uishots]); never compared.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "../../support/ui/SaveWindowStates.h"
#include "common/ui/SaveWindow.h"

using namespace bs::itest;

TEST_CASE ("B-Side review shots: the Browser and the Save window at 150 %", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_reviewshots_" + juce::Uuid().toString());
    REQUIRE (temp.createDirectory());
    {
        EditorRig rig;
        auto& pm = rig.proc.getPresets();
        pm.setLocations ({ temp });
        rig.editor->setSizePercent (150);
        rig.editor->setVisible (true);
        const auto write = [&] (const juce::String& name) {
            rig.tick();
            const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
            const auto file = out.getChildFile ("bside_review_150_" + name + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            REQUIRE (stream.openedOk());
            REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
        };
        auto& bar = rig.editor->getBar();
        auto& frame = rig.editor->getFrame();
        rig.editor->selectPage (6, 0);
        REQUIRE (pm.selectProgram (2));
        rig.set ("lower.tick.free_hz", 31.0f);
        write ("01_browser_factory_changed");
        bar.getActions().saveAs (bar.getSaveButton());
        write ("02_save_window_factory");
        auto* window = dynamic_cast<vs::ui::SaveWindow*> (frame.getDialog());
        REQUIRE (window != nullptr);
        window->cancel();
        bar.getActions().reopenSaveWindow (vs::tsupport::saveChoicesFor (vs::ui::model::SaveAsk::OtherVersion, pm));
        write ("03_save_window_other_version");
        frame.closeDialog();
        bar.getActions().setFileSource ([&temp] (const vs::presets::PresetActions::FileRequest& r, std::function<void (const juce::File&)> done) {
            done (temp.getChildFile ("Banks").getChildFile ("A bank with a rather long name for the note" + r.extension));
        });
        bar.getActions().saveIntoNewBank ({});
        write ("04_browser_after_new_bank_long_name");
    }
    temp.deleteRecursively();
}
