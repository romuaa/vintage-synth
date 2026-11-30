// The table text editor (docs/architecture.md 9.9.6, step E6): TableDraftModel over every cell of the event table with an
// injected check, the same through the real editor with the processor and its PresetManager, Apply's effect on the sound (and a
// refused Apply leaving the render bit-identical), the limits, line ends, columns in characters, the modified marker and the host
// notification, the keys, the tokeniser, the goldens of the editor's states, paint allocations of its components.
//
// The sound is compared against a second processor that never had an editor (its table set by PresetManager::setTable directly),
// so a test of "Apply changed the sound" does not compare the editor with itself.

#include <catch2/catch_test_macros.hpp>

#include "../../seq_unit/AllocationCounter.h"
#include "../../support/ui/NullGraphicsContext.h"
#include "../unit/TableTestUtil.h"
#include "BSideEditorRig.h"
#include "bside/program/TableReader.h"
#include "bside/ui/TableDrafts.h"
#include "bside/ui/TablePage.h"
#include "bside/ui/TableTextEditor.h"
#include "bside/ui/TableTokeniser.h"
#include "bside/ui/models/TableDraftModel.h"
#include "common/presets/PresetModel.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>

using namespace bs::itest;
using namespace vs::itest;
namespace model = bs::ui::model;
namespace prg = vs::bside::program;

namespace
{
// ---- tables ---------------------------------------------------------------------------------------------------------------

const char* kA = bst::kArpeggio;
const char* kB = bst::kPulseLead;
/** The arpeggio with two mistakes, as the wireframe 03d: an unknown command on line 7, a delay out of range on line 10. */
const char* kTwoMistakes = R"(bside-table 1
[wave1]
    wave pulse+gate +0 ticks 0
loop:
    pitch +0
    pitch +4
    pich +7
    jump loop
release:
    pitch +3 ticks 300
    jump loop
[pulse1]
    set 25%
)";

std::vector<std::string> linesOf (const char* text) { return model::linesOfText (text); }

std::string readerCheck (const std::vector<std::string>& lines)
{
    const auto r = std::make_unique<prg::ReadResult> (prg::readTable (model::joinLines (lines)));
    return r->ok ? std::string() : r->message();
}

model::AppliedTable appliedTable (const char* text, std::uint32_t gen, std::string error = {})
{
    model::AppliedTable a;
    a.lines = text != nullptr ? linesOf (text) : std::vector<std::string>();
    a.generation = gen;
    a.error = std::move (error);
    return a;
}

/** The JUCE-free model with the reader as its injected check; counts the checks. */
struct ModelRig
{
    bs::ui::TableDraft draft;
    int checks = 0;
    std::unique_ptr<model::TableDraftModel> m;
    ModelRig() { reopen(); }
    void reopen()
    {
        m = std::make_unique<model::TableDraftModel> (draft, [this] (const std::vector<std::string>& l) {
            ++checks;
            return readerCheck (l);
        }, 1024, 32768u);
    }
    void type (const char* text, double& clock)
    {
        m->textChanged (text);
        settle (clock);
    }
    void settle (double& clock)
    {
        for (int i = 0; i < 10; ++i)
            m->idle (clock += 20.0);
    }
};

// ---- the editor through the processor --------------------------------------------------------------------------------------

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

bs::ui::TableTextEditor& textEditor (EditorRig& rig, int part)
{
    showPage (rig, 2, part);
    return rig.editor->getTablePage (part).getTextEditor();
}

void settle (EditorRig& rig)
{
    for (int i = 0; i < 10; ++i)
        rig.tick();
}

juce::String docText (bs::ui::TableTextEditor& ed) { return ed.getDocument().getAllContent(); }
juce::String textOf (const std::vector<std::string>& lines) { return juce::String::fromUTF8 (vs::presets::joinTableLines (lines).c_str()); }
juce::String textOf (const char* table) { return textOf (linesOf (table)); }

/** Replaces the whole text as a paste does (one edit through the code component's text input). */
void paste (bs::ui::TableTextEditor& ed, const juce::String& text)
{
    auto& code = ed.getCodeEditor();
    code.selectAll();
    code.insertTextAtCaret (text);
}

juce::MemoryBlock stateOf (juce::AudioProcessor& p)
{
    juce::MemoryBlock b;
    p.getStateInformation (b);
    return b;
}

bool sameBytes (const juce::MemoryBlock& a, const juce::MemoryBlock& b) { return a.getSize() == b.getSize() && std::memcmp (a.getData(), b.getData(), a.getSize()) == 0; }

/** A note on Lower's key 60 for 4096 samples (blocks of 512), the raw output. */
std::vector<float> renderNote (juce::AudioProcessor& p)
{
    std::vector<float> out;
    for (int block = 0; block < 8; ++block)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        buffer.clear();
        juce::MidiBuffer midi;
        if (block == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, static_cast<juce::uint8> (100)), 0);
        p.processBlock (buffer, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.insert (out.end(), buffer.getReadPointer (ch), buffer.getReadPointer (ch) + 512);
    }
    return out;
}

bool sameRender (const std::vector<float>& a, const std::vector<float>& b)
{
    return a.size() == b.size() && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
}

struct ReferenceProcessor
{
    bs::BSideProcessor proc;
    ReferenceProcessor()
    {
        proc.setNonRealtime (false);
        proc.setPlayConfigDetails (0, 2, 48000.0, 512);
        proc.prepareToPlay (48000.0, 512);
    }
};

/** Counts the host notifications that non-parameter state changed (what a host marks its project dirty on). */
struct StateNotifications final : juce::AudioProcessorListener
{
    explicit StateNotifications (juce::AudioProcessor& p) : proc (p) { proc.addListener (this); }
    ~StateNotifications() override { proc.removeListener (this); }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { count += d.nonParameterStateChanged ? 1 : 0; }
    juce::AudioProcessor& proc;
    int count = 0;
};

/** A state of `p` in which Lower's saved table cannot be read (as a session written by a later version, or damaged). */
juce::MemoryBlock stateWithBrokenLowerTable (juce::AudioProcessor& p)
{
    const auto block = stateOf (p);
    auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), static_cast<int> (block.getSize()));
    REQUIRE (xml != nullptr);
    auto* tables = xml->getChildByName ("Tables");
    REQUIRE (tables != nullptr);
    tables->setAttribute ("lower", juce::String ("bside-table 1\n[wave1]\nfrobnicate\n"));
    juce::MemoryBlock out;
    juce::AudioProcessor::copyXmlToBinary (*xml, out);
    return out;
}

/** The key dispatch of a plugin window (ComponentPeer::handleKeyPress) for a key pressed while the code component has the
    focus: its key listener (the table text editor) first, then the code component itself. True when the key was used. */
bool pressInText (bs::ui::TableTextEditor& ed, const juce::KeyPress& key)
{
    if (ed.takeKey (key))
        return true;
    return ed.getCodeEditor().keyPressed (key);
}
} // namespace

// ==== Text to lines, columns ====================================================================================================

TEST_CASE ("Table text: CR LF and a lone CR become LF; lines split as presets::splitTableText", "[bside-ui][table-editor]")
{
    CHECK (model::linesOfText ("") == std::vector<std::string> {});
    CHECK (model::linesOfText ("a") == std::vector<std::string> { "a" });
    CHECK (model::linesOfText ("a\n") == std::vector<std::string> { "a" });
    CHECK (model::linesOfText ("a\n\n") == std::vector<std::string> { "a", "" });
    CHECK (model::linesOfText ("\n") == std::vector<std::string> { "" });
    CHECK (model::linesOfText ("a\r\nb\r\n") == std::vector<std::string> { "a", "b" });
    CHECK (model::linesOfText ("a\rb\r") == std::vector<std::string> { "a", "b" });
    CHECK (model::linesOfText ("a\r\rb") == std::vector<std::string> { "a", "", "b" });
    CHECK (model::linesOfText ("a\n\r\nb") == std::vector<std::string> { "a", "", "b" });

    // equal to the preset code's split on LF text within the limits (random texts of short lines, empty lines included)
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    const auto& instrument = proc.getPresets().getSchema().instrument();
    std::mt19937 rng (61);
    for (int n = 0; n < 500; ++n)
    {
        std::string text;
        const int length = static_cast<int> (rng() % 300);
        for (int i = 0; i < length; ++i)
        {
            const auto r = rng() % 8;
            text += r == 0 ? '\n' : static_cast<char> ('a' + static_cast<int> (r));
        }
        std::vector<std::string> theirs;
        REQUIRE (vs::presets::splitTableText (instrument, juce::String::fromUTF8 (text.c_str()), theirs).isEmpty());
        CHECK (model::linesOfText (text) == theirs);
        CHECK (model::joinLines (theirs) == vs::presets::joinTableLines (theirs));
        CHECK (model::tableBytes (theirs) == model::joinLines (theirs).size());
    }
}

