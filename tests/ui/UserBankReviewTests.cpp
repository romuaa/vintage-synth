// Independent review of the User bank in Vintage Synth's editor (F-12 the User bank that always exists, step 1): the scripts
// of tests/support/ui/UserBankReviewFlow.h, which B-Side runs as well. The cases tagged f12-editor-review-<n> failed on the code reviewed (150c8ab).

#include <catch2/catch_test_macros.hpp>

#include "EditorRig.h"
#include "EditorWalk.h"
#include "../support/ui/NullGraphicsContext.h"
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

TEST_CASE ("Editor review, R44: the poll looks at the User bank's file every 2 s", "[ui][save][user-bank][r44]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::pollLooksEveryTwoSeconds<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R45: Keep both is not offered while User cannot be read, and Replace is not chosen instead", "[ui][save][user-bank][r45]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keepBothWithoutAUserBank<ReviewFlowRig>();
}

TEST_CASE ("Editor review, answers of menus and file dialogs after the editor is gone write nothing", "[ui][save][user-bank][lifetime]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::answersAfterTheEditorIsGone<ReviewFlowRig>();
}

#if VS_SEQ_COUNT_ALLOCATIONS
TEST_CASE ("Editor review, the Save window builds nothing while painting in the states that ask about a program", "[ui][save][user-bank][alloc]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    namespace ub = vs::tsupport::userbank;
    namespace m = vs::ui::model;
    vs::tsupport::userflow::Flow<ReviewFlowRig> f;
    f.fillUser();
    const auto ask = GENERATE (m::SaveAsk::OtherVersion, m::SaveAsk::Full, m::SaveAsk::Unreadable);
    INFO ("state " << static_cast<int> (ask));
    if (ask == m::SaveAsk::OtherVersion)
    {
        REQUIRE (f.pm().showUser().isEmpty());
        REQUIRE (f.pm().selectProgram (4));
        ub::writeSlot (f.schema(), f.file(), 4, ub::programNamed (f.schema(), "Theirs", 0.5f));
    }
    else if (ask == m::SaveAsk::Unreadable)
        REQUIRE (f.file().replaceWithText ("damaged"));
    ub::turnKnob (f.rig, 0.95f);
    f.pressSave();
    f.asked (ask);
    vs::itest::NullGraphicsContext context;
    int measured = 0, radios = 0;
    vs::itest::forEachVisible (*f.window(), [&] (juce::Component& c) {
        if (vs::itest::typeNameOf (c).contains ("juce"))
            return;
        for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
            if (vs::itest::typeNameOf (*p).contains ("juce"))
                return;
        ++measured;
        radios += vs::itest::typeNameOf (c).contains ("RadioButton") ? 1 : 0;
        juce::Graphics g (context);
        c.paint (g); // warm-up
        vs::seq::test::AllocationCounter counter;
        c.paint (g);
        c.paintOverChildren (g);
        const int n = counter.count();
        INFO (vs::itest::typeNameOf (c) << " '" << c.getTitle() << "': " << n << " allocations per paint");
        CHECK (n == 0);
    });
    CHECK (measured >= 1);
    CHECK (radios == (ask == m::SaveAsk::OtherVersion ? 2 : 0));
}
#endif

TEST_CASE ("Editor review, R45, R29: User damaged between the window's opening and Save: the window that comes back says so", "[ui][save][user-bank][f12-editor-review-1]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::userBecomesUnreadableDuringTheSave<ReviewFlowRig>();
}

TEST_CASE ("Editor review, the bank chooser leads back from a User bank that cannot be read to the bank file shown", "[ui][save][user-bank][f12-editor-review-2]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::backFromAnUnreadableUser<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R45: the top bar says that the User bank shown cannot be read, as the Browser does", "[ui][save][user-bank][f12-editor-review-3]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::topBarOfAnUnreadableUser<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R41, R43: a bank file's slot with another version of the same name is not replaced", "[ui][save][user-bank][f12-editor-review-4]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileSlotOfTheSameName<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R41: the program's own version is not called another version", "[ui][save][user-bank][f12-editor-review-5]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::ownVersionBackAfterARefusal<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R13: a slot that was empty by then is not said to be replaced", "[ui][save][user-bank][f12-editor-review-6]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::nothingReplacedButSaidSo<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R44: another instance's store does not refuse the save of User as a bank file", "[ui][save][user-bank][f12-editor-review-7]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileDialogDuringARefresh<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R45: Keep both is not offered when User became unreadable unseen", "[ui][save][user-bank][r45]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::keepBothWhenNobodyLookedAtUser<ReviewFlowRig>();
}

TEST_CASE ("Editor review, the bank file's entry of the chooser shows its cells again after an unreadable User", "[ui][save][user-bank][r45]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::chooseTheBankFileAgain<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R39, R43: an empty slot of a bank file reads (empty) and is written only while it is empty", "[ui][save][user-bank][r39][r43]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::emptySlotOfABankFile<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R15, R44: the bank saved as a bank file is the one the menu named, as it is when written", "[ui][save][user-bank][r44]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::bankFileOfTheBankNamed<ReviewFlowRig>();
}

TEST_CASE ("Editor review, R41: the program's own version back after a refusal can be replaced", "[ui][save][user-bank][r41]")
{
    VS_SKIP_EDITOR_UNDER_MAC_ASAN();
    ur::replaceTheOwnVersionAfterARefusal<ReviewFlowRig>();
}
