#pragma once

// The colouring of the table text (docs/architecture.md 9.9.6): the `bside-table 1` header, section headers, labels,
// commands, numbers and comments. tokeniseTableLine is the whole rule set, on one line of characters (code points), and
// reads nothing outside the line it is given (tested on random input); TableCodeTokeniser hands its spans to JUCE's code
// editor. Colouring only: what is valid is the reader's business (a misspelt command is plain text, the check lists it).

#include <juce_gui_extra/juce_gui_extra.h>

#include <cstdint>
#include <vector>

namespace bs::ui
{
/** Token kinds of a table line (the value is the code editor's token type, an index into the colour scheme). */
enum class TableToken
{
    Plain,
    Header,
    Section,
    Label,
    Command,
    Number,
    Comment
};
inline constexpr int kTableTokenKinds = 7;

/** A run of characters [start, end) of one kind. */
struct TableSpan
{
    int start = 0, end = 0;
    TableToken token = TableToken::Plain;
};

/** The spans of one line (no line end in it): they cover [0, length) exactly, in order, none empty. `out` is cleared first.
    Never reads line[i] for i outside [0, length). */
void tokeniseTableLine (const juce::juce_wchar* line, int length, std::vector<TableSpan>& out);

/** The kind of the first token of a line that is not blank (Plain for a blank line). */
TableToken firstTokenOf (const char* line) noexcept;

/** The code editor's tokeniser: one line at a time, with the spans of the line kept until the next line (the code editor
    reads a line's tokens from its start). The section colour is the part's accent. */
class TableCodeTokeniser final : public juce::CodeTokeniser
{
public:
    explicit TableCodeTokeniser (juce::Colour sectionColour);
    int readNextToken (juce::CodeDocument::Iterator& source) override;
    juce::CodeEditorComponent::ColourScheme getDefaultColourScheme() override;

    /** Characters of a line that are coloured; the rest of a longer line is one plain token. */
    static constexpr int kMaxColouredChars = 512;
    /** Span lookups made so far (the tests' bound on the work per token, independent of the clock). */
    std::int64_t lookups() const noexcept { return lookupCount; }

private:
    juce::Colour section;
    std::vector<juce::juce_wchar> line;
    std::vector<TableSpan> spans;
    int cursor = 0; // the span of the last token read
    std::int64_t lookupCount = 0;
    int cachedLine = -1, lineStart = 0; // the line the spans belong to, and its first character's position in the document
};
} // namespace bs::ui
