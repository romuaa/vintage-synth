// B-Side's own frame (docs/architecture.md 9.9.2, 9.3.8): the page names saved in the session, the rail order, Ctrl/Cmd + 1 ... 7,
// the part switch and the banner, the product name block ("EXITIUM", "B-Side", the build's version, from getName()), the
// top bar's three parameters, and the UI state saved with the session (the UiState child by page name; a session without
// it opens with the defaults).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "bside/ui/PageList.h"

using namespace bs::itest;
using Catch::Approx;
namespace ui = vs::ui;

namespace
{
juce::ValueTree stateTree (bs::BSideProcessor& proc)
{
    juce::MemoryBlock mb;
    proc.getStateInformation (mb);
    auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), static_cast<int> (mb.getSize()));
    REQUIRE (xml != nullptr);
    return juce::ValueTree::fromXml (*xml);
}

void restore (bs::BSideProcessor& proc, const juce::ValueTree& tree)
{
    juce::MemoryBlock mb;
    auto xml = tree.createXml();
    juce::AudioProcessor::copyXmlToBinary (*xml, mb);
    proc.setStateInformation (mb.getData(), static_cast<int> (mb.getSize()));
}
} // namespace

TEST_CASE ("Frame: the page names are the contract's, in rail order", "[ui][frame][bside-ui]")
{
    const auto& names = bs::ui::kBSidePageNames;
    REQUIRE (names.size() == 7);
    const char* expected[] { "oscillators", "filter", "table", "play", "arpseq", "effects", "browser" };
    for (size_t i = 0; i < 7; ++i)
        CHECK (std::string (names[i]) == expected[i]);
    CHECK (static_cast<int> (bs::ui::BSidePage::Oscillators) == 0);
    CHECK (static_cast<int> (bs::ui::BSidePage::Browser) == 6);
}

TEST_CASE ("UI state: one UiState child, written by page name, after the parameters; defaults without it", "[ui][state][bside-ui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    auto& s = proc.getEditorState();
    s.page = 2; // table
    s.part = 1;
    s.arpView = 1;
    s.sizePercent = 125;
    s.fxLastLevel[0] = 0.5f;
    s.fxLastLevel[1] = 0.2f;
    const auto tree = stateTree (proc);
    int children = 0;
    for (const auto& c : tree)
        children += c.hasType ("UiState") ? 1 : 0;
    CHECK (children == 1);
    const auto ui = tree.getChildWithName ("UiState");
    CHECK (ui["page"].toString() == "table");
    CHECK (ui["part"].toString() == "upper");
    CHECK (ui["arpView"].toString() == "seq");
    CHECK (ui["size"].toString() == "125");
    CHECK (tree.getChild (tree.getNumChildren() - 1).hasType ("UiState"));

    // Every page name round-trips.
    for (int page = 0; page < 7; ++page)
    {
        proc.getEditorState().page = page;
        auto saved = stateTree (proc);
        CHECK (saved.getChildWithName ("UiState")["page"].toString() == bs::ui::kBSidePageNames[static_cast<size_t> (page)]);
        bs::BSideProcessor other;
        restore (other, saved);
        CHECK (other.getEditorState().page == page);
    }

    // A session without the child (every session saved before B-Side had an editor) opens with the defaults.
    bs::BSideProcessor fresh;
    fresh.getEditorState().page = 5;
    fresh.getEditorState().part = 1;
    fresh.getEditorState().sizePercent = 150;
    auto bare = stateTree (proc);
    bare.removeChild (bare.getChildWithName ("UiState"), nullptr);
    restore (fresh, bare);
    CHECK (fresh.getEditorState().page == 0);
    CHECK (fresh.getEditorState().part == 0);
    CHECK (fresh.getEditorState().arpView == 0);
    CHECK (fresh.getEditorState().sizePercent == 0);
    CHECK (fresh.getEditorState().fxLastLevel[0].load() == Approx (0.35f));
    // A garbled page name gives the first page; the child never reaches the parameter tree.
    auto garbled = stateTree (proc);
    garbled.getChildWithName ("UiState").setProperty ("page", "no such page", nullptr);
    fresh.getEditorState().page = 5; // not the default, so that a restore that ignored the name would show
    restore (fresh, garbled);
    CHECK (fresh.getEditorState().page == 0);
    for (const auto& c : fresh.getState().copyState())
        CHECK_FALSE (c.hasType ("UiState"));
}

