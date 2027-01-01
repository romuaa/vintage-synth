// Independent review of the User bank in B-Side's editor (F-12 the User bank that always exists, step 1): the scripts
// of tests/support/ui/UserBankReviewFlow.h, which Vintage Synth runs as well. The cases tagged f12-editor-review-<n> failed on the code reviewed (150c8ab).

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "../../support/ui/UserBankReviewFlow.h"

namespace ur = vs::tsupport::userreview;

namespace
{
struct ReviewFlowRig : bs::itest::EditorRig
{
    static constexpr int kBrowserPage = 6;
    struct TempDir
    {
        juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bs_userreview_" + juce::Uuid().toString());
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

TEST_CASE ("B-Side editor review, R41: a slot stored into during the click of Save is not overwritten: it asks", "[bside-ui][save][user-bank][r41]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::slotTakenDuringSaveInPlace<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R43: the free slot the window named is taken before Save: the next one is used and named", "[bside-ui][save][user-bank][r43]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::freeSlotTakenWhileTheWindowIsOpen<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R48: User fills up while the window is open or during the click: it asks which program to replace", "[bside-ui][save][user-bank][r48]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::userFillsUpWhileTheWindowIsOpen<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R41, R48: Keep both with User full asks which program to replace", "[bside-ui][save][user-bank][r41][r48]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keepBothWhenUserIsFull<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R25: the program is changed by the host with a program to replace chosen: nothing is written", "[bside-ui][save][user-bank][stale]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::programChangedWithReplaceChosen<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R45: a bank file that cannot be read is named, shown and never written", "[bside-ui][save][user-bank][r45]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileThatCannotBeRead<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, the Save window's Tab order in every state and the arrow keys of its choices", "[bside-ui][save][user-bank][a11y]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keysOfEveryState<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R44: the poll looks at the User bank's file every 2 s", "[bside-ui][save][user-bank][r44]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::pollLooksEveryTwoSeconds<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R45: Keep both is not offered while User cannot be read, and Replace is not chosen instead", "[bside-ui][save][user-bank][r45]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keepBothWithoutAUserBank<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, answers of menus and file dialogs after the editor is gone write nothing", "[bside-ui][save][user-bank][lifetime]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::answersAfterTheEditorIsGone<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R45, R29: User damaged between the window's opening and Save: the window that comes back says so", "[bside-ui][save][user-bank][f12-editor-review-1]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::userBecomesUnreadableDuringTheSave<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, the bank chooser leads back from a User bank that cannot be read to the bank file shown", "[bside-ui][save][user-bank][f12-editor-review-2]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::backFromAnUnreadableUser<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R45: the top bar says that the User bank shown cannot be read, as the Browser does", "[bside-ui][save][user-bank][f12-editor-review-3]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::topBarOfAnUnreadableUser<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R41, R43: a bank file's slot with another version of the same name is not replaced", "[bside-ui][save][user-bank][f12-editor-review-4]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileSlotOfTheSameName<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R41: the program's own version is not called another version", "[bside-ui][save][user-bank][f12-editor-review-5]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::ownVersionBackAfterARefusal<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R13: a slot that was empty by then is not said to be replaced", "[bside-ui][save][user-bank][f12-editor-review-6]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::nothingReplacedButSaidSo<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R44: another instance's store does not refuse the save of User as a bank file", "[bside-ui][save][user-bank][f12-editor-review-7]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileDialogDuringARefresh<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R45: Keep both is not offered when User became unreadable unseen", "[bside-ui][save][user-bank][r45]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keepBothWhenNobodyLookedAtUser<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, the bank file's entry of the chooser shows its cells again after an unreadable User", "[bside-ui][save][user-bank][r45]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::chooseTheBankFileAgain<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R39, R43: an empty slot of a bank file reads (empty) and is written only while it is empty", "[bside-ui][save][user-bank][r39][r43]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::emptySlotOfABankFile<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R15, R44: the bank saved as a bank file is the one the menu named, as it is when written", "[bside-ui][save][user-bank][r44]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileOfTheBankNamed<ReviewFlowRig>();
}

TEST_CASE ("B-Side editor review, R41: the program's own version back after a refusal can be replaced", "[bside-ui][save][user-bank][r41]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::replaceTheOwnVersionAfterARefusal<ReviewFlowRig>();
}
