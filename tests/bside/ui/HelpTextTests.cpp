// B-Side's help texts (docs/architecture.md 9.9.10, "Help texts"): the plugin embeds docs/ui/bside-help-texts.md unchanged;
// each of B-Side's own 204 parameter IDs resolves to exactly one text; no entry names an unknown ID except `ui.*`; every
// `ui.*` the editor uses exists; every text is at most two sentences and 170 characters; the page hints exist.

#include <catch2/catch_test_macros.hpp>

#include "BSideEditorRig.h"
#include "BSideUiData.h"
#include "common/ui/HelpTexts.h"

#include <algorithm>
#include <functional>
#include <fstream>
#include <set>
#include <sstream>

using namespace bs::itest;
using vs::ui::HelpTexts;

namespace
{
std::string embedded() { return { bs_ui::bsidehelptexts_md, static_cast<size_t> (bs_ui::bsidehelptexts_mdSize) }; }

/** The lines of the file's "Page hints" section: "- Oscillators: the three ..." without the dash. */
std::vector<std::string> pageHintsOf (const std::string& markdown)
{
    std::vector<std::string> hints;
    std::istringstream in (markdown);
    std::string line;
    bool inSection = false;
    while (std::getline (in, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.rfind ("## ", 0) == 0)
            inSection = line.rfind ("## Page hints", 0) == 0;
        else if (inSection && line.rfind ("- ", 0) == 0)
            hints.push_back (line.substr (2));
    }
    return hints;
}
} // namespace

TEST_CASE ("Help texts: the plugin embeds docs/ui/bside-help-texts.md unchanged", "[ui][help][bside-ui]")
{
    std::ifstream in (BS_HELP_TEXTS_FILE, std::ios::binary);
    REQUIRE (in.good());
    std::stringstream ss;
    ss << in.rdbuf();
    CHECK (ss.str() == embedded());
}

TEST_CASE ("Help texts: every B-Side parameter has exactly one text; every entry names a parameter or a ui.* control; short texts", "[ui][help][bside-ui]")
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    const auto help = HelpTexts::parse (embedded());

    std::set<std::string> ids;
    int count = 0;
    for (auto* p : proc.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            ++count;
            const auto id = r->paramID.toStdString();
            ids.insert (id);
            INFO (id);
            CHECK (help.countOf (id) == 1);
        }
    CHECK (count == 204);
    CHECK (ids.size() == 204);

    for (const auto& e : help.entries())
    {
        INFO (e.id << " (line " << e.line << "): " << e.text);
        CHECK ((ids.count (e.id) == 1 || e.id.rfind ("ui.", 0) == 0));
        CHECK (HelpTexts::sentenceCount (e.text) >= 1);
        CHECK (HelpTexts::sentenceCount (e.text) <= 2);
        CHECK (HelpTexts::characterCount (e.text) <= 170);
        CHECK (help.countOf (e.id) == 1);
    }
    for (const char* id : { "ui.part", "ui.page", "ui.preset", "ui.output", "ui.size" })
        CHECK (help.countOf (id) == 1);
}

TEST_CASE ("Help texts: every help id the editor uses exists, on every page and part", "[ui][help][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    const auto help = HelpTexts::parse (embedded());
    std::set<std::string> used;
    int controls = 0;
    for (const auto& [page, part] : allPages())
    {
        showPage (rig, page, part);
        vs::itest::forEachVisible (*rig.editor, [&] (juce::Component& c) {
            if (! c.getProperties().contains (vs::ui::helpIdProperty()))
                return;
            ++controls;
            const auto id = c.getProperties()[vs::ui::helpIdProperty()].toString().toStdString();
            used.insert (id);
            INFO ("page " << page << " part " << part << ": help id " << id);
            CHECK (help.countOf (id) == 1);
            if (id.rfind ("ui.", 0) != 0)
                CHECK (c.getDescription().isNotEmpty()); // a parameter's control carries its text as the accessibility description
        });
    }
    CHECK (controls > 250);
    // and every ui.* id of the file is used by some component: the ones shown only in some states (the marks' lines and badges with a
    // table that marks every lane, hidden lines, the output settings) are counted too, visible or not. Lower's table sets the cutoff
    // from the note-on (ui.table_owned, ui.table_no_effect); Upper's only sweeps it from the control (ui.table_moved).
    REQUIRE (rig.proc.getPresets()
                 .setTable (0, { "bside-table 1", "[wave1]", "    adsr 0 9 a 9, wave pulse+gate =C5", "[pulse1]", "    set 100", "[filter]",
                                 "    cutoff 600, res 12, mode lp, route 1, volume 9" })
                 .isEmpty());
    REQUIRE (rig.proc.getPresets().setTable (1, { "bside-table 1", "[wave1]", "    wave pulse+gate", "[filter]", "    sweep -9 x9" }).isEmpty());
    std::function<void (juce::Component&)> walkAll = [&] (juce::Component& c) {
        if (c.getProperties().contains (vs::ui::helpIdProperty()))
            used.insert (c.getProperties()[vs::ui::helpIdProperty()].toString().toStdString());
        for (auto* child : c.getChildren())
            walkAll (*child);
    };
    for (const auto& [page, part] : allPages())
    {
        showPage (rig, page, part);
        rig.tick();
        walkAll (*rig.editor);
    }
    for (const auto& e : help.entries())
        if (e.id.rfind ("ui.", 0) == 0)
        {
            INFO ("help id " << e.id << " (line " << e.line << ") is in the file but no component uses it");
            CHECK (used.count (e.id) == 1);
        }
    // Every parameter's control carries its parameter's own text; the ui.* ids the shared pages and the frame use are among them.
    CHECK (used.count ("lower.osc1.wave") == 1);
    CHECK (used.count ("chip.clock") == 1);
    CHECK (used.count ("ui.part") == 1);
    for (const char* id : { "ui.table_owned", "ui.table_moved", "ui.table_no_effect" })
    {
        INFO (id);
        CHECK (help.countOf (id) == 1);
        CHECK (used.count (id) == 1);
    }
}

TEST_CASE ("Help texts: the page hints exist in the file and are what the help line shows on each page", "[ui][help][bside-ui]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const auto hints = pageHintsOf (embedded());
    REQUIRE (hints.size() == 7);
    EditorRig rig;
    const char* titles[] { "Oscillators", "Filter + Chip", "Table", "Play", "Arp + Seq", "Effects", "Browser" };
    for (int page = 0; page < 7; ++page)
    {
        showPage (rig, page, 0);
        rig.editor->getFrame().hoverHelp (nullptr);
        const auto shown = rig.editor->getFrame().getHelpLine().getText().toStdString();
        INFO ("page " << page << ": " << shown);
        CHECK (shown.rfind (std::string (titles[page]) + ":", 0) == 0);
        CHECK (std::find (hints.begin(), hints.end(), shown) != hints.end());
    }
}
