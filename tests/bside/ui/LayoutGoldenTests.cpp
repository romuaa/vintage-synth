// Layout snapshot (docs/architecture.md 9.9.10): the component bounds of every B-Side page, per part and at 100 % and
// 150 %, equal tests/bside/ui/golden/<page>_[<part>_]<percent>.txt exactly. E1c writes the placeholder layouts; each later
// step regenerates the goldens of its own page (VS_UPDATE_UI_GOLDENS=1) and no other.

// The Table page's extra goldens (9.9.10: with the mistake list, the new-table bar and the red bar) are NOT written here: E6 writes them
// from its own TableEditorTests.cpp, after putting the page in each state, into golden/table_*_<state>_<percent>.txt (with the same
// dumpTree helper of BSideEditorRig.h and the same VS_UPDATE_UI_GOLDENS switch). This file needs no edit for them.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/ui/PageList.h"

using namespace bs::itest;

TEST_CASE ("Layout snapshot: every page's component bounds equal the golden files", "[ui][editor][layout][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const bool update = juce::SystemStats::getEnvironmentVariable ("VS_UPDATE_UI_GOLDENS", {}) == "1";
    for (int scale : { 100, 150 })
    {
        rig.editor->setSizePercent (scale);
        for (const auto& [page, part] : allPages())
        {
            rig.editor->selectPage (page, part);
            rig.tick();
            juce::String dump;
            dump << "editor " << rig.editor->getBounds().toString() << " scale " << juce::String (rig.editor->getScale(), 4) << "\n";
            dumpTree (rig.editor->getFrame(), 0, dump);
            const auto name = juce::String (bs::ui::kBSidePageNames[static_cast<size_t> (page)]) + (page < 3 ? (part == 0 ? "_lower" : "_upper") : "") + "_"
                              + juce::String (scale) + ".txt";
            const auto file = juce::File (BS_UI_GOLDEN_DIR).getChildFile (name);
            if (update)
            {
                REQUIRE (file.replaceWithText (dump, false, false, "\n"));
                continue;
            }
            INFO (file.getFileName() << " (VS_UPDATE_UI_GOLDENS=1 rewrites it after an intended layout change)");
            REQUIRE (file.existsAsFile());
            CHECK (file.loadFileAsString().removeCharacters ("\r") == dump); // line ends may be converted on Windows
        }
    }
}