TEST_CASE ("Table text: reader byte columns become character columns on lines with non-ASCII text", "[bside-ui][table-editor]")
{
    CHECK (model::characterColumn ("abc", 1) == 1);
    CHECK (model::characterColumn ("abc", 3) == 3);
    CHECK (model::characterColumn ("\xc3\xa4" "bc", 3) == 2);          // a two-byte character before byte 3
    CHECK (model::characterColumn ("\xe2\x82\xac" "x", 4) == 2);       // three bytes
    CHECK (model::characterColumn ("\xf0\x9f\x8e\xb5" "x", 5) == 2);   // four bytes
    CHECK (model::characterColumn ("ab", 5) == 5);                      // past the end: one column per missing byte

    // Through the model: a comment of two-byte characters makes the line longer than the reader's 200 bytes; the reader reports
    // the byte column 201, the user sees the character there.
    ModelRig r;
    double clock = 0.0;
    r.m->open (appliedTable (kA, 1));
    std::string comment;
    for (int i = 0; i < 120; ++i)
        comment += "\xc3\xa9"; // e with an acute accent
    const std::string line = "    pitch +4 # " + comment;
    std::string text = std::string (kA) + line + "\n";
    r.type (text.c_str(), clock);
    REQUIRE_FALSE (r.m->mistakes().empty());
    const auto& m = r.m->mistakes().front();
    INFO (m.text());
    CHECK (m.line == 14);
    CHECK (m.byteColumn > 15);
    CHECK (m.column == model::characterColumn (line, m.byteColumn));
    CHECK (m.column < m.byteColumn);                         // the conversion took place
    CHECK (m.text().find ("column " + std::to_string (m.column) + ":") != std::string::npos);

    // the token end of a non-ASCII token: the underline ends after its characters, not its bytes
    ModelRig t;
    t.m->open (appliedTable (kA, 1));
    std::string bad = std::string (kA);
    bad.replace (bad.find ("pitch +4"), 8, "p\xc3\xaft\xc3\xa7h +4"); // an unknown command with two two-byte characters
    t.type (bad.c_str(), clock);
    REQUIRE_FALSE (t.m->mistakes().empty());
    const auto& u = t.m->mistakes().front();
    INFO (u.text());
    CHECK (u.line == 6);
    CHECK (u.column == 5);
    CHECK (u.endColumn == 10); // "p", "i-diaeresis", "t", "c-cedilla", "h": five characters
}

// ==== The model over the event table ============================================================================================

TEST_CASE ("Table draft model: opening (no draft, a draft, a draft over a moved generation) and window close / reopen", "[bside-ui][table-editor]")
{
    double clock = 0.0;
    ModelRig r;
    SECTION ("no draft: the applied table, applied, no bar")
    {
        CHECK (r.m->open (appliedTable (kA, 3)) == linesOf (kA));
        CHECK (r.m->status() == model::DraftStatus::applied);
        CHECK (r.m->bar() == model::DraftBar::none);
        CHECK_FALSE (r.draft.edited);
    }
    SECTION ("a draft: its text, edited; the undo history is the editor's, the draft survives a reopen")
    {
        r.m->open (appliedTable (kA, 3));
        r.type (kB, clock);
        CHECK (r.draft.edited);
        CHECK (r.draft.lines == linesOf (kB));
        CHECK (r.draft.generation == 3);
        r.reopen(); // the window closes and opens again: a new model on the processor's draft
        CHECK (r.m->open (appliedTable (kA, 3)) == linesOf (kB));
        CHECK (r.m->status() == model::DraftStatus::edited);
        CHECK (r.m->bar() == model::DraftBar::none);
    }
    SECTION ("a draft and a new table with different lines while the window was closed: the bar")
    {
        r.m->open (appliedTable (kA, 3));
        r.type (kB, clock);
        r.reopen();
        CHECK (r.m->open (appliedTable (bst::kSnare, 4)) == linesOf (kB));
        CHECK (r.m->bar() == model::DraftBar::newTable);
        CHECK (r.draft.edited);
    }
    SECTION ("a draft and the same table reselected while the window was closed: adopted, no bar")
    {
        r.m->open (appliedTable (kA, 3));
        r.type (kB, clock);
        r.reopen();
        CHECK (r.m->open (appliedTable (kA, 9)) == linesOf (kB));
        CHECK (r.m->bar() == model::DraftBar::none);
        CHECK (r.draft.generation == 9);
    }
    SECTION ("a draft that equals the table applied now is no draft")
    {
        r.m->open (appliedTable (kA, 3));
        r.type (kB, clock);
        r.reopen();
        CHECK (r.m->open (appliedTable (kB, 4)) == linesOf (kB));
        CHECK (r.m->status() == model::DraftStatus::applied);
        CHECK_FALSE (r.draft.edited);
    }
}

TEST_CASE ("Table draft model: a new table arrives (different lines, the same lines) with and without a draft; Show, Keep", "[bside-ui][table-editor]")
{
    double clock = 0.0;
    ModelRig r;
    r.m->open (appliedTable (kA, 1));
    SECTION ("not edited, different lines: the text is replaced")
    {
        CHECK (r.m->tableArrived (appliedTable (kB, 2)) == model::TableDraftModel::Arrival::replaceText);
        CHECK (r.m->lines() == linesOf (kB));
        CHECK (r.m->appliedGeneration() == 2);
        CHECK (r.m->bar() == model::DraftBar::none);
    }
    SECTION ("not edited, the same lines: nothing visible")
    {
        CHECK (r.m->tableArrived (appliedTable (kA, 2)) == model::TableDraftModel::Arrival::nothing);
        CHECK (r.m->appliedGeneration() == 2);
    }
    SECTION ("edited, the same lines: the generation is adopted, no bar")
    {
        r.type (kB, clock);
        CHECK (r.m->tableArrived (appliedTable (kA, 2)) == model::TableDraftModel::Arrival::nothing);
        CHECK (r.m->bar() == model::DraftBar::none);
        CHECK (r.draft.generation == 2);
        CHECK (r.m->lines() == linesOf (kB));
    }
    SECTION ("edited, different lines: the draft is kept and the bar shows; Show replaces the draft")
    {
        r.type (kB, clock);
        CHECK (r.m->tableArrived (appliedTable (bst::kSnare, 2)) == model::TableDraftModel::Arrival::bar);
        CHECK (r.m->bar() == model::DraftBar::newTable);
        CHECK (r.m->lines() == linesOf (kB));
        CHECK (r.draft.lines == linesOf (kB));
        CHECK (r.m->showNewTable() == linesOf (bst::kSnare));
        CHECK (r.m->bar() == model::DraftBar::none);
        CHECK_FALSE (r.draft.edited);
        CHECK (r.m->status() == model::DraftStatus::applied);
    }
    SECTION ("edited, different lines: Keep closes the bar; Apply then applies the draft over the new table")
    {
        r.type (kB, clock);
        r.m->tableArrived (appliedTable (bst::kSnare, 2));
        r.m->keepMyEdits();
        CHECK (r.m->bar() == model::DraftBar::none);
        CHECK (r.draft.edited);
        CHECK (r.draft.generation == 2);
        std::vector<std::string> given;
        const auto refused = r.m->apply ([&] (const std::vector<std::string>& l) { given = l; return std::string(); },
                                         [&] { return appliedTable (kB, 3); });
        CHECK (refused.empty());
        CHECK (given == linesOf (kB));
        CHECK (r.m->appliedGeneration() == 3);
    }
    SECTION ("Revert while the bar shows: the bar closes once the text equals the applied table")
    {
        r.type (kB, clock);
        r.m->tableArrived (appliedTable (bst::kSnare, 2));
        r.m->textChanged (model::joinLines (r.m->appliedLines())); // what Revert puts in the document
        CHECK (r.m->bar() == model::DraftBar::none);
        CHECK_FALSE (r.draft.edited);
    }
    SECTION ("Clear while the bar shows: the bar stays until Apply")
    {
        r.type (kB, clock);
        r.m->tableArrived (appliedTable (bst::kSnare, 2));
        r.type ("", clock);
        CHECK (r.m->bar() == model::DraftBar::newTable);
        r.m->apply ([] (const std::vector<std::string>&) { return std::string(); }, [] { return appliedTable (nullptr, 3); });
        CHECK (r.m->bar() == model::DraftBar::none);
    }
    SECTION ("edited, and the new table equals the draft: nothing is edited any more")
    {
        r.type (kB, clock);
        CHECK (r.m->tableArrived (appliedTable (kB, 2)) == model::TableDraftModel::Arrival::nothing);
        CHECK_FALSE (r.draft.edited);
        CHECK (r.m->status() == model::DraftStatus::applied);
    }
}

