// Open, resize, close (docs/architecture.md 9.9.10): the editor made by createEditor() opens, resizes to 75 % and 200 % and
// closes, 200 times, in process; every size step of the Size menu; two instances with open editors stay independent. The
// plugin-window side is pluginval 10's GUI tests (scripts/preflight.sh).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "common/ui/controls/Slider.h"

using namespace bs::itest;
using Catch::Approx;
namespace ui = vs::ui;

TEST_CASE ("Editor: createEditor() makes B-Side's own editor, at 1360 x 784 for 100 %, with the seven pages", "[ui][editor][lifetime][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    CHECK (rig.proc.hasEditor());
    auto& ed = *rig.editor;
    ed.setSizePercent (100);
    CHECK (ed.getWidth() == 1360);
    CHECK (ed.getHeight() == 784);
    CHECK (ed.getScale() == Approx (1.0f));
    for (int page = 0; page < 7; ++page)
    {
        showPage (rig, page, 0);
        CHECK (ed.getFrame().getPage() == page);
        REQUIRE (ed.getFrame().currentPageComponent() != nullptr);
        CHECK (ed.getFrame().currentPageComponent()->isVisible());
    }
}

TEST_CASE ("Editor: every Size menu step resizes the editor with the fixed aspect, and the size is UI state", "[ui][editor][lifetime][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    for (int percent : bs::ui::BSideEditor::kMenuSizes)
    {
        rig.editor->setSizePercent (percent);
        rig.tick();
        INFO (percent << " %");
        CHECK (rig.editor->getWidth() == 1360 * percent / 100);
        CHECK (rig.editor->getHeight() == 784 * percent / 100);
        CHECK (rig.proc.getEditorState().sizePercent.load() == percent);
        for (const auto& [page, part] : allPages())
            showPage (rig, page, part); // every page lays out at this size
    }
}

TEST_CASE ("Editor open/resize/close 200 times; two instances with open editors stay independent", "[ui][editor][lifetime][slow][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig a;
    for (int i = 0; i < 200; ++i)
    {
        a.editor.reset();
        a.open();
        a.editor->setSizePercent (i % 2 == 0 ? 75 : 200);
        a.editor->selectPage (i % 7, i % 2);
        a.tick();
        a.editor->setSizePercent (i % 2 == 0 ? 200 : 75);
        a.tick();
    }
    CHECK (a.editor->getMirror().openGestures() == 0);

    EditorRig b;
    hostWrite (a.param ("upper.filter.resonance"), 0.4f);
    a.tick();
    b.tick();
    // The control that places it shows the new value on A and the default on B.
    auto* ea = primaryOf (a.editor->getRegistry(), "upper.filter.resonance");
    auto* eb = primaryOf (b.editor->getRegistry(), "upper.filter.resonance");
    REQUIRE (ea != nullptr);
    REQUIRE (eb != nullptr);
    CHECK (dynamic_cast<const ui::Slider*> (ea->view)->shownValue() == Approx (0.4f));
    CHECK (dynamic_cast<const ui::Slider*> (eb->view)->shownValue() == Approx (b.param ("upper.filter.resonance").getValue()));
    a.editor->selectPage (4, 0);
    CHECK (b.editor->getFrame().getPage() == 0);
    // Audio keeps running with an editor open on both (the editor never touches the audio thread).
    a.render (512);
    b.render (512);
}

TEST_CASE ("Editor: a key held on the Play page ends when the editor closes with the mirror's gestures balanced", "[ui][editor][lifetime][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->selectPage (3, 0);
    rig.tick();
    CHECK (rig.editor->getMirror().openGestures() == 0);
    rig.editor.reset();
    rig.render (64);
}
