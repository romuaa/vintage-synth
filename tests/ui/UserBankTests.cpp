// The User bank in Vintage Synth's editor (docs/ui/user-bank-design.md, step 1): the scripts of tests/support/ui/UserBankFlow.h,
// which B-Side runs as well.

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../support/ui/UserBankFlow.h"

namespace uf = vs::tsupport::userflow;

namespace
{
struct FlowRig : vs::itest::EditorRig
{
    static constexpr const char* kProgramExtension = ".vsprog";
    static constexpr int kBrowserPage = 6;
    struct TempDir
    {
        juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vs_userflow_" + juce::Uuid().toString());
        ~TempDir() { dir.deleteRecursively(); }
    } temp;
    FlowRig()
    {
        presets().setLocations ({ temp.dir });
        presets().getGate().setTimeouts (0, 0);
        editor->setVisible (true);
        editor->selectPage (kBrowserPage, 0);
        tick();
    }
    vs::presets::PresetManager& presets() { return proc.getPresets(); }
};
} // namespace

TEST_CASE ("Editor, R40, R42: Save on a program that is in no slot of the user's asks for a name and stores into the first empty slot of User", "[ui][save][user-bank][r40][r42]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveOfANewProgram<FlowRig>();
}

TEST_CASE ("Editor, R41: Save over another version writes nothing and asks; Keep both is chosen", "[ui][save][user-bank][r41]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveOverAnotherVersion<FlowRig>();
}

TEST_CASE ("Editor, R41: a changed program of a restored session asks when its slot was stored into meanwhile", "[ui][save][user-bank][r41]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveInARestoredSession<FlowRig>();
}

TEST_CASE ("Editor, R48: User is full: a program must be chosen, and only that one is replaced", "[ui][save][user-bank][r48]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveWhenUserIsFull<FlowRig>();
}

TEST_CASE ("Editor, R45: a User bank that cannot be read is never written, and the editor says so", "[ui][save][user-bank][r45]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::userThatCannotBeRead<FlowRig>();
}

TEST_CASE ("Editor, R38, R39: User is always in the bank chooser; an empty slot reads (empty) and has no category", "[ui][save][user-bank][r38][r39]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::userInTheChooser<FlowRig>();
}

TEST_CASE ("Editor, R44: the editor shows what another instance stored", "[ui][save][user-bank][r44]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::storesOfAnotherInstance<FlowRig>();
}

TEST_CASE ("Editor, R50: the Save window's More... menu has the first group only", "[ui][save][user-bank][r50]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::menuOfTheSaveWindow<FlowRig>();
}

TEST_CASE ("Editor, R13, R26: a save is announced, stays 8 s and the Save buttons read Saved for 2 s", "[ui][save][user-bank][r13]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::whatASaveShows<FlowRig>();
}

TEST_CASE ("Editor, R41: a slot that is empty by now is written at once", "[ui][save][user-bank][r41]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveOverAnEmptiedSlot<FlowRig>();
}