TEST_CASE ("Table draft model: Apply with and without mistakes, a refusal, Clear + Apply, undo back to the applied text", "[bside-ui][table-editor]")
{
    double clock = 0.0;
    ModelRig r;
    r.m->open (appliedTable (kA, 1));
    int calls = 0;
    std::vector<std::string> given;
    const auto setter = [&] (const std::vector<std::string>& l) {
        ++calls;
        given = l;
        return std::string();
    };
    SECTION ("without mistakes: setTable gets the lines, the draft is cleared, the new generation adopted, the text stays")
    {
        r.type (kB, clock);
        CHECK (r.m->canApply());
        CHECK (r.m->apply (setter, [] { return appliedTable (kB, 2); }).empty());
        CHECK (calls == 1);
        CHECK (given == linesOf (kB));
        CHECK_FALSE (r.draft.edited);
        CHECK (r.m->lines() == linesOf (kB));
        CHECK (r.m->appliedGeneration() == 2);
        CHECK (r.m->status() == model::DraftStatus::applied);
        // the generation of our own Apply arrives on the next tick: it is already adopted, nothing happens
        CHECK (r.m->tableArrived (appliedTable (kB, 2)) == model::TableDraftModel::Arrival::nothing);
    }
    SECTION ("with mistakes: listed, Apply unavailable, setTable never called, the draft stays")
    {
        r.type (kTwoMistakes, clock);
        CHECK (r.m->status() == model::DraftStatus::mistakes);
        CHECK (r.m->totalMistakes() == 2);
        REQUIRE (r.m->mistakes().size() == 2);
        CHECK (r.m->mistakes()[0].line == 7);
        CHECK (r.m->mistakes()[0].column == 5);
        CHECK (r.m->mistakes()[0].endColumn == 9);
        CHECK (r.m->mistakes()[1].line == 10);
        CHECK_FALSE (r.m->canApply());
        CHECK_FALSE (r.m->apply (setter, [] { return appliedTable (kB, 2); }).empty());
        CHECK (calls == 0);
        CHECK (r.draft.edited);
        CHECK (r.m->appliedGeneration() == 1);
    }
    SECTION ("a waiting check runs first: Apply right after typing a mistake refuses")
    {
        r.m->textChanged (kTwoMistakes);
        CHECK (r.m->checkPending());
        CHECK (r.m->canApply()); // the button: the last check found nothing
        CHECK_FALSE (r.m->apply (setter, [] { return appliedTable (kB, 2); }).empty());
        CHECK (calls == 0);
        CHECK (r.m->totalMistakes() == 2);
    }
    SECTION ("setTable refuses: its message is listed and nothing changes")
    {
        r.type (kB, clock);
        CHECK (r.m->apply ([] (const std::vector<std::string>&) { return std::string ("no"); }, [] { return appliedTable (kB, 2); }) == "no");
        CHECK (r.draft.edited);
        CHECK (r.m->appliedGeneration() == 1);
        REQUIRE (r.m->mistakes().size() == 1);
        CHECK (r.m->mistakes()[0].text() == "no");
    }
    SECTION ("Clear + Apply: the empty text is valid without running the check or the reader, and applies no table")
    {
        const int before = r.checks;
        r.type ("", clock);
        CHECK (r.checks == before);
        CHECK (r.m->checksRun() > 0);
        CHECK (r.m->canApply());
        CHECK (r.m->apply (setter, [] { return appliedTable (nullptr, 2); }).empty());
        CHECK (given.empty());
        CHECK (calls == 1);
    }
    SECTION ("undo back to the applied text: no draft")
    {
        r.type (kB, clock);
        r.type (kA, clock);
        CHECK_FALSE (r.draft.edited);
        CHECK (r.m->status() == model::DraftStatus::applied);
    }
}

TEST_CASE ("Table draft model: the session error bar, with and without a draft; it wins over the new-table bar", "[bside-ui][table-editor]")
{
    double clock = 0.0;
    ModelRig r;
    SECTION ("without a draft: empty text, the red bar, until an apply replaces the table")
    {
        CHECK (r.m->open (appliedTable (nullptr, 5, "The session's lower table: line 3, column 1: unknown command")).empty());
        CHECK (r.m->bar() == model::DraftBar::sessionError);
        r.type (kA, clock);
        r.m->apply ([] (const std::vector<std::string>&) { return std::string(); }, [] { return appliedTable (kA, 6); });
        CHECK (r.m->bar() == model::DraftBar::none);
    }
    SECTION ("with a draft: the draft is kept, the red bar shows instead of the new-table bar")
    {
        r.m->open (appliedTable (kA, 1));
        r.type (kB, clock);
        CHECK (r.m->tableArrived (appliedTable (nullptr, 2, "broken")) == model::TableDraftModel::Arrival::bar);
        CHECK (r.m->bar() == model::DraftBar::sessionError);
        CHECK (r.draft.lines == linesOf (kB));
        CHECK (r.m->lines() == linesOf (kB));
    }
}

TEST_CASE ("Table draft model: the check runs once, 150 ms after the last change, on the editor's ticks", "[bside-ui][table-editor]")
{
    ModelRig r;
    r.m->open (appliedTable (kA, 1));
    const int base = r.m->checksRun();
    r.m->textChanged (kTwoMistakes);
    CHECK_FALSE (r.m->idle (1000.0)); // the first tick after the change starts the wait
    CHECK_FALSE (r.m->idle (1100.0));
    CHECK_FALSE (r.m->idle (1149.0));
    r.m->textChanged (kTwoMistakes); // another key: the wait starts again
    CHECK_FALSE (r.m->idle (1160.0));
    CHECK_FALSE (r.m->idle (1300.0));
    CHECK (r.m->checksRun() == base);
    CHECK (r.m->idle (1310.0));
    CHECK (r.m->checksRun() == base + 1);
    CHECK_FALSE (r.m->idle (2000.0));
    CHECK (r.m->checksRun() == base + 1);
    CHECK (r.m->totalMistakes() == 2);
}

TEST_CASE ("Table draft model: more than 8 mistakes keeps 8 and counts the rest", "[bside-ui][table-editor]")
{
    double clock = 0.0;
    ModelRig r;
    r.m->open (appliedTable (kA, 1));
    std::string text = "bside-table 1\n[wave1]\n";
    for (int i = 0; i < 12; ++i)
        text += "    frob " + std::to_string (i) + "\n";
    r.type (text.c_str(), clock);
    CHECK (r.m->mistakes().size() == 8);
    CHECK (r.m->totalMistakes() == 12);
}

// ==== Limits through the real check (shape + instrument validator) ===============================================================

TEST_CASE ("Table text limits: 1024 lines and 32 768 bytes are accepted, one more of either is a mistake", "[bside-ui][table-editor]")
{
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    const auto& instrument = proc.getPresets().getSchema().instrument();
    REQUIRE (instrument.maxTableLines == 1024);
    REQUIRE (instrument.maxTableBytes == 32768u);
    bs::ui::TableDraft draft;
    model::TableDraftModel m (draft, [&] (const std::vector<std::string>& l) { return vs::presets::validateTableLines (instrument, l).toStdString(); },
                              instrument.maxTableLines, instrument.maxTableBytes);
    m.open (appliedTable (kA, 1));
    const auto check = [&] (const std::vector<std::string>& lines) {
        m.textChanged (model::joinLines (lines));
        m.checkNow();
    };

    std::vector<std::string> lines { "bside-table 1" };
    while (lines.size() < 1024)
        lines.push_back ("# c");
    check (lines);
    CHECK (m.lineCount() == 1024);
    CHECK (m.mistakes().empty());
    CHECK_FALSE (m.overLimit());
    lines.push_back ("# c");
    check (lines);
    CHECK (m.lineCount() == 1025);
    REQUIRE (m.mistakes().size() == 1);
    CHECK (m.mistakes()[0].line == 0);
    CHECK (m.mistakes()[0].text() == "The table has more than 1024 lines.");
    CHECK (m.overLimit());
    CHECK_FALSE (m.canApply());

    // bytes: the header, lines of 199 bytes (200 with the line end), and one line that makes exactly 32 768
    std::vector<std::string> big { "bside-table 1" };
    std::size_t bytes = 14;
    while (bytes + 200 <= 32768)
    {
        big.push_back ("#" + std::string (198, 'x'));
        bytes += 200;
    }
    big.push_back ("#" + std::string (32768 - bytes - 2, 'y'));
    check (big);
    CHECK (m.byteCount() == 32768u);
    CHECK (m.mistakes().empty());
    big.back() += "y";
    check (big);
    CHECK (m.byteCount() == 32769u);
    REQUIRE (m.mistakes().size() == 1);
    CHECK (m.mistakes()[0].text() == "The table is longer than 32768 bytes.");
    CHECK_FALSE (m.canApply());
}

// ==== The tokeniser =============================================================================================================

namespace
{
std::vector<bs::ui::TableSpan> spansOf (const juce::String& line)
{
    std::vector<juce::juce_wchar> chars;
    for (auto c : line)
        chars.push_back (c);
    std::vector<bs::ui::TableSpan> spans;
    bs::ui::tokeniseTableLine (chars.data(), static_cast<int> (chars.size()), spans);
    return spans;
}

bs::ui::TableToken kindAt (const juce::String& line, int index)
{
    for (const auto& s : spansOf (line))
        if (index >= s.start && index < s.end)
            return s.token;
    return bs::ui::TableToken::Plain;
}
} // namespace

