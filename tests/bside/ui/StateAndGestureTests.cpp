// What the editor leaves behind (docs/architecture.md 9.1.2, 9.9.10): opening, ticking and closing it changes nothing a host
// saves (T4), and destroying it with a gesture open ends the gesture (T6).

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "common/ui/controls/Slider.h"

using namespace bs::itest;
namespace ui = vs::ui;

TEST_CASE ("Editor: opening, ticking and closing it leaves the saved state bytes identical and the size not chosen", "[ui][editor][state][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    proc.setPlayConfigDetails (0, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    juce::MemoryBlock before, after;
    proc.getStateInformation (before);
    REQUIRE (proc.getEditorState().sizePercent.load() == 0);
    {
        std::unique_ptr<bs::ui::BSideEditor> editor (dynamic_cast<bs::ui::BSideEditor*> (proc.createEditor()));
        REQUIRE (editor != nullptr);
        for (int i = 0; i < 10; ++i)
            editor->tick (1000.0 + 20.0 * i);
        // Looking at every page changes nothing but the page, which the next line puts back.
        for (int page = 0; page < 7; ++page)
            editor->selectPage (page, page % 2);
        editor->selectPage (0, 0);
        editor->tick (2000.0);
        CHECK (proc.getEditorState().sizePercent.load() == 0); // the size this editor chose is not stored
    }
    proc.getStateInformation (after);
    CHECK (proc.getEditorState().sizePercent.load() == 0);
    REQUIRE (before.getSize() == after.getSize());
    CHECK (before == after);
}

TEST_CASE ("Gestures: the editor destroyed mid-drag ends the open gestures", "[ui][editor][gestures][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    GestureCounter host (rig.proc);
    const auto sliderOf = [&] (const char* id) -> ui::Slider& {
        auto* e = primaryOf (rig.editor->getRegistry(), id);
        REQUIRE (e != nullptr);
        return *dynamic_cast<ui::Slider*> (const_cast<ui::BoundControl*> (e->view));
    };
    auto& cutoff = sliderOf ("upper.filter.cutoff");
    cutoff.getModel().mouseDown (cutoff.thumbBounds().getCentreX(), true, false);
    cutoff.getModel().mouseDrag (cutoff.thumbBounds().getCentreX() + 10.0f, false);
    auto& level = sliderOf ("lower.mix.level");
    level.getModel().mouseDown (level.thumbBounds().getCentreX(), true, false);
    sliderOf ("master.volume").getModel().wheel (1.0f, false, rig.clockMs);
    CHECK (host.openCount() == 3);
    rig.editor.reset();
    CHECK (host.openCount() == 0);
    CHECK (host.begins == host.ends);
    CHECK (host.begins == 3);
}
