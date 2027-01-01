// Independent review of the User bank in Vintage Synth's editor (F-12 the User bank that always exists, step 1): the scripts
// of tests/support/ui/UserBankReviewFlow.h, which B-Side runs as well. The cases with a hidden tag fail on the code reviewed.

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "../support/ui/UserBankReviewFlow.h"

namespace ur = vs::tsupport::userreview;

namespace
{
struct ReviewFlowRig : vs::itest::EditorRig
{
    static constexpr int kBrowserPage = 6;
    struct TempDir
    {
        juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vs_userreview_" + juce::Uuid().toString());
        ~TempDir() { dir.deleteRecursively(); }
    } temp;
    ReviewFlowRig()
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

TEST_CASE ("Editor review, R41: a slot stored into during the click of Save is not overwritten: it asks", "[ui][save][user-bank][r41]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::slotTakenDuringSaveInPlace<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R43: the free slot the window named is taken before Save: the next one is used and named", "[ui][save][user-bank][r43]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::freeSlotTakenWhileTheWindowIsOpen<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R48: User fills up while the window is open or during the click: it asks which program to replace", "[ui][save][user-bank][r48]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::userFillsUpWhileTheWindowIsOpen<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R41, R48: Keep both with User full asks which program to replace", "[ui][save][user-bank][r41][r48]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keepBothWhenUserIsFull<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R25: the program is changed by the host with a program to replace chosen: nothing is written", "[ui][save][user-bank][stale]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::programChangedWithReplaceChosen<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R45: a bank file that cannot be read is named, shown and never written", "[ui][save][user-bank][r45]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileThatCannotBeRead<ReviewFlowRig>();
}

TEST_CASE ("Editor review, the Save window's Tab order in every state and the arrow keys of its choices", "[ui][save][user-bank][a11y]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keysOfEveryState<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R45, R29: User damaged between the window's opening and Save: the window that comes back says so (fails on 150c8ab)", "[.f12-editor-review-1]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::userBecomesUnreadableDuringTheSave<ReviewFlowRig>();
}

TEST_CASE ("Editor review, the bank chooser leads back from a User bank that cannot be read to the bank file shown (fails on 150c8ab)", "[.f12-editor-review-2]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::backFromAnUnreadableUser<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R45: the top bar says that the User bank shown cannot be read, as the Browser does (fails on 150c8ab)", "[.f12-editor-review-3]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::topBarOfAnUnreadableUser<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R41, R43: a bank file's slot with another version of the same name is not replaced (fails on 150c8ab)", "[.f12-editor-review-4]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileSlotOfTheSameName<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R41: the program's own version is not called another version (fails on 150c8ab)", "[.f12-editor-review-5]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::ownVersionBackAfterARefusal<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R13: a slot that was empty by then is not said to be replaced (fails on 150c8ab)", "[.f12-editor-review-6]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::nothingReplacedButSaidSo<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R44: another instance's store does not refuse the save of User as a bank file (fails on 150c8ab)", "[.f12-editor-review-7]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileDialogDuringARefresh<ReviewFlowRig>();
}