TEST_CASE ("Table tokeniser: every command, the header, sections, labels, numbers, notes and comments", "[bside-ui][table-editor]")
{
    using bs::ui::TableToken;
    for (const char* command : { "wave", "pitch", "gate", "adsr", "set", "sweep", "pingpong", "cutoff", "res", "volume", "mode", "route", "jump",
                                 "repeat", "end", "lead", "ad", "sr", "gateoff", "firstwave" })
    {
        INFO (command);
        CHECK (kindAt (juce::String ("    ") + command + " 1", 4) == TableToken::Command);
        CHECK (kindAt (juce::String ("    set 1, ") + command, 11) == TableToken::Command); // after a comma
    }
    CHECK (kindAt ("bside-table 1", 0) == TableToken::Header);
    CHECK (kindAt ("bside-table 1", 12) == TableToken::Header);
    for (const char* section : { "[wave1]", "[wave2]", "[wave3]", "[pulse1]", "[pulse2]", "[pulse3]", "[filter]", "[restart]" })
        CHECK (kindAt (section, 1) == TableToken::Section);
    CHECK (kindAt ("loop:", 0) == TableToken::Label);
    CHECK (kindAt ("release:", 3) == TableToken::Label);
    CHECK (kindAt ("    jump loop", 9) == TableToken::Plain); // a label used, not defined
    CHECK (kindAt ("    wave pulse+gate +0 ticks 0", 9) == TableToken::Plain);
    CHECK (kindAt ("    wave pulse+gate +0 ticks 0", 20) == TableToken::Number);
    CHECK (kindAt ("    wave pulse+gate +0 ticks 0", 23) == TableToken::Command); // ticks
    CHECK (kindAt ("    wave pulse+gate +0 ticks 0", 29) == TableToken::Number);
    CHECK (kindAt ("    sweep -96 x16", 10) == TableToken::Number);
    CHECK (kindAt ("    sweep -96 x16", 14) == TableToken::Number);
    CHECK (kindAt ("    set 25%", 8) == TableToken::Number);
    CHECK (kindAt ("    wave noise+gate =C#7", 22) == TableToken::Number); // the '#' of a note is not a comment
    CHECK (kindAt ("    wave noise+gate =C#7 # a comment", 27) == TableToken::Comment);
    CHECK (kindAt ("    pitch +4 # x", 13) == TableToken::Comment);
    CHECK (kindAt ("# only a comment", 5) == TableToken::Comment);
    CHECK (kindAt ("    pich +7", 4) == TableToken::Plain); // a misspelt command is plain: the check lists it
    CHECK (bs::ui::firstTokenOf ("  [wave1]") == TableToken::Section);
    CHECK (bs::ui::firstTokenOf ("   ") == TableToken::Plain);

    // the example tables: every line is covered exactly, every span is non-empty
    for (const char* table : bst::kExamples)
        for (const auto& line : linesOf (table))
        {
            const auto s = juce::String::fromUTF8 (line.c_str());
            const auto spans = spansOf (s);
            int at = 0;
            for (const auto& span : spans)
            {
                CHECK (span.start == at);
                CHECK (span.end > span.start);
                at = span.end;
            }
            CHECK (at == s.length());
        }
}

TEST_CASE ("Table tokeniser: random input (any code point, malformed text) is covered exactly and never read out of bounds", "[bside-ui][table-editor]")
{
    std::mt19937 rng (6);
    const std::uint32_t alphabet[] = { ' ', '\t', '#', ',', '[', ']', ':', '=', '+', '-', 'x', '%', '~', 'C', 'c', 'a', '1', '9', 0, 0xd800, 0x10ffff, 0xffffffffu, 0xe9 };
    std::vector<bs::ui::TableSpan> spans;
    for (int n = 0; n < 20000; ++n)
    {
        const int length = static_cast<int> (rng() % 64);
        // exactly `length` elements on the heap: AddressSanitizer (the sanitizer tier) catches any read past them
        std::vector<juce::juce_wchar> line (static_cast<size_t> (length));
        for (auto& c : line)
            c = static_cast<juce::juce_wchar> ((rng() % 3 == 0) ? static_cast<std::uint32_t> (rng()) : alphabet[rng() % (sizeof (alphabet) / sizeof (alphabet[0]))]);
        bs::ui::tokeniseTableLine (line.empty() ? nullptr : line.data(), length, spans);
        int at = 0;
        for (const auto& s : spans)
        {
            REQUIRE (s.start == at);
            REQUIRE (s.end > s.start);
            REQUIRE (static_cast<int> (s.token) >= 0);
            REQUIRE (static_cast<int> (s.token) < bs::ui::kTableTokenKinds);
            at = s.end;
        }
        REQUIRE (at == length);
    }
    // random bytes as a C string
    for (int n = 0; n < 2000; ++n)
    {
        char bytes[80];
        for (auto& b : bytes)
            b = static_cast<char> (rng() % 255 + 1);
        bytes[rng() % 80] = '\0';
        (void) bs::ui::firstTokenOf (bytes);
    }
}

TEST_CASE ("Table tokeniser: the code editor's tokens equal the line tokeniser's spans, CR LF and CR included", "[bside-ui][table-editor]")
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::CodeDocument doc;
    bs::ui::TableCodeTokeniser tokeniser (juce::Colours::orange);
    const juce::String text = juce::String (kTwoMistakes).replace ("loop:\n", "loop:\r\n").replace ("[pulse1]\n", "[pulse1]\r") + "    set 1 # \xc3\xa9t\xc3\xa9";
    doc.replaceAllContent (text);
    REQUIRE (tokeniser.getDefaultColourScheme().types.size() == bs::ui::kTableTokenKinds);
    juce::CodeDocument::Iterator it (doc);
    for (int line = 0; line < doc.getNumLines(); ++line)
    {
        const auto lineText = doc.getLine (line).trimCharactersAtEnd ("\r\n");
        const auto expected = spansOf (lineText);
        size_t k = 0;
        int index = 0;
        while (! it.isEOF() && it.getLine() == line && index < lineText.length())
        {
            const int before = it.getPosition();
            const int type = tokeniser.readNextToken (it);
            REQUIRE (it.getPosition() > before);
            REQUIRE (k < expected.size());
            CHECK (type == static_cast<int> (expected[k].token));
            CHECK (it.getPosition() - before == expected[k].end - expected[k].start);
            index += it.getPosition() - before;
            ++k;
        }
        CHECK (k == expected.size());
        while (! it.isEOF() && it.getLine() == line)
        {
            CHECK (tokeniser.readNextToken (it) == static_cast<int> (bs::ui::TableToken::Plain)); // the line end
        }
    }
}

// ==== The real editor with the processor ========================================================================================