TEST_CASE ("UI state: the editor writes page and part on change, reads them back after a session restore, and keeps them across reopening", "[ui][editor][state][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->selectPage (2, 1);
    CHECK (rig.proc.getEditorState().page == 2);
    CHECK (rig.proc.getEditorState().part == 1);
    rig.editor->getFrame().onPageChosen (6);
    CHECK (rig.proc.getEditorState().page == 6);
    rig.editor->getFrame().onPartChosen (0);
    CHECK (rig.proc.getEditorState().part == 0);

    rig.editor->selectPage (1, 1);
    const auto tree = stateTree (rig.proc);
    rig.editor->selectPage (4, 0);
    std::thread ([&] { restore (rig.proc, tree); }).join();
    rig.tick();
    CHECK (rig.editor->getFrame().getPage() == 1);
    CHECK (rig.editor->getFrame().getPart() == 1);

    rig.editor.reset();
    rig.open();
    CHECK (rig.editor->getFrame().getPage() == 1);
    CHECK (rig.editor->getFrame().getPart() == 1);
    CHECK (rig.editor->getFrame().currentPageComponent()->getComponentID() == "filter.upper");
}

TEST_CASE ("Frame: Ctrl/Cmd + 1 ... 7 select the pages; the part switch shows the part's tint and the banner follows Whole mode", "[ui][frame][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& ed = *rig.editor;
    for (int page = 0; page < 7; ++page)
    {
        CHECK (ed.keyPressed (juce::KeyPress ('1' + page, juce::ModifierKeys::commandModifier, 0)));
        CHECK (ed.getFrame().getPage() == page);
    }
    CHECK_FALSE (ed.keyPressed (juce::KeyPress ('8', juce::ModifierKeys::commandModifier, 0)));

    rig.set ("key.mode", 0.0f); // Whole
    rig.tick();
    ed.selectPage (0, 1);
    CHECK (ed.getFrame().getBanner().startsWith ("Upper is not heard in Whole mode"));
    ed.selectPage (0, 0);
    CHECK (ed.getFrame().getBanner().isEmpty());
    rig.set ("key.mode", 1.0f); // Dual
    rig.tick();
    ed.selectPage (0, 1);
    CHECK (ed.getFrame().getBanner().isEmpty());
}

TEST_CASE ("Product name: B-Side's own frame shows getName() split into company and product, and the project version", "[ui][frame][name][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto& block = rig.editor->getFrame().getProductBlock();
    CHECK (block.getProductName().fullName() == rig.proc.getName());
    CHECK (block.getProductName().company == "Exitium");
    CHECK (block.getProductName().product == "B-Side");
    CHECK (block.getProductName().version == JucePlugin_VersionString);
    const auto lines = block.getLines();
    CHECK (lines[0] == "EXITIUM");
    CHECK (lines[1] == "B-Side");
    CHECK (lines[2] == JucePlugin_VersionString);
    CHECK (block.getTitle() == rig.proc.getName() + ", version " + JucePlugin_VersionString);
    // Not a control: no mouse, no focus, no help text.
    bool onThis = true, onChildren = true;
    block.getInterceptsMouseClicks (onThis, onChildren);
    CHECK (! onThis);
    CHECK (! block.getWantsKeyboardFocus());
    CHECK (! block.getProperties().contains (ui::helpIdProperty()));
}

TEST_CASE ("Product name: the block lies inside the rail, below the last page button and above the help line, at 75, 100 and 200 %", "[ui][frame][name][layout][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& ed = *rig.editor;
    auto& frame = ed.getFrame();
    auto& block = frame.getProductBlock();
    auto& rail = frame.getRail();
    REQUIRE (rail.getNumChildComponents() > 0);
    auto* lastButton = rail.getChildComponent (rail.getNumChildComponents() - 1);
    const auto inEditor = [&] (juce::Component& c) { return ed.getLocalArea (&c, c.getLocalBounds()); };
    for (int percent : { 75, 100, 200 })
    {
        ed.setSizePercent (percent);
        for (const auto& [page, part] : allPages())
        {
            showPage (rig, page, part);
            INFO ("size " << percent << " %, page " << page << " part " << part);
            REQUIRE (block.isVisible());
            const auto b = inEditor (block), r = inEditor (rail), help = inEditor (frame.getHelpLine()), last = inEditor (*lastButton);
            CHECK (r.contains (b));
            CHECK (b.getY() >= last.getBottom());
            CHECK (b.getBottom() <= help.getY());
        }
    }
}

TEST_CASE ("Frame: the top bar writes exactly master.volume, master.limiter and master.limiter.ceiling", "[ui][frame][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    const auto& reg = rig.editor->getRegistry();
    int frameControls = 0;
    for (const auto& e : reg.entries())
        if (e.page == "frame")
        {
            ++frameControls;
            CHECK ((e.paramId == "master.volume" || e.paramId == "master.limiter" || e.paramId == "master.limiter.ceiling"));
        }
    CHECK (frameControls == 3);
}
