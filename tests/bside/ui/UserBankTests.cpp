// The User bank in B-Side's editor (docs/ui/user-bank-design.md, step 1): the scripts of tests/support/ui/UserBankFlow.h,
// which Vintage Synth runs as well.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "../../support/ui/UserBankFlow.h"

namespace uf = vs::tsupport::userflow;

namespace
{
struct FlowRig : bs::itest::EditorRig
{
    static constexpr const char* kProgramExtension = ".bsprog";
    static constexpr int kBrowserPage = 6;
    struct TempDir
    {
        juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_userflow_" + juce::Uuid().toString());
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

TEST_CASE ("B-Side editor, R40, R42: Save on a program that is in no slot of the user's asks for a name and stores into the first empty slot of User", "[bside-ui][save][user-bank][r40][r42]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveOfANewProgram<FlowRig>();
}

TEST_CASE ("B-Side editor, R41: Save over another version writes nothing and asks; Keep both is chosen", "[bside-ui][save][user-bank][r41]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveOverAnotherVersion<FlowRig>();
}

TEST_CASE ("B-Side editor, R41: a changed program of a restored session asks when its slot was stored into meanwhile", "[bside-ui][save][user-bank][r41]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveInARestoredSession<FlowRig>();
}

TEST_CASE ("B-Side editor, R48: User is full: a program must be chosen, and only that one is replaced", "[bside-ui][save][user-bank][r48]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveWhenUserIsFull<FlowRig>();
}

TEST_CASE ("B-Side editor, R45: a User bank that cannot be read is never written, and the editor says so", "[bside-ui][save][user-bank][r45]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::userThatCannotBeRead<FlowRig>();
}

TEST_CASE ("B-Side editor, R38, R39: User is always in the bank chooser; an empty slot reads (empty) and has no category", "[bside-ui][save][user-bank][r38][r39]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::userInTheChooser<FlowRig>();
}

TEST_CASE ("B-Side editor, R44: the editor shows what another instance stored", "[bside-ui][save][user-bank][r44]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::storesOfAnotherInstance<FlowRig>();
}

TEST_CASE ("B-Side editor, R50: the Save window's More... menu has the first group only", "[bside-ui][save][user-bank][r50]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::menuOfTheSaveWindow<FlowRig>();
}

TEST_CASE ("B-Side editor, R13, R26: a save is announced, stays 8 s and the Save buttons read Saved for 2 s", "[bside-ui][save][user-bank][r13]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::whatASaveShows<FlowRig>();
}

TEST_CASE ("B-Side editor, R41: a slot that is empty by now is written at once", "[bside-ui][save][user-bank][r41]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    uf::saveOverAnEmptiedSlot<FlowRig>();
}