TEST_CASE ("Table editor: opens on the applied table; typing makes a draft in the processor; mistakes listed 150 ms later", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    REQUIRE_FALSE (pm.currentTable (0).empty());
    CHECK (docText (ed) == textOf (pm.currentTable (0)));
    CHECK (ed.getStatusText() == "Applied: this is what you hear");
    CHECK_FALSE (ed.getApplyButton().isEnabled());
    CHECK_FALSE (ed.getRevertButton().isEnabled());
    CHECK (ed.getClearButton().isEnabled());
    CHECK_FALSE (ed.isBarShowing());
    CHECK (ed.getSizeText() == juce::String (pm.currentTable (0).size()) + " lines, " + juce::String (vs::presets::joinTableLines (pm.currentTable (0)).size())
                                   + " bytes (at most 1024 lines and 32 768 bytes)");
    CHECK (ed.getCodeEditor().getCharacterBounds ({ ed.getDocument(), 0, 0 }).getX() == ed.getGutterWidth()); // the marks' gutter
    CHECK (ed.getGutterWidth() > 0);

    paste (ed, textOf (kTwoMistakes));
    auto& draft = rig.proc.getTableDrafts().of (0);
    CHECK (draft.edited);
    CHECK (draft.lines == linesOf (kTwoMistakes));
    CHECK (ed.getStatusText() == "Edited, not applied");
    rig.tick();
    CHECK (ed.getModel().totalMistakes() == 0); // not yet: 150 ms after the last change
    settle (rig);
    CHECK (ed.getStatusText() == "Not applied: 2 mistakes");
    CHECK_FALSE (ed.getApplyButton().isEnabled());
    CHECK (ed.getRevertButton().isEnabled());
    REQUIRE (ed.getMistakeRows() == 2);
    CHECK (ed.getMistakeRowText (0).startsWith ("line 7, column 5: "));
    CHECK (ed.getMistakeRowText (1).startsWith ("line 10, column "));
    REQUIRE (ed.getMarkCount() == 2);
    // the mark underlines "pich" (line 7, characters 5 to 8) where the code component draws it
    const auto& code = ed.getCodeEditor();
    const auto from = code.getCharacterBounds ({ ed.getDocument(), 6, 4 });
    const auto to = code.getCharacterBounds ({ ed.getDocument(), 6, 8 });
    const auto underline = ed.getUnderline (0);
    CHECK (underline.getX() == code.getX() + from.getX());
    CHECK (underline.getRight() == code.getX() + to.getX());
    CHECK (underline.getY() >= code.getY() + from.getY());
    CHECK (underline.getBottom() <= code.getY() + from.getBottom());

    // a click on a message (or Return on the list) puts the caret there
    ed.jumpTo (0);
    CHECK (code.getCaretPos().getLineNumber() == 6);
    CHECK (code.getCaretPos().getIndexInLine() == 4);
    ed.jumpTo (1);
    CHECK (code.getCaretPos().getLineNumber() == 9);
    CHECK (ed.getMistakeList().keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (ed.getMistakeList().keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (code.getCaretPos().getLineNumber() == 6);
    CHECK (ed.getMistakeList().keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (ed.getMistakeList().keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (code.getCaretPos().getLineNumber() == 9);

    // the messages: the reader's "(expected ...)" kept; an expectation with its own parentheses is not wrapped in more
    CHECK (ed.getMistakeRowText (0) == "line 7, column 5: unknown command 'pich' (expected one of wave, pitch, gate, adsr, jump, repeat, end)");
    CHECK (ed.getMistakeRowText (1).contains ("; expected a number of ticks from 0 to 255 (at most 3 digits)"));
    CHECK_FALSE (ed.getMistakeRowText (1).contains ("(expected"));
}

TEST_CASE ("Table editor: Apply changes the engine's table; our own Apply keeps the text, caret and undo; the modified marker and the host",
           "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    REQUIRE_FALSE (pm.isModified());
    const auto genBefore = pm.tableGeneration (0);
    StateNotifications host (rig.proc);

    paste (ed, textOf (kB));
    settle (rig);
    CHECK (ed.getApplyButton().isEnabled());
    ed.getCodeEditor().moveCaretTo ({ ed.getDocument(), 3, 2 }, false);
    const auto textBefore = docText (ed);
    CHECK (ed.applyNow());
    CHECK (pm.currentTable (0) == linesOf (kB));
    CHECK (pm.tableGeneration (0) != genBefore);
    CHECK (pm.isModified());
    CHECK (host.count >= 1);
    CHECK (ed.getStatusText() == "Applied: this is what you hear");
    CHECK_FALSE (rig.proc.getTableDrafts().of (0).edited);
    settle (rig); // the generation of our own Apply arrives on the next ticks
    CHECK (docText (ed) == textBefore);
    CHECK (ed.getCodeEditor().getCaretPos().getLineNumber() == 3);
    CHECK (ed.getCodeEditor().getCaretPos().getIndexInLine() == 2);
    CHECK_FALSE (ed.isBarShowing());
    CHECK (ed.getDocument().getUndoManager().canUndo());

    // the sound: equal to a processor whose table was set directly, different from the factory table's
    ReferenceProcessor same, factory;
    REQUIRE (same.proc.getPresets().selectProgram (slotOf (same.proc, "Major Steps")));
    REQUIRE (factory.proc.getPresets().selectProgram (slotOf (factory.proc, "Major Steps")));
    REQUIRE (same.proc.getPresets().setTable (0, linesOf (kB)).isEmpty());
    const auto mine = renderNote (rig.proc);
    CHECK (sameRender (mine, renderNote (same.proc)));
    CHECK_FALSE (sameRender (mine, renderNote (factory.proc)));

    // a change of comments only: the host hears of it, the program does not count as modified (same canonical form)
    pm.selectProgram (slotOf (rig.proc, "Major Steps"));
    settle (rig);
    REQUIRE_FALSE (pm.isModified());
    const int notified = host.count;
    auto commented = pm.currentTable (0);
    commented.push_back ("# a remark");
    paste (ed, textOf (commented));
    settle (rig);
    CHECK (ed.applyNow());
    CHECK (pm.currentTable (0) == commented);
    CHECK_FALSE (pm.isModified());
    CHECK (host.count > notified);
}

TEST_CASE ("Table editor: a refused Apply changes nothing: generation, state bytes, modified flag, render", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    paste (ed, textOf (kTwoMistakes));
    settle (rig);
    const auto gen = pm.tableGeneration (0);
    const auto state = stateOf (rig.proc);
    const bool modified = pm.isModified();
    StateNotifications host (rig.proc);

    CHECK_FALSE (ed.getApplyButton().isEnabled());
    CHECK_FALSE (ed.applyNow());
    CHECK (ed.takeKey (juce::KeyPress (juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0))); // Cmd/Ctrl+Return: refused too
    rig.tick();
    CHECK (pm.tableGeneration (0) == gen);
    CHECK (sameBytes (stateOf (rig.proc), state));
    CHECK (pm.isModified() == modified);
    CHECK (host.count == 0);
    CHECK (rig.proc.getTableDrafts().of (0).edited);
    CHECK (ed.getStatusText() == "Not applied: 2 mistakes");

    ReferenceProcessor reference;
    REQUIRE (reference.proc.getPresets().selectProgram (slotOf (reference.proc, "Major Steps")));
    CHECK (sameRender (renderNote (rig.proc), renderNote (reference.proc)));
}

TEST_CASE ("Table editor: Revert and Clear are one undoable edit each; Clear + Apply removes the table; undo", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    const auto applied = docText (ed);
    auto& doc = ed.getDocument();

    paste (ed, textOf (kB));
    doc.newTransaction();
    ed.revert();
    CHECK (docText (ed) == applied);
    CHECK_FALSE (rig.proc.getTableDrafts().of (0).edited);
    CHECK (ed.getStatusText() == "Applied: this is what you hear");
    doc.undo(); // one step back: the edited text
    CHECK (docText (ed) == textOf (kB));
    CHECK (rig.proc.getTableDrafts().of (0).edited);
    doc.undo(); // and once more: the applied text (the paste undone)
    CHECK (docText (ed) == applied);
    CHECK_FALSE (rig.proc.getTableDrafts().of (0).edited);

    ed.clearText();
    CHECK (docText (ed).isEmpty());
    CHECK (ed.getStatusText() == "Edited, not applied");
    CHECK_FALSE (ed.getClearButton().isEnabled());
    settle (rig);
    CHECK (ed.getApplyButton().isEnabled());
    const auto gen = pm.tableGeneration (0);
    CHECK (ed.applyNow());
    CHECK (pm.currentTable (0).empty());
    CHECK (pm.tableGeneration (0) != gen);
    CHECK (ed.getStatusText() == "Applied: this is what you hear");
    CHECK (ed.getSizeText().startsWith ("0 lines, 0 bytes"));
    rig.tick();
    CHECK (rig.editor->getTablePage (0).hasTable() == false);
}

TEST_CASE ("Table editor: a new table from outside (program, MIDI program change, host state, Init) with and without a draft",
           "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    const int arp = slotOf (rig.proc, "Major Steps"), kick = slotOf (rig.proc, "Short Kick");
    REQUIRE (pm.selectProgram (arp));
    rig.tick();
    auto& ed = textEditor (rig, 0);

    SECTION ("not edited: the text is replaced at once and the undo history goes with it")
    {
        paste (ed, textOf (kB));
        ed.revert();
        REQUIRE (ed.getDocument().getUndoManager().canUndo());
        REQUIRE (pm.selectProgram (kick));
        rig.tick();
        CHECK (docText (ed) == textOf (pm.currentTable (0)));
        CHECK_FALSE (ed.getDocument().getUndoManager().canUndo());
        CHECK_FALSE (ed.isBarShowing());
    }
    SECTION ("not edited, a MIDI program change (through the processor and the request poll)")
    {
        juce::AudioBuffer<float> buffer (2, 64);
        buffer.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, kick), 0);
        rig.proc.processBlock (buffer, midi);
        pm.pollRequests();
        REQUIRE (pm.currentIndex() == kick);
        rig.tick();
        CHECK (docText (ed) == textOf (pm.currentTable (0)));
    }
    SECTION ("not edited, Init: no table, empty text")
    {
        pm.initialise();
        rig.tick();
        CHECK (docText (ed).isEmpty());
        CHECK (ed.getStatusText() == "Applied: this is what you hear");
    }
    SECTION ("edited: the bar; Show the new table replaces the draft")
    {
        paste (ed, textOf (kB));
        REQUIRE (pm.selectProgram (kick));
        rig.tick();
        CHECK (ed.isBarShowing());
        CHECK (ed.getBarText() == "This part got a new table.");
        CHECK (docText (ed) == textOf (kB));
        CHECK (rig.proc.getTableDrafts().of (0).lines == linesOf (kB));
        CHECK (ed.getShowButton().isVisible());
        CHECK (ed.getKeepButton().isVisible());
        REQUIRE (ed.getShowButton().onClick != nullptr);
        ed.getShowButton().onClick(); // the button's action
        CHECK (docText (ed) == textOf (pm.currentTable (0)));
        CHECK_FALSE (ed.isBarShowing());
        CHECK_FALSE (rig.proc.getTableDrafts().of (0).edited);
        CHECK_FALSE (ed.getDocument().getUndoManager().canUndo());
    }
    SECTION ("edited: Keep my edits, then Apply puts the draft over the new table")
    {
        paste (ed, textOf (kB));
        REQUIRE (pm.selectProgram (kick));
        rig.tick();
        ed.keepMyEdits();
        CHECK_FALSE (ed.isBarShowing());
        settle (rig);
        CHECK (ed.applyNow());
        CHECK (pm.currentTable (0) == linesOf (kB));
    }
    SECTION ("edited, the same program reselected: no bar")
    {
        paste (ed, textOf (kB));
        REQUIRE (pm.selectProgram (arp));
        rig.tick();
        CHECK_FALSE (ed.isBarShowing());
        CHECK (docText (ed) == textOf (kB));
        CHECK (rig.proc.getTableDrafts().of (0).generation == pm.tableGeneration (0));
    }
    SECTION ("edited, a host state load: the bar, the draft kept")
    {
        ReferenceProcessor other;
        REQUIRE (other.proc.getPresets().selectProgram (slotOf (other.proc, "Short Kick")));
        const auto state = stateOf (other.proc);
        paste (ed, textOf (kB));
        rig.proc.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        showPage (rig, 2, 0); // the session's UI state chose its own page
        CHECK (ed.isBarShowing());
        CHECK (docText (ed) == textOf (kB));
    }
}

TEST_CASE ("Table editor: part switch, window close and reopen (draft kept, undo lost), reopen after a change, instance destroyed",
           "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Kick And Snare")));
    rig.tick();
    {
        auto& lower = textEditor (rig, 0);
        paste (lower, textOf (kB));
        auto& upper = textEditor (rig, 1); // the part switch shows the other part: its own document, its applied table
        CHECK (docText (upper) == textOf (pm.currentTable (1)));
        CHECK (upper.getStatusText() == "Applied: this is what you hear");
        CHECK (docText (textEditor (rig, 0)) == textOf (kB));
        CHECK (textEditor (rig, 0).getStatusText() == "Edited, not applied");
    }
    const auto stateBefore = stateOf (rig.proc);

    rig.editor.reset(); // the window closes
    rig.open();
    rig.tick();
    {
        auto& lower = textEditor (rig, 0);
        CHECK (docText (lower) == textOf (kB));
        CHECK (lower.getStatusText() == "Edited, not applied");
        CHECK_FALSE (lower.getDocument().getUndoManager().canUndo()); // the undo history went with the window
        CHECK_FALSE (lower.isBarShowing());
    }
    // drafts are never in the session: the state with the draft is byte for byte the state of the same processor without it,
    // and the draft's text appears nowhere in the raw bytes (a binary state: searched as bytes, not as a string)
    {
        REQUIRE (rig.proc.getTableDrafts().of (0).edited);
        const auto withDraft = stateOf (rig.proc);
        const std::string needle = "pingpong 512 3584 48";
        const auto* bytes = static_cast<const char*> (withDraft.getData());
        const auto* end = bytes + withDraft.getSize();
        CHECK (std::search (bytes, end, needle.begin(), needle.end()) == end);
        const auto kept = rig.proc.getTableDrafts().of (0);
        rig.proc.getTableDrafts().clearAll();
        CHECK (sameBytes (withDraft, stateOf (rig.proc)));
        CHECK (sameBytes (withDraft, stateBefore));
        rig.proc.getTableDrafts().of (0) = kept;
    }

    rig.editor.reset();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Short Kick"))); // a new table while the window is closed
    rig.open();
    rig.tick();
    CHECK (textEditor (rig, 0).isBarShowing());
    CHECK (docText (textEditor (rig, 0)) == textOf (kB));

    // the instance is destroyed: a new processor has no drafts
    EditorRig fresh;
    CHECK_FALSE (fresh.proc.getTableDrafts().of (0).edited);
}

