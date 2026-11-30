// Hidden "[.uishots]" test (docs/architecture.md 9.9.10): the one case that writes B-Side's pages as PNG for human review, at 75,
// 100 and 200 %, with programs that have something to show: an arpeggio, a drum, a pad (Model A and Model B), and a table with
// mistakes typed in. Never compared (image snapshots are no gate). Writes only to $VS_UISHOT_DIR (outside the repository); does
// nothing without it.
//
//   VS_UISHOT_DIR=$TMPDIR/shots BSideTests "[.uishots]"
//
// File names: <page>[_lower|_upper]_<scene>_<percent>.png; the scenes are arp, drum, pad and mistakes.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/ui/PageList.h"
#include "bside/ui/TablePage.h"

using namespace bs::itest;

namespace
{
int slotOf (bs::BSideProcessor& proc, const juce::String& name)
{
    // one return after the search: a `return` straight after FAIL is unreachable code for MSVC (C4702, an error here)
    auto& pm = proc.getPresets();
    int slot = -1;
    for (int i = 0; i < pm.bankSize() && slot < 0; ++i)
        if (pm.programName (i) == name)
            slot = i;
    if (slot < 0)
        FAIL ("no factory program named " << name);
    return slot;
}

void loadProgram (EditorRig& rig, const juce::String& name)
{
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, name)));
    for (int i = 0; i < 4; ++i)
        rig.tick();
}

void write (const juce::Image& image, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream stream (file);
    REQUIRE (stream.openedOk());
    REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
}

const char* const kMistakes = R"(bside-table 1
[wave1]
    wave pulse+gate +0 ticks 0
loop:
    pitch +0
    pitch +4
    pich +7
    jump loop
[pulse1]
    set 25%
    sweep +x
[filter]
    cutoff 600 ticks 8
)";
} // namespace

TEST_CASE ("B-Side UI shots: every page and part at 75, 100 and 200 % with an arpeggio, a drum, a pad and a table with mistakes", "[.uishots]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());

    EditorRig rig;
    const auto shoot = [&] (const char* scene, int scale) {
        rig.editor->setSizePercent (scale);
        for (int page = 0; page < static_cast<int> (bs::ui::kBSidePageNames.size()); ++page)
            for (int part = 0; part < 2; ++part)
            {
                if (page >= 3 && part == 1)
                    continue; // global pages look the same for both parts
                rig.editor->selectPage (page, part);
                rig.tick();
                rig.tick();
                // the code component retokenises its visible lines on an async update (a real window's message loop runs it at once);
                // the rig has no message loop, so the layout pass that does the same work runs here
                if (page == 2)
                    rig.editor->getTablePage (part).getTextEditor().getCodeEditor().resized();
                const auto name = juce::String (bs::ui::kBSidePageNames[static_cast<size_t> (page)]).replaceCharacter (' ', '-').replace ("+", "plus");
                write (rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f),
                       out.getChildFile (name + (page < 3 ? (part == 0 ? "_lower" : "_upper") : "") + "_" + scene + "_" + juce::String (scale) + ".png"));
            }
    };
    const auto everyScale = [&] (const char* scene) {
        for (int scale : { 75, 100, 200 })
            shoot (scene, scale);
    };

    // an arpeggio that follows the tempo (Model B on Lower), Model A and a filter shape on Upper, Split
    loadProgram (rig, "Major Steps");
    rig.set ("upper.chip.model", 0.0f);
    rig.set ("upper.filter.mode", 6.0f);
    rig.set ("upper.filter.resonance", 8.0f);
    rig.set ("key.mode", 2.0f);
    everyScale ("arp");
    // a drum, Free rate
    loadProgram (rig, "Short Kick");
    rig.set ("lower.tick.rate", 1.0f);
    rig.set ("lower.tick.free_hz", 30.0f);
    everyScale ("drum");
    // a pad on the shared filter, Model A, Fixed rate
    loadProgram (rig, "Shared Chord Pad");
    rig.set ("lower.chip.model", 0.0f);
    rig.set ("lower.filter.resonance", 8.0f);
    everyScale ("pad");
    // a table with mistakes typed in (not applied: the status chip and the list), on top of an arpeggio
    loadProgram (rig, "Major Steps");
    rig.editor->selectPage (2, 0);
    rig.tick();
    auto& code = rig.editor->getTablePage (0).getTextEditor().getCodeEditor();
    code.selectAll();
    code.insertTextAtCaret (juce::String (kMistakes));
    for (int i = 0; i < 10; ++i)
        rig.tick();
    everyScale ("mistakes");
}
