// Help texts (docs/architecture.md 9.3.8, 9.6): the parser rules, and the real file: every one of
// the 172 parameter IDs resolves to exactly one text, no entry names an unknown ID, every text is
// at most two sentences and 170 characters, and the plugin embeds exactly the file in docs/ui/.

#include <catch2/catch_test_macros.hpp>

#include "../integration/IntegrationRig.h"
#include "UiData.h"
#include "common/ui/HelpTexts.h"

#include <fstream>
#include <set>
#include <sstream>
#include <utility>

using vs::ui::HelpTexts;

namespace
{
std::string embedded() { return { vs_ui::helptexts_md, static_cast<size_t> (vs_ui::helptexts_mdSize) }; }
} // namespace

TEST_CASE ("Help texts: parser rules (entry lines, <part>. and NN expansion, everything else ignored)", "[ui][help]")
{
    const auto h = HelpTexts::parse ("# Title\n"
                                     "Some prose with - `not.an.entry`: inside.\n"
                                     "    - `indented.code`: ignored\n"
                                     "- `master.volume`: The overall volume.\n"
                                     "- `<part>.vcf.cutoff`: Brightness.\r\n"
                                     "- `seq.stepNN.note`: Pitch of step NN.\n"
                                     "- `broken entry without colon`\n"
                                     "- `<part>.` stands for `lower.`: prose, not an entry\n"
                                     "- `ui.size`: Window size.");
    CHECK (h.countOf ("master.volume") == 1);
    REQUIRE (h.find ("lower.vcf.cutoff") != nullptr);
    CHECK (*h.find ("lower.vcf.cutoff") == "Brightness."); // CR stripped
    CHECK (*h.find ("upper.vcf.cutoff") == "Brightness.");
    CHECK (h.find ("<part>.vcf.cutoff") == nullptr);
    CHECK (*h.find ("seq.step01.note") == "Pitch of step 1.");
    CHECK (*h.find ("seq.step16.note") == "Pitch of step 16.");
    CHECK (h.find ("seq.step17.note") == nullptr);
    CHECK (h.find ("not.an.entry") == nullptr);
    CHECK (h.find ("indented.code") == nullptr);
    CHECK (*h.find ("ui.size") == "Window size."); // last line without a newline
    CHECK (h.entries().size() == 1 + 2 + 16 + 1);

    CHECK (HelpTexts::sentenceCount ("One. Two.") == 2);
    CHECK (HelpTexts::sentenceCount ("About 2.5 Hz here.") == 1);
    CHECK (HelpTexts::sentenceCount ("Is it? Yes!") == 2);
    CHECK (HelpTexts::characterCount ("8' \xe2\x86\x92 1") == 6); // UTF-8 code points: 8 ' space arrow space 1
}

TEST_CASE ("Help texts: the plugin embeds docs/ui/help-texts.md unchanged", "[ui][help]")
{
    std::ifstream in (VS_HELP_TEXTS_FILE, std::ios::binary);
    REQUIRE (in.good());
    std::stringstream ss;
    ss << in.rdbuf();
    CHECK (ss.str() == embedded());
}

TEST_CASE ("Help texts: every parameter has exactly one text; every entry names a parameter or a ui.* control; short texts", "[ui][help]")
{
    juce::ScopedJuceInitialiser_GUI init;
    vs::VintageSynthProcessor proc;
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
    CHECK (count == 172);

    for (const auto& e : help.entries())
    {
        INFO (e.id << " (line " << e.line << "): " << e.text);
        CHECK ((ids.count (e.id) == 1 || e.id.rfind ("ui.", 0) == 0));
        CHECK (HelpTexts::sentenceCount (e.text) >= 1);
        CHECK (HelpTexts::sentenceCount (e.text) <= 2);
        CHECK (HelpTexts::characterCount (e.text) <= 170);
        CHECK (help.countOf (e.id) == 1);
    }
    // The interface items the editor uses exist.
    for (const char* id : { "ui.part", "ui.page", "ui.preset", "ui.output", "ui.size" })
        CHECK (help.countOf (id) == 1);
}

TEST_CASE ("Help texts: the save texts of docs/ui/save-design.md", "[ui][help]")
{
    const auto help = HelpTexts::parse (embedded());
    const std::pair<const char*, const char*> expected[] = {
        { "ui.save", "Stores the current program, not a cell you only selected, in its slot of your bank. From the factory bank or in no slot, it asks where to keep it." },
        { "ui.save_as", "Saves the current program, not a cell you only selected, or one tone: to a slot of your bank, a new bank or a file. The factory bank is never changed." },
        { "ui.init", "Starts a new sound: every parameter goes to its default. Nothing is saved or stored; unsaved changes are asked about first." },
        { "ui.bank", "The bank shown in the grid: the factory bank, which cannot be changed, or a bank file of yours." },
        { "ui.import_bank", "Shows a bank file of yours in the grid and loads its first program." },
        { "ui.export_bank", "Writes the 64 programs of the bank shown to a new bank file. The grid keeps showing this bank." },
        { "ui.save_tone", "Saves only the sound of the part you are editing, as a tone file. You can load it later into either part." },
        { "ui.current_program", "The program you hear now and where it is kept. A * means it has changes that are not saved there yet." },
        { "ui.save_what", "The program is both parts' sounds and all settings. A tone is the sound of one part only." },
        { "ui.save_where", "Where your version goes. Factory programs cannot be changed, so it goes into a bank of yours or a file of its own." },
        { "ui.save_name", "The name stored with the program. It is also suggested as the file name." },
        { "ui.save_slot", "The slot of your bank to save into. The program in it now is named beside it and will be replaced." },
    };
    for (const auto& [id, text] : expected)
    {
        INFO (id);
        REQUIRE (help.countOf (id) == 1);
        CHECK (*help.find (id) == text);
    }
}