TEST_CASE ("Table editor: a session table that could not be read: the red bar, with and without a draft", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    const auto broken = stateWithBrokenLowerTable (rig.proc);

    SECTION ("without a draft")
    {
        rig.proc.setStateInformation (broken.getData(), static_cast<int> (broken.getSize()));
        auto& ed = textEditor (rig, 0);
        REQUIRE (pm.tableError (0).isNotEmpty());
        CHECK (docText (ed).isEmpty());
        CHECK (ed.isBarShowing());
        CHECK (ed.getBarText().startsWith ("The table saved in this session could not be read: line 3, column 1"));
        CHECK (ed.getBarText().endsWith (". This part plays without a table."));
        CHECK_FALSE (ed.getShowButton().isVisible());
        // until the next apply
        paste (ed, textOf (kA));
        settle (rig);
        CHECK (ed.applyNow());
        CHECK_FALSE (ed.isBarShowing());
    }
    SECTION ("with a draft: kept, and the red bar wins over the new-table bar")
    {
        auto& ed = textEditor (rig, 0);
        paste (ed, textOf (kB));
        rig.proc.setStateInformation (broken.getData(), static_cast<int> (broken.getSize()));
        showPage (rig, 2, 0);
        CHECK (ed.isBarShowing());
        CHECK (ed.getBarText().startsWith ("The table saved in this session could not be read: "));
        CHECK_FALSE (ed.getShowButton().isVisible());
        CHECK (docText (ed) == textOf (kB));
        CHECK (rig.proc.getTableDrafts().of (0).edited);
    }
}

TEST_CASE ("Table editor: pasted CR LF and lone CR become LF lines; limits shown in the size line", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    for (const auto& [lineEnd, table] : { std::pair<const char*, const char*> { "\r\n", kB }, std::pair<const char*, const char*> { "\r", bst::kSnare } })
    {
        INFO ((lineEnd[1] == '\n' ? "CR LF" : "CR"));
        paste (ed, textOf (table).replace ("\n", lineEnd));
        CHECK (docText (ed).contains (lineEnd)); // the document keeps what the clipboard had
        CHECK (rig.proc.getTableDrafts().of (0).lines == linesOf (table));
        settle (rig);
        CHECK (ed.getModel().mistakes().empty());
        CHECK (ed.applyNow());
        CHECK (pm.currentTable (0) == linesOf (table)); // stored without a CR
    }
    std::vector<std::string> many { "bside-table 1" };
    while (many.size() < 1025)
        many.push_back ("# c");
    paste (ed, textOf (many));
    settle (rig);
    CHECK (ed.getSizeText() == "1025 lines, 4110 bytes (at most 1024 lines and 32 768 bytes)");
    CHECK (ed.getStatusText() == "Not applied: 1 mistake");
    CHECK (ed.getMistakeRowText (0) == "The table has more than 1024 lines.");
    CHECK_FALSE (ed.getApplyButton().isEnabled());
}

TEST_CASE ("Table editor keys: Esc, Cmd/Ctrl+Return and Cmd/Ctrl+1 ... 7 insert nothing; Tab inserts spaces", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    auto& code = ed.getCodeEditor();
    const auto cmd = juce::ModifierKeys::commandModifier;

    paste (ed, textOf (kB));
    settle (rig);
    const auto text = docText (ed);
    code.moveCaretTo ({ ed.getDocument(), 2, 0 }, false);

    CHECK (pressInText (ed, juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (ed.escapesTaken() == 1);
    CHECK (docText (ed) == text);

    CHECK (pressInText (ed, juce::KeyPress (juce::KeyPress::returnKey, cmd, '\r')));
    CHECK (docText (ed) == text); // no line break
    CHECK (pm.currentTable (0) == linesOf (kB)); // applied
    CHECK (ed.getStatusText() == "Applied: this is what you hear");

    for (int digit = 1; digit <= 7; ++digit)
    {
        showPage (rig, 2, 0);
        const auto key = juce::KeyPress ('0' + digit, cmd, static_cast<juce::juce_wchar> ('0' + digit));
        CHECK (pressInText (ed, key));
        CHECK (docText (ed) == text);
        CHECK (rig.proc.getEditorState().page.load() == digit - 1);
    }
    showPage (rig, 2, 0);

    // without the modifier a digit is text, and Return is a line break (the code component's own keys)
    CHECK (pressInText (ed, juce::KeyPress ('1', {}, '1')));
    CHECK (docText (ed) != text);
    ed.revert();

    // Tab: JUCE's (spaces up to the next multiple of four)
    code.moveCaretTo ({ ed.getDocument(), 0, 0 }, false);
    ed.getDocument().insertText (0, "ab");
    code.moveCaretTo ({ ed.getDocument(), 0, 2 }, false);
    CHECK (pressInText (ed, juce::KeyPress (juce::KeyPress::tabKey)));
    CHECK (ed.getDocument().getLine (0).startsWith ("ab  bside-table"));
}

// ==== Layout goldens of the editor's states =====================================================================================

TEST_CASE ("Table editor layout: the mistake list, the new-table bar and the red bar equal their golden files", "[bside-ui][table-editor][layout]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    const bool update = juce::SystemStats::getEnvironmentVariable ("VS_UPDATE_UI_GOLDENS", {}) == "1";
    const auto compare = [&] (EditorRig& rig, const juce::String& state) {
        for (int scale : { 100, 150 })
        {
            rig.editor->setSizePercent (scale);
            showPage (rig, 2, 0);
            juce::String dump;
            dump << "editor " << rig.editor->getBounds().toString() << " scale " << juce::String (rig.editor->getScale(), 4) << "\n";
            dumpTree (rig.editor->getFrame(), 0, dump);
            const auto file = juce::File (BS_UI_GOLDEN_DIR).getChildFile ("table_lower_" + state + "_" + juce::String (scale) + ".txt");
            if (update)
            {
                REQUIRE (file.replaceWithText (dump, false, false, "\n"));
                continue;
            }
            INFO (file.getFileName() << " (VS_UPDATE_UI_GOLDENS=1 rewrites it after an intended layout change)");
            REQUIRE (file.existsAsFile());
            CHECK (file.loadFileAsString().removeCharacters ("\r") == dump);
        }
        rig.editor->setSizePercent (100);
    };
    {
        EditorRig rig;
        rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps"));
        auto& ed = textEditor (rig, 0);
        paste (ed, textOf (kTwoMistakes));
        settle (rig);
        compare (rig, "mistakes");
        rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Short Kick"));
        rig.tick();
        REQUIRE (ed.isBarShowing());
        compare (rig, "bar");
    }
    {
        EditorRig rig;
        rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps"));
        const auto broken = stateWithBrokenLowerTable (rig.proc);
        rig.proc.setStateInformation (broken.getData(), static_cast<int> (broken.getSize()));
        showPage (rig, 2, 0);
        REQUIRE (textEditor (rig, 0).isBarShowing());
        compare (rig, "error");
    }
}

// ==== Paint allocations of the editor's own components in every state ===========================================================

#if VS_SEQ_COUNT_ALLOCATIONS
TEST_CASE ("Table editor: its own components allocate nothing while painting, with marks, list, bars shown", "[bside-ui][table-editor][alloc]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    rig.editor->setVisible (true);
    rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps"));
    auto& ed = textEditor (rig, 0);
    NullGraphicsContext context;
    juce::Graphics g (context);
    int measured = 0;
    const auto measure = [&] (const juce::String& state) {
        forEachVisible (ed, [&] (juce::Component& c) {
            if (typeNameOf (c).contains ("juce"))
                return; // JUCE's own widgets (the code component, its children, the buttons): not our paint
            for (auto* p = c.getParentComponent(); p != nullptr && p != &ed; p = p->getParentComponent())
                if (typeNameOf (*p).contains ("juce"))
                    return;
            c.paint (g);
            c.paintOverChildren (g);
            int n = 0;
            {
                vs::seq::test::AllocationCounter counter;
                c.paint (g);
                c.paintOverChildren (g);
                n = counter.count();
            }
            INFO (state << ": " << typeNameOf (c));
            CHECK (n == 0);
            ++measured;
        });
    };
    paste (ed, textOf (kTwoMistakes));
    settle (rig);
    REQUIRE (ed.getMarkCount() == 2);
    measure ("mistakes");
    rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Short Kick"));
    rig.tick();
    REQUIRE (ed.isBarShowing());
    measure ("bar");
    const auto broken = stateWithBrokenLowerTable (rig.proc);
    rig.proc.setStateInformation (broken.getData(), static_cast<int> (broken.getSize()));
    showPage (rig, 2, 0);
    measure ("red bar");
    CHECK (measured >= 12);
}
#endif

// ==== Budget and shots ==========================================================================================================

TEST_CASE ("Table editor: the draft check of a maximal text, timed", "[.bench]")
{
    // 9.9.9: draft check (32 KB) <= 2 ms. The worst case for the reader: a table of 1024 lines filling 32 768 bytes with a mistake
    // at the end (the check and the reader both run). Reported, not asserted (timing is no gate).
    juce::ScopedJuceInitialiser_GUI init;
    bs::BSideProcessor proc;
    const auto& instrument = proc.getPresets().getSchema().instrument();
    bs::ui::TableDraft draft;
    model::TableDraftModel m (draft, [&] (const std::vector<std::string>& l) { return vs::presets::validateTableLines (instrument, l).toStdString(); },
                              instrument.maxTableLines, instrument.maxTableBytes);
    m.open (appliedTable (kA, 1));
    std::vector<std::string> lines { "bside-table 1", "[wave1]" };
    while (lines.size() < 1023)
        lines.push_back ("    pitch +4 ticks 1 # " + std::string (8, 'x'));
    lines.push_back ("    frob");
    std::vector<double> ms;
    for (int i = 0; i < 30; ++i)
    {
        m.textChanged (model::joinLines (lines));
        const auto t0 = std::chrono::steady_clock::now();
        m.checkNow();
        ms.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
    }
    std::sort (ms.begin(), ms.end());
    WARN ("draft check, " << m.byteCount() << " bytes, " << m.lineCount() << " lines, " << m.totalMistakes() << " mistakes: median " << ms[ms.size() / 2]
                          << " ms, max " << ms.back() << " ms");
}

TEST_CASE ("Table editor shots: applied, two mistakes, the new-table bar, empty, a long table, the red bar", "[.uishots]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_UISHOT_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_UISHOT_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    const auto shoot = [&] (const juce::String& name, int part, int scale) {
        rig.editor->setSizePercent (scale);
        showPage (rig, 2, part);
        rig.tick();
        // the code component retokenises its visible lines on an async update (the message loop of a real window runs it at
        // once); the rig has no message loop, so the layout pass that does the same work runs here
        rig.editor->getTablePage (part).getTextEditor().getCodeEditor().resized();
        const auto image = rig.editor->createComponentSnapshot (rig.editor->getLocalBounds(), true, 1.0f);
        const auto file = out.getChildFile ("e6_" + name + "_" + juce::String (scale) + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        REQUIRE (stream.openedOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, stream));
    };
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    shoot ("applied", 0, 100);
    shoot ("applied", 0, 75);
    shoot ("applied", 0, 200);
    auto& ed = textEditor (rig, 0);
    auto lines = pm.currentTable (0);
    // two mistakes typed in, as the wireframe: a misspelt command and a delay out of range
    for (auto& l : lines)
        if (l.find ("pitch") != std::string::npos)
        {
            l.replace (l.find ("pitch"), 5, "pich");
            break;
        }
    for (auto it = lines.rbegin(); it != lines.rend(); ++it)
        if (it->find ("pitch") != std::string::npos)
        {
            *it += " ticks 300";
            break;
        }
    paste (ed, textOf (lines));
    settle (rig);
    shoot ("two_mistakes", 0, 100);
    shoot ("two_mistakes", 0, 75);
    shoot ("two_mistakes", 0, 200);
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Short Kick")));
    rig.tick();
    shoot ("new_table_bar", 0, 100);
    ed.showNewTable();
    ed.clearText();
    REQUIRE (ed.applyNow());
    shoot ("empty", 0, 100);
    std::vector<std::string> longTable { "bside-table 1", "[wave1]", "    wave pulse+gate +0 ticks 0", "loop:" };
    for (int i = 0; i < 60; ++i)
        longTable.push_back ("    pitch +" + std::to_string (i % 12) + " ticks 2   # step " + std::to_string (i + 1) + " of a long climb up and down the scale");
    longTable.push_back ("    jump loop");
    paste (ed, textOf (longTable));
    settle (rig);
    shoot ("long", 0, 100);
    shoot ("long_upper_applied", 1, 100);
    const auto broken = stateWithBrokenLowerTable (rig.proc);
    rig.proc.setStateInformation (broken.getData(), static_cast<int> (broken.getSize()));
    shoot ("session_error", 0, 100);
}

// ==== After the review (E6 review items 2 to 8) =================================================================================

TEST_CASE ("Table draft model: the table the draft started from comes back: the bar closes, as after a reopen", "[bside-ui][table-editor]")
{
    double clock = 0.0;
    ModelRig r;
    r.m->open (appliedTable (kA, 1));
    r.type (kB, clock);
    REQUIRE (r.m->tableArrived (appliedTable (bst::kSnare, 2)) == model::TableDraftModel::Arrival::bar);
    CHECK (r.m->tableArrived (appliedTable (kA, 3)) == model::TableDraftModel::Arrival::nothing);
    CHECK (r.m->bar() == model::DraftBar::none);
    CHECK (r.draft.generation == 3);
    CHECK (r.draft.lines == linesOf (kB));
}

TEST_CASE ("Table editor: edit on A, B arrives (bar), A again: no bar, with the window open and closed alike", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    const int arp = slotOf (rig.proc, "Major Steps"), kick = slotOf (rig.proc, "Short Kick");
    REQUIRE (pm.selectProgram (arp));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    paste (ed, textOf (kB));
    REQUIRE (pm.selectProgram (kick));
    rig.tick();
    REQUIRE (ed.isBarShowing());
    REQUIRE (pm.selectProgram (arp));
    rig.tick();
    const bool barWindowOpen = ed.isBarShowing();

    rig.editor.reset();
    REQUIRE (pm.selectProgram (kick));
    rig.open();
    rig.tick();
    REQUIRE (textEditor (rig, 0).isBarShowing());
    rig.editor.reset();
    REQUIRE (pm.selectProgram (arp));
    rig.open();
    rig.tick();
    const bool barReopened = textEditor (rig, 0).isBarShowing();
    CHECK_FALSE (barWindowOpen);
    CHECK_FALSE (barReopened);
    CHECK (docText (textEditor (rig, 0)) == textOf (kB));
}

TEST_CASE ("Table editor: reopening the window with a draft that has mistakes lists them at once", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    paste (textEditor (rig, 0), textOf (kTwoMistakes));
    settle (rig);
    rig.editor.reset();
    rig.open();
    auto& ed = rig.editor->getTablePage (0).getTextEditor(); // no tick yet: the open itself checks
    CHECK (ed.getMistakeRows() == 2);
    CHECK (ed.getStatusText() == "Not applied: 2 mistakes");
    CHECK (ed.getMarkCount() == 2);
}

TEST_CASE ("Table editor: typing right after Revert is an undo step of its own", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    const auto applied = docText (ed);
    paste (ed, textOf (kB));
    ed.revert();
    REQUIRE (docText (ed) == applied);
    ed.getCodeEditor().insertTextAtCaret ("x");
    REQUIRE (docText (ed) != applied);
    ed.getDocument().undo();
    CHECK (docText (ed) == applied); // the typing undone, the Revert kept
}

TEST_CASE ("Table editor: the marks follow a scrolled text, down and sideways; none at the gutter for a mistake scrolled off", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    auto& code = ed.getCodeEditor();
    auto& doc = ed.getDocument();
    std::vector<std::string> lines { "bside-table 1", "[wave1]", "    wave pulse+gate +0 ticks 1" };
    while (lines.size() < 39)
        lines.push_back ("    pitch +1");
    lines.push_back ("    pich +1   # " + std::string (150, 'y'));          // line 40: a mistake near the start of a long line
    lines.push_back ("    pitch +1," + std::string (80, ' ') + "pich +2"); // line 41: a mistake far to the right
    paste (ed, textOf (lines));
    settle (rig);
    REQUIRE (ed.getModel().mistakes().size() == 2);
    const int lineH = code.getLineHeight();

    code.scrollToLine (30);
    rig.tick();
    REQUIRE (ed.getMarkCount() == 2);
    const auto early = ed.getUnderline (0);
    CHECK (early.getY() == code.getY() + (39 - 30) * lineH + lineH - 3);
    CHECK (early.getX() == code.getX() + code.getCharacterBounds ({ doc, 39, 4 }).getX());

    code.scrollToColumn (60);
    rig.tick();
    REQUIRE (ed.getMarkCount() == 2);
    CHECK (ed.getUnderline (0).isEmpty()); // "pich" is left of the text area now: no tick at the gutter's edge
    const auto late = ed.getUnderline (1);
    const int col = ed.getModel().mistakes()[1].column - 1;
    CHECK_FALSE (late.isEmpty());
    CHECK (late.getX() == code.getX() + code.getCharacterBounds ({ doc, 40, col }).getX());
    CHECK (late.getX() > code.getX() + ed.getGutterWidth());
}

TEST_CASE ("Table editor: the empty-text hint shows and hides", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    CHECK_FALSE (ed.isEmptyHintShowing());
    ed.clearText();
    CHECK (ed.isEmptyHintShowing());
    ed.getCodeEditor().insertTextAtCaret ("b");
    CHECK_FALSE (ed.isEmptyHintShowing());
}

TEST_CASE ("Table editor: the red bar names no table twice", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    const auto broken = stateWithBrokenLowerTable (rig.proc);
    rig.proc.setStateInformation (broken.getData(), static_cast<int> (broken.getSize()));
    auto& ed = textEditor (rig, 0);
    CHECK (ed.getBarText()
           == "The table saved in this session could not be read: line 3, column 1: unknown command 'frobnicate' (expected one of wave, pitch, "
              "gate, adsr, jump, repeat, end). This part plays without a table.");
}

TEST_CASE ("Table editor: the mistake list is rebuilt only when its rows change; status changes are announced", "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    auto& pm = rig.proc.getPresets();
    REQUIRE (pm.selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    const int announced = ed.announcementsMade();
    paste (ed, textOf (kTwoMistakes));
    settle (rig);
    CHECK (ed.announcementsMade() == announced + 1); // the check found 2 mistakes
    CHECK (ed.lastAnnouncementText() == "Not applied: 2 mistakes");
    const int rebuilds = ed.getMistakeListRebuilds();
    auto& code = ed.getCodeEditor();
    code.moveCaretToEnd (false);
    code.insertTextAtCaret ("# a remark");
    code.insertTextAtCaret (" and more");
    CHECK (ed.getMistakeListRebuilds() == rebuilds); // typing: the rows wait for the check
    settle (rig);
    CHECK (ed.getMistakeListRebuilds() == rebuilds); // the check found the same mistakes
    CHECK (ed.announcementsMade() == announced + 1);  // the same number: nothing to announce

    CHECK_FALSE (ed.applyNow()); // refused: announced
    CHECK (ed.announcementsMade() == announced + 2);
    CHECK (ed.lastAnnouncementText() == "Not applied: 2 mistakes");

    paste (ed, textOf (kB));
    settle (rig);
    CHECK (ed.announcementsMade() == announced + 3); // the mistakes are gone
    CHECK (ed.lastAnnouncementText() == "Edited, not applied");
    CHECK (ed.applyNow());
    CHECK (ed.announcementsMade() == announced + 4);
    CHECK (ed.lastAnnouncementText() == "Applied: this is what you hear");
}

TEST_CASE ("Table editor keys: Esc leaves the text for what follows it; Tab goes on out of the panel, Shift+Tab back to the buttons",
           "[bside-ui][table-editor]")
{
    VS_BS_SKIP_EDITOR_UNDER_MAC_ASAN();
    EditorRig rig;
    REQUIRE (rig.proc.getPresets().selectProgram (slotOf (rig.proc, "Major Steps")));
    rig.tick();
    auto& ed = textEditor (rig, 0);
    auto& code = ed.getCodeEditor();
    paste (ed, textOf (kTwoMistakes));
    settle (rig);

    auto* target = ed.escapeTarget();
    REQUIRE (target != nullptr);
    CHECK (target == &ed.getMistakeList());
    // Tab from there: never back into the text, and out of the panel to the page's next control
    auto traverser = target->createKeyboardFocusTraverser();
    juce::Component* c = target;
    bool leftPanel = false;
    for (int i = 0; i < 12 && c != nullptr && ! leftPanel; ++i)
    {
        c = traverser->getNextComponent (c);
        REQUIRE (c != &code);
        leftPanel = c != nullptr && c != &ed && ! ed.isParentOf (c);
    }
    CHECK (leftPanel);
    // Shift+Tab: from the target back through the text (which passes Shift+Tab on) to the buttons
    CHECK (traverser->getPreviousComponent (target) == &code);
    auto* beforeCode = traverser->getPreviousComponent (&code);
    REQUIRE (beforeCode != nullptr);
    CHECK (ed.isParentOf (beforeCode));
    CHECK (dynamic_cast<juce::TextButton*> (beforeCode) != nullptr);
    CHECK (ed.takeKey (juce::KeyPress (juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK (docText (ed) == textOf (kTwoMistakes));

    // without mistakes there is no list: Esc goes straight to the page's next control
    paste (ed, textOf (kB));
    settle (rig);
    auto* next = ed.escapeTarget();
    REQUIRE (next != nullptr);
    CHECK_FALSE (ed.isParentOf (next));
}

TEST_CASE ("Table tokeniser: a 32 000-character line costs a bounded number of span lookups per token", "[bside-ui][table-editor]")
{
    juce::ScopedJuceInitialiser_GUI init;
    for (const char* unit : { "a ", "abcdefghijklmnop " })
    {
        juce::CodeDocument doc;
        bs::ui::TableCodeTokeniser tokeniser (juce::Colours::orange);
        juce::String line;
        while (line.length() < 32000)
            line << unit;
        doc.replaceAllContent ("bside-table 1\n" + line + "\n");
        juce::CodeDocument::Iterator it (juce::CodeDocument::Position (doc, 1, 0));
        int tokens = 0, last = 0;
        const auto before = tokeniser.lookups();
        while (! it.isEOF() && it.getLine() == 1)
        {
            const int start = it.getPosition();
            tokeniser.readNextToken (it);
            last = it.getPosition() - start;
            ++tokens;
        }
        const auto lookups = tokeniser.lookups() - before;
        INFO (unit << ": " << tokens << " tokens, " << lookups << " lookups");
        CHECK (tokens <= bs::ui::TableCodeTokeniser::kMaxColouredChars + 2); // the rest of the line is one plain token
        CHECK (lookups <= 4 * static_cast<std::int64_t> (tokens));
        CHECK (last == 1); // the final token is the line end
    }
}
